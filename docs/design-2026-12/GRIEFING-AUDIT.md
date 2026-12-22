# Griefing and jamming audit: who can hurt whom, at what cost

Study, 2026-12-22 (fix rounds 1 to 4 answer the independent reviews, sections 12 to 14). **FAST lane: documents and a read-only model; no rule, spec text or product code changes.** Gaps that need a rule change are named for a SAFE pass in sections 5, 6 and 9. Model: `tools/grief/model.py`; CTest `grief_model` fails if a table here drifts from it.

**Scope.** Gazpacho's current design: main at `6538c18f`, plus the open claim pull requests **#354** (claim safety part 1: the host goes first, window D, the ladder), **#361** (part 2: I-2, receiving from the wider network) and **#359** (no refusals of incoming payments, C2's one release at a time). Costs use **#367** (HOST-ECONOMICS) **at `08e3a6b4`**, its round 3: the model reproduces that commit's table 3.2 and 2.9 to the sat, including the HTLC-timeout's 330-sat anchor as host money and the host's sweep after an own exit; and **#368** (FEE-TIMING, the five-level monitor). **#369** (COVER-1.0) **at `5953a9fa`**, its head (the per-seat bound F + 330, 0W.7, and the setting "payment without host cover", D-chat-18, as there): its capped cover and its hold with a way out are **not in the design** until adopted, and are priced as V12, "only under #369's cover"; its **proposal N** (the host's HTLC-timeout pays an `OP_RETURN` below the cap, COVER-1.0 5.6) was NACKed for griefing. Every vector says whether it exists **today**, **only under N** or **only under #369's cover**.

Marks: **[S]** the designer's posts (topic/post:line of the raw post); **[C]** spec or merged study on main; **[PR n]** an open pull request; **[P]** Lightning practice or literature; **[R]** reasoned or computed here (the model); **[A]** an assumption, named in the model.

Prices: BTC = $100,000, so 1,000 sat = $1. Markets f = 1 / 5 / 20 / 100 sat/vB, R by #363's rule as #367 uses it (R = 2 at f = 1, else 5). The standard factory: the solo tree, `channel_sat` 100,000, 16 members, unless a row says otherwise.

---

## 0. The answer, for the owner

**"Can any user hurt the LSP by sending many small payments, all to different places?"** Not much. **Sending** costs the host nothing on chain: each member has at most 4 payments in flight each way (`channel.md` 7.5, L3), its own small sends are capped by `UNPROTECTED_MAX` (1% of the channel: 1,000 sat in the standard factory, L6), and an outgoing payment never forces the member's channel on chain while the host can fail it back. Held by an accomplice downstream, those 4 slots are ordinary Lightning slot jamming: 4 of the host's public-channel slots per seat, with the member's own balance locked as long as the host's (about 192 sat of capital cost to each side for 100,000 sat held two weeks).

What does hurt the host is the reverse: **a member that takes an incoming payment's lock and never releases or fails it.** The host must then force that member on chain (PM-13's outgoing rule, PM-D10, on main); I-2 (#361 D-claim2-7) shortens the wait from about 153 blocks to about 15. That costs **3,123 / 7,640 / 38,960 / 194,800 sat** at 1 / 5 / 20 / 100 sat/vB, and **319,300 sat** with all four slots withheld at 100 sat/vB (table 4.1). The host's upstream slot and p stay locked through window D, at most about 208 blocks after an external payment's stall. The attacker pays **nothing**: seats are free (the owner's recommendation 7: "seats stay free in 1.0"), and the joining fee is taken from the first payment the member receives (`terms.md` term 64), which a griefer never settles. A seat is used up after one such close, but seats are free, so a Sybil with 64 seats in 64 factories costs the host up to 489,000 sat at 5 sat/vB and 12.5 million at 100 (table 4.3; less when its seats share a factory's nodes). A **silent seat** that never renews costs 5,565 sat at 5 sat/vB, again for free; the host forces it with slack on a calm night (#368 D-feetime-3), so its 153,300 at 100 applies only if the wind-down's whole slack sits in a spike.

**Did the designer address it?** He puts the burden there on purpose: "the burden of unilateral close is placed on LSPs" [S 1242/1:46], and "the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation" [S 1143/26:18]. He prices it ("the higher expenses will be passed by the LSP to its client" [S 1143/1:404]). Against DoS he names **three tools** (1242/2:492-512, "Standard Account Open", quoted in full in section 2): a minimum initial deposit not deducted, against botnets; an **initial fee deducted from the initial deposit**, "to deter trivial DoS attacks from funded attackers"; and waiving both where the LSP "can ban an identifiable individual". His "Express Account Open" (1242/2:520-527) is an upfront paid deposit with a fee deducted. He says **nothing about jamming, HTLC limits, reputation or mass exits** (section 2).

**Can it be mitigated?** Yes; the ranked list for 1.0 is section 6.1, the owner's questions section 6.2. In short: (1) **seats must cost something before they can force a close**: invitation-only design-2 lobbies now (no charge, so compatible with recommendation 7), then, as a **proposed reversal of recommendation 7 for the owner**, an upfront **non-refundable** joining fee, the designer's deducted initial fee. A refundable deposit prices nothing: on a forced close the deposit is the member's balance, paid out on chain at the host's expense; it only asks a Sybil for capital (D-grief-1, D-grief-17). (2) **At most one pending incoming payment per unseasoned seat**, at every fee level and with no fee input, enforced as a **wait** (the host holds the next payment upstream until the first settles), which the owner must weigh against the no-refusals ruling (D-grief-3). (3) **A trimmed payment (below 2,220 sat) no longer forces a spike close**, but the write-off **ends the seat**: the host fails upstream at its date, credits no late fulfil, offers the seat no new payment, **keeps settling or failing the seat's other pending payments off chain**, and forces it with slack. The first form of that idea (write off and keep the channel) is a theft loop of 8,876 sat per seat every 15 blocks, 85,210 a day (D-grief-12, table 4.4); round 3's freeze of every update stranded the seat's other payments, so an honest member's other payment forced the host at the market of the moment (table 4.9).

**Which vectors exist today, only under N, or only under #369's cover.** Every vector of sections 3 V1 to V11 exists today. **Under N** V1 gets worse: one seat destroys up to min(4 × (cap − 1), room) = **98,685 sat per seat per factory** at the 50,000 line on top of its close, 417,985 in all at 100 sat/vB. **Under #369's capped cover** any seat can burn F + 330 = 20,330 per factory at no cost (V12a): with three payments withheld besides, **32,335 per seat at 5 sat/vB**, the costliest calm-market vector per seat, and 517,360 for 16 seats (table 4.8).

**Top five today by cost to the victim, per incident** (16 members, f = 100; table 4.7):

| # | Vector | Victim | Victim's cost | Attacker's cost | Mitigated today? |
|---|---|---|---|---|---|
| 1 | V1 + V9: a stall of four incoming payments, timed into a spike | host | 319,300 | 0 (free seat; its own payments come back) | Partly: one close per seat per factory; nothing prices it (gaps G1, G2) |
| 2 | V1: a stall, one payment | host | 194,800 | 0 | As 1 |
| 3 | V2: a silent seat that never renews | host | 153,300 only if the wind-down's whole slack sits in a spike; 5,565 at 5 sat/vB | 0 | By design the host pays [S 1143/26:18]; unpriced for a free seat (G1) |
| 4 | V7: the host closes at its chosen moment; a released payment's claim burns | member | up to p − 330 ≤ 99,670: L2 caps p at `channel_sat`, less any balance; needs about 656 sat/vB ((p − 330)/152), far above 100 | its own close in that stretch (more than its 153,300 at f = 100) | Bounded, not removed: CLAIM-SAFETY 0 item 5; the host cannot gain |
| 5 | V7: the host freezes or censors | member | **time**: up to E (the life plus the wind-down); leaving alone costs min(b, its fees above R), so a rational member waits for E, where the channel output pays it everything | the member's custom; forcing before E (or its room at E) | Bounded by `exit.md` 4.4 |

Conditional: under N, 417,985 (four sub-cap payments destroyed plus the close); under #369's cover, 302,430 at 100 sat/vB (one covered payment burned, three withheld), and first per seat in calm markets.

---

## 1. The baseline: limits that bound griefing today

| Limit | Value | Where | What it bounds |
|---|---|---|---|
| `max_accepted_htlcs` | 4 each way (8 outputs per commitment) | `channel.md` 7.5, L3 [C] | Slots per seat; tower blob size |
| `max_htlc_value_in_flight` / `max_in_flight_sat` | default the capacity; host term 78 | L4; `terms.md` 4.6 [C] | Pending incoming value per seat |
| L2 | balance + pending incoming ≤ `channel_sat` | `channel.md` L2, CH-14 [C] | Any single incoming payment, and so any burn of one, in the standard factory: at most 100,000 |
| `payment_min_sat` / `payment_max_sat` | host terms 74 / 76; 200,000 in production builds | `terms.md` 4.6; NO-REFUSALS 2.4 [C, PR 359] | Smallest and largest single payment |
| `UNPROTECTED_MAX` | 1% of the channel, at most 10,000: **1,000** in the standard factory | `channel.md` 1.2, L6 [C] | The member's own trimmed and uneconomic sends |
| `hold_max_s` | proposed 60 s, never above 600 s | `payment.md` PW-D6 [C] | How long the host holds a public payment before the member commits |
| C2, one release at a time | one released, unsettled payment per channel | CLAIM-SAFETY 6.7; NO-REFUSALS NR-2 [C, PR 359] | What a thieving host can take per incident: one payment |
| I-2's patience | the host forces a stalled payee after 15 blocks from an honest offer (6 at the least expiry); about 153 before I-2 | `payment.md` PM-13 (outgoing side), PM-D10; #361 D-claim2-7 [PR 361] | How long a member can stall before the host forces |
| `htlc_min` | 2,220 sat; below it a payment is trimmed (no output) | `channel.md` 1.2, 4.6 [C] | Whether a withheld payment can be timed out or claimed on chain |
| Window D | the host's HTLC-timeout waits D = 144 blocks after its commitment | CLAIM-SAFETY 1.4; #354 CE-1 [PR 354] | The host goes first; the ladder answers |
| Joining fee | 0 to 2,000 sat (T1), **taken from the first payment the member receives** | `terms.md` term 64, T1 [C] | Nothing, for a seat that never settles a payment |
| Seats | free: the owner's recommendation 7 (accepted 2026-12-03), "seats stay free in 1.0; hosts may later set a fee or minimum"; invitation-only valid from Slice 2 (term 38) | THREAT-MODEL-2 HO-3, HO-5 [C] | Sybil cost: none in a public lobby |
| Lobby limits | per seat 10 saved changes / 10 min; 4 × target seats per lobby ever; 1 creation/s bucket; `hello` limits | `messages.md` 5 (line 372, 413) [C] | Lobby churn |
| Transport | 16 handshakes, 4 per address group, 64 connections, 4 MiB queue, ping flood 10 per window | `transport.md` L9, 16 [C] | Connection floods |
| Discovery | 1 index + 4 listing requests / 10 s per source; Tor and onion totals | `discovery.md` H2 [C] | Directory queries |
| Towers | rate limits per connection and address; live sessions per address and per prefix; a total storage budget with a reserve (`quota_full`); public tower `max_blob` 131,072, 20,000 blobs per session, 52,560-block retention | `watchtower.md` 11 [C] | Tower storage and probing |

---

## 2. The designer on griefing, forced closes, who pays, and pricing

Quoted exactly from the raw posts (topic/post:line). The posts do not treat griefing by clients; THREAT-MODEL-2 2.10 says its Lightning-side rows "rest on our own reasoning".

**Who pays for unilateral exits: the LSP, for a silent client.**
- "The assumption is that LSPs are more capable of handling the risk inherent in onchain operation (varying feerates) than typical clients, and so the burden of unilateral close is placed on LSPs." [S 1242/1:46] (COVER-1.0 1.1, #369)
- "What we need is a way to force the LSP to handle unilateral closes and pay for them if the client is so unsatisfied with LSP services that it decides a unilateral close is more palatable." [S 1143/26:9]
- "the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation of those nodes, or else it risks loss of all funds still locked in that part of the sub-tree." [S 1143/26:18]
- "The LSP is thus obligated to publish *and pay for* the unilateral exit of the client." [S 1242/1:393]
- "tree node fees are default-paid by the LSP" [S 1143/13:11]
- "Our goal is that, if the client is unsatisfied with the performance of the LSP, the client can perform a unilateral exit at the expense of the LSP." [S 1143/16:236-238]

**But a client that forces its own close pays for it** (his sample terms, 1242/2:668-676):

> - Fees involved in onchain operations to enforce
>   the closure of your account are paid by you and
>   deducted from your recovered account.
> - Onchain operations to enforce closure require a
>   minimum amount.
>   If your account balance is below the minimum
>   amount after fees, force closure will not recover
>   any of your funds, but neither will the LSP be
>   able to retain your funds.

So the LSP carries the forced exit of a **silent** client (1143/26), and a client that **forces its own** close pays its fees from its account. That supports M9 (an exit fee inside the host's commitment).

**Offline members.** "As the number of users sharing a single UTXO increases, the probability of one or more of them being offline increases. Thus, when scaling to large numbers of end-users, resilience against some of the end-users not being able to come online is a necessity." (1242/1, Introduction). A client that misses the dying period "***MUST*** exit the mechanism, with all the costs implied by the exit" (1143/1). "if `B` cannot come online, the LSP does have to fall back to alternate methods, such as onchain. This can lead to onchain fees needing to be paid, which the LSP would pass on to `A`." (1143/1:263)

**Pricing.**
- "Obviously, the higher expenses will be passed by the LSP to its client." [S 1143/1:404; the same in 1242/1:919]
- "passing on the flatter onchain fee … to the clients in the form of a fixed monthly subscription fee" [S 1242/1:42]
- "Like any checking account, there is a monthly account maintenance fee" [S 1242/2:92-93]
- "The LSP takes on this risk (i.e. the price it quoted remains the same, thus, the LSP has to factor in the risk that other client apps do not come online fast enough)" (1242/2:774-777)

**Deposits and fees against DoS: the whole passage** ("Standard Account Open", 1242/2:492-512):

> The LSP may also require initial deposit, depending
> on the risks the LSP is willing to take on in its
> environment.
> For instance:
>
> - The LSP may require a minimum initial deposit,
>   without deducting any amount from it, to prevent
>   trivial DoS attacks where a botnet just spams the
>   LSP.
>   - The initial deposit may be done in multiple
>     receives, with sending disabled until the
>     minimum initial deposit is reached.
> - The LSP may deduct an initial fee from the
>   initial deposit, again to deter trivial DoS attacks
>   from funded attackers.
> - The LSP may waive the above requirements if it can
>   ban an identifiable individual that attempts to DoS
>   the LSP.
>
> How the above are communicated between the app and the
> LSP are left as an exercise to the reader.

And "Express Account Open" (1242/2:520-527), his sample terms:

> - You must pay a Lightning invoice with at least
>   NNN satoshis, as initial deposit.
> - A fee will be deducted from the initial deposit,
>   of NNN satoshis, or N.N% of the amount deposited,
>   whichever is larger.

So he names three tools, not one: a deposit not deducted (against botnets), an **initial fee deducted from it** (against funded attackers), and banning identified attackers; and an express form paid upfront by invoice. Against a staller the deposit alone does nothing: it is the member's balance, and on a forced close it is paid out on chain at the LSP's expense. The deducted fee is what prices a seat (D-grief-1, D-grief-17).

**Reserves.** "The LSP does not impose channel reserves on the client … because the main purpose of the reserve is to prevent theft attempts from being free" [S 1242/2:142-146].

**The host griefing members** (his stalling host). "The LSP waits for a high-fee period" [S 1143/13:15-25]; his answer is retaliation: "The clients can then retaliate by burning the `L` output to miner fees. Thus, the LSP is incentivized to always ensure that the latest version … gets confirmed" [S 1143/13:38], and the minimum-amount bullet quoted above (1242/2:673-676).

**Not in his posts:** jamming, HTLC slot or value limits, reputation, and mass exits as an attack. The repo treats those in its own words (THREAT-MODEL-2 LN-1, HO-6, HO-16).

**His position in one line:** the LSP carries a silent client's unilateral close by design and passes the cost on in its prices; a client that forces its own close pays its fees; against DoS a minimum deposit, a deducted initial fee, or a ban; on jamming, nothing.

---

## 3. The vectors

Each vector: **who attacks**; **attacker's cost**; **victim's cost** (tables 4.1 to 4.8); **repeats** (per seat, per factory, per period, Sybil); **detection**; **mitigations today**; **gaps**; **in plain Lightning?**; **today, only under N, or only under #369's cover**.

### V1. Withheld incoming payments force the host on chain (member against host)

- **Attack.** The member, as payee, lets the host commit an incoming payment, then neither releases (`update_fulfill_htlc`) nor fails it. The host's outgoing payment toward the member is unresolved at `go_on_chain_by(h_out)`, so PM-13 starts the host's forced exit of the payee at once (`payment.md` line 251) [C]. Before I-2 that came about 153 blocks after the offer; since I-2 about 15 blocks after an honest offer, 6 at the least expiry (#361 D-claim2-7) [PR 361]. I-2 changes the wait, not the cost.
- **Attacker's cost.** 0 sat. The payment fails back to its payer (no routing fee is paid on a failure); the payee's seat ends; the joining fee was never collected (term 64). Its balance, if any, is paid out on chain **at the host's expense**: a free exit.
- **Victim's cost (host).** The I-2 stall: path, commitment with the payment output, sweep, HTLC-timeout with a child and its 330-sat anchor: **3,123 / 7,640 / 38,960 / 194,800** at 1 / 5 / 20 / 100 (16 members; #367 3.2 at `08e3a6b4`, reproduced). With L3's four slots withheld: **4,497 / 13,865 / 63,860 / 319,300**. Each extra payment adds 458 / 2,075 / 8,300 / 41,500. For a payment at or above `htlc_min` the host recovers p: its HTLC-timeout after D returns it, or the member's on-chain claim reveals the preimage. The host's net on each timed-out payment is **−(330 + its child)**, and the timed-out output's second-stage sweep, about 137 vB, which can wait for a calm night (137 sat at 1 sat/vB). **A trimmed payment (below 2,220) has no output**: nothing is timed out or claimed, p goes to fees, and the close recovers nothing: 4,884 / 7,784 / 30,660 / 153,300 at p = 2,219 (p replaces part of the commitment's child bump above 5 sat/vB, so there the loss is the close alone). PM-13's outgoing rule does not distinguish it, so a 1-sat payment forces the same close (G7). An attacker that is denied the trimmed close switches to p = 2,220 and forces it anyway, so M12's real value is sparing **honest** members with a small stalled payment a spike close, not disarming the attacker.
- **The host's upstream side.** The host fails the payment upstream only after its HTLC-timeout confirms, at its commitment's confirmation + D (CLAIM-SAFETY 1.4, #354). So each withheld payment holds one upstream slot on the host's public channels, and p, until about h_out + D + A: for a payment from the public network at most c_m + D + A = 58 + 144 + 6 = 208 blocks (an upper bound: it assumes the commitment confirms at h_out; with I-2's date at tip + 15 plus the path, about 183), at most c_ext = 228, on #361's worked values (a payment from another member is held under its own forwarding delta). A stalling seat jams up to 4 of the host's incoming slots for about a day and a half, on top of the close.
- **Small p: the host's option to fail upstream and stay off chain.** Not in the spec (PM-13 says MUST go on chain). It is not free: the payee knows the preimage, so after the host fails upstream the payee can still take p, on chain (from the host's commitment once it confirms, its direct claim against the host's timeout after D, or at E from the channel output, `exit.md` 3.1, 4.4) **or off chain, by a late `update_fulfill_htlc`**: BOLT 2 has no expiry check on a fulfil, and the host must put it in its next commitment or close. So failing upstream is a **write-off of p** to the member. It is cheaper than forcing when p is below 3,123 / 7,640 / 38,960 / 194,800 if the member cooperates afterwards; if the member stays hostile and must be forced later anyway, that close still carries the payment's output, so the threshold falls to 372 / 2,408 / 33,728 / 189,568 (forced later at 1 sat/vB, the factory's R unchanged; table 4.4). It **converts griefing into theft**, profitable for a self-routing Sybil, so for an untrimmed payment it can only be a host policy with a per-seat budget, never a member-facing rule (D-grief-2).
- **The trimmed write-off, and its loop.** For a trimmed payment the member cannot claim on chain, but **can still claim off chain by a late fulfil** while the channel goes on. So the first form of M12 (write off and keep the channel) is a loop for a self-routing seat: pay its own seat four trimmed payments of 2,219; withhold them to the host's date (about 15 blocks); the host fails upstream, so the sending wallet is refunded; the seat fulfils all four and is credited 8,876; the slots are free again; repeat. That is **8,876 per seat per round, 9.6 rounds a day, 85,210 sat per seat per day** (table 4.4), for as long as the seat lasts. M12 is therefore redesigned (section 6, D-grief-12): the write-off **ends the seat**. The host never signs a commitment that credits a fulfil of a written-off payment (it stays as fee on every commitment, and no one can claim it on chain), offers the seat no new payment, **keeps signing the updates that settle or fail the seat's other pending payments**, and forces the seat with slack on a calm night (D-feetime-3) once those are resolved. The host's cost is then at most **4 × 2,219 + one calm close: 11,541 in a factory created at 1 sat/vB (R = 2), 13,893 at R = 5**; with M3's one pending payment per unseasoned seat, 4,884 and 7,236; against 153,300 for forcing four trimmed payments at 100 sat/vB; once per seat (table 4.4).
- **M12 and the seat's other pending payments** (rev370a RM1). Round 3's M12 signed no further update for the frozen channel. A seat can hold, besides the trimmed payment, up to 4 outgoing payments and (once seasoned) untrimmed incoming ones. Frozen, none of them could be settled off chain: after the host paid an outgoing payment downstream it could collect only on chain before the member's expiry, so the attacker, or an honest member that was offline past the date with payments in flight, set the moment of the close. Round 4 narrows the freeze to the written-off payment and to new payments. The orderings (table 4.9):
  - **(a) No other payment pending:** the calm close (4,884 / 7,236 at R = 2 / 5).
  - **(b) Other payments pending, the member answers** (the honest case): they settle or fail off chain as usual, then the calm close. Same cost as (a); the honest member's other payments complete.
  - **(c) The member withholds another payment** (an incoming fulfil past its date, or its signature after the host fulfils an outgoing one): the host is forced at that payment's own deadline, at the market then: 5,342 / 9,859 / 38,960 / 194,800 at 1 / 5 / 20 / 100. That is **exactly today's close** for the same payments (PM-13, no M12): M12 adds nothing the seat could not already force, and the written-off p is in both.
  - **(d) The member sends a fulfil for the written-off payment, before or among other updates:** the host signs no commitment that includes it. It answers with an `error` and disconnects; on reconnection the unsigned update is dropped (BOLT 2 `channel_reestablish`), so the member can send its other updates without it. A member that insists blocks every later update: that is (c), priced the same.
  - **(e) Payments held for the seat at the host and not yet offered** fail upstream at once, as for a leaving channel (PM-10 step 3, `temporary_channel_failure`). That is NO-REFUSALS' class S ("the channel ends"), not a new refusal class: the seat's close is scheduled.
- **Repeats.** Once per seat per factory: the host's commitment on chain ends the channel. Across factories the attacker needs a new seat. **Sybil**: n free seats give n closes (table 4.3).
- **Detection.** Immediate and certain: the member's missing fulfil is visible to the host within the hold. Who did it is known by seat key; a fresh key escapes blame (HO-4).
- **Mitigations today.** I-2 makes the stall short (one forced exit after 15 blocks, not 153; the upstream slots still wait out D); PM-14 L8a orders the payee's last move A blocks before the host's date, so **an answering payee never makes the host force** (#361); HH-14a (owed) asserts the host's outcome on the payment.
- **Gaps.** G1: seats are free and the joining fee is collected only on success, so the attacker's cost is 0. G2: the attacker picks the moment (V9). G7: PM-13 forces for a trimmed payment.
- **Plain Lightning.** The same in kind: BOLT 2 requires the offering node to fail the channel when an HTLC it offered reaches its timeout deadline, so a final payee that withholds forces its peer's close before the upstream expiry; for dust HTLCs implementations (for example LND's channel arbitrator) do not go on chain [P]. Lightning's peer opened and funded its own channel, so a Sybil costs an on-chain open each time. **Factory-specific:** the close publishes a tree path (587 vB in the 16-member tree, more than a Lightning commitment), the seat is free, and the host pays the member's exit.
- **Under N.** Worse: the host's timeout **destroys** each withheld payment below the cap, on top of the close. COVER-1.0 5.6 counts one payment (49,999 at the 50,000 line); with L3's four slots a seat withholds up to four, bounded by L2's room, so **up to 98,685 per seat per factory** (the receiving room), 1.58 million for 16 seats. Today the host gets p back (trimmed payments aside).

### V2. A member goes silent or refuses to renew (member against host)

- **Attack.** The member joins and never comes back, or comes back and never renews or closes.
- **Attacker's cost.** 0 sat (free seat). An honest offline member does the same by accident; 1242/1 calls offline members "a necessity" to tolerate.
- **Victim's cost (host).** A straggler: its path (published anyway to carry its siblings, LADDERING-DESIGN 7.2 item 3) plus the cheaper of its commitment and sweep or leaving its channel output to E: **2,665 / 5,565 / 30,660 / 153,300** (#367 3.2). Leaving the seat untouched to E loses the room and overhead: about 101,765.
- **The 15-block patience.** Does not apply here: a silent seat with no payment in flight is forced at `host_spare_by` / `host_force_by` (`exit.md` 4.4), with up to the wind-down's slack, so the host can pick a calm night (#368 3.4, D-feetime-3). **The 100 sat/vB figure applies only if the whole slack sits in a spike.** Only a silent seat **with a payment pending** is V1.
- **Repeats.** Per seat per factory life. Sybil: table 4.3 (64 silent seats: 356,160 at 5 sat/vB).
- **Detection.** At renewal (no check-in); not attributable beyond the seat key.
- **Mitigations today.** The design accepts it (HO-11, "accepted; under design 2 the host pays (1143/26)"); HO-5 asks for invitation-only design-2 lobbies before balances; #367 prices 2% stragglers into overhead.
- **Gaps.** G1 (free seats).
- **Plain Lightning.** An LSP's client that disappears costs one commitment close, about 200 vB, from the LSP. **Factory-specific:** the path, and the designer's rule that the LSP pays.
- **Under N.** Unchanged.

### V3. Slot and liquidity jamming of the host by members (outgoing, incoming, across factories)

- **Outgoing.** The member pays a node it controls that holds the payment until near its expiry. The host's outgoing public channel carries one slot and the amount per payment. Per seat at most **4** slots (L3; the wallet refuses a fifth with `too_many_pending`, `channel.md` 7.5). To fill one public channel of 483 slots takes 121 seats; of 30 slots, 8 seats (table 4.5). The amount locked is the member's own balance (at most the capacity), so liquidity jamming locks the attacker's capital as much as the host's: 100,000 sat held 2,016 blocks is about 192 sat at 5% a year to each side. The host never goes on chain **on the member's channel** for it: it fails the member's payment back once the downstream one resolves. If the downstream holder lets its HTLC reach its deadline, the host closes its **public** channel to that node, as plain Lightning does.
- **Incoming.** A member cannot hold its own incoming slot for long: past about 15 blocks the host forces it (V1). But the stall **does jam the host's incoming side**: each withheld payment keeps its upstream slot on the host's public channel, and p, until the host's HTLC-timeout confirms after D, at most about 208 blocks for an external payment (V1). Four slots per stalling seat, for one close each: n Sybil stalls hold 4n of the host's incoming public slots for about a day and a half. An outsider cannot hold a member's incoming slot: the member settles or fails at once.
- **Offline members** (rev370b L4). The host holds a public payment up to `hold_max_s` (60 to 600 s; PW-16, HN-9b) on an upstream slot while it tries to reach the member, with no fee on failure. A public payer reaches a member only through a hold invoice the member itself asked for (PW-11, PW-14), and each is accepted once; a payment from another member needs the payee connected (PM-10 step 3). So holds for an offline member are bounded by **the member's own open invoices**: an outsider holding one of them can occupy one slot for `hold_max_s`, once per invoice (V11j).
- **C2.** Releases one at a time; with an honest host a burst of four settles in about 5.6 s on clearnet (NO-REFUSALS 2.3). A fifth payment arriving meanwhile is failed by the host for capacity (D-norefuse-20): a member-visible DoS only an honest burst causes.
- **Across factories.** All of a host's factories share its public channels, so n seats in any of its factories can each hold 4 outgoing slots on them. The member's in-flight limits L2 to L6 protect the member, not the host's public channels.
- **Attacker's cost.** Routing fees: none on a failed payment. Its own capital time. **The joining fee**: outgoing holds need a balance, so the seat has settled an incoming payment and term 64 has taken the joining fee (0 to 2,000 in T1), plus T2's fees on that payment. Seats are otherwise free.
- **Victim.** Other members' payments over the jammed public channel fail; the host loses forwarding income. No sats on chain.
- **Repeats.** Indefinitely, per period of CLTV (up to about two weeks per hold); Sybil linear.
- **Detection.** Long-held outgoing payments per seat are visible to the host.
- **Mitigations today.** L3's 4 slots per seat; HO-6 (planned, the HTLC cap). **Gaps.** G3: no host-side per-seat bucket on its public channels, outgoing or (for stalls and offline holds) incoming; members share the host's slots with outsiders.
- **Plain Lightning.** Identical: slot and liquidity jamming (Mizrahi and Zohar, "Congestion Attacks in Payment Channel Networks", FC 2021, on slot and liquidity locking), with the same answer in progress there: unconditional fees and local reputation (Shikhelman and Tikhomirov, "Unjamming Lightning", Chaincode Labs 2022); HTLC endorsement (bLIP 4, experimental; lightning/bolts #1071 was a draft and is closed) [P]. A factory's members are the host's own clients, which makes per-seat budgets easy: the host knows every seat.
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
- **Under the write-off option** (V1): the attacker gains p each time, up to the host's threshold; with the trimmed write-off in its first form, 85,210 sat a seat a day (the loop). That is why the untrimmed write-off cannot be a rule (D-grief-2) and the trimmed one must end the seat (D-grief-12).
- **Under N:** the host's timeout destroys p, and the host then fails the payment back upstream, so the attacker's own money returns and the **host** loses p: up to the cap per seat per factory.
- **Under #369's cover:** the attacker's own covered payment lets it burn F + 330 (V12a).
- **Plain Lightning.** Self-payment circular routes are used for jamming and probing there too [P]. **Factory-specific:** the free seat and the tree path.

### V6. Mass exits and many members forcing tree levels at once (who pays)

- **Attack or accident.** Many members leave alone together, or many go silent before E, or a Sybil holds many seats of one factory.
- **Who pays.** Members leaving alone pay their own fees above R (685 / 25,690 at 5 / 20; at 100 sat/vB 148,330, which is more than any balance can be in the standard factory, so no member leaves alone then: it waits for E, #367 2.9); the host loses its prepaid share and pays its sweep (2,755 / 5,655 / 7,710 / 18,670 at 1 / 5 / 20 / 100). Silent members: the host pays everything ("the burden of unilateral close is placed on LSPs" [S 1242/1:46]). **Together is cheaper per member** than alone, because shared tree nodes are paid once: all 16 silent at once cost 1,248 / 2,810 / 15,048 / 75,238 per member against a lone straggler's 2,665 / 5,565 / 30,660 / 153,300 (table 4.2). Per 16-member factory at 100 sat/vB: about 1.2 million.
- **The real risk is timing and block space.** Forcing concentrates before `host_force_by`; a spike there multiplies it (V9). A host with 10,000 seats all silent publishes on the order of 6 MvB [R]: blocks can carry it, but at the market of that week (HO-16: "the host cannot finish forcing silent members before `host_force_by`"; for each one it misses it loses that seat's room).
- **Mitigations today.** The design's (the host pays); #367's float; #368's level-3 pause on new factories and renewal offered instead of on-chain payouts (D-feetime-6); routine forcing on calm nights with slack (D-feetime-3).
- **Gaps.** G4: no rule caps how many silent seats a host must force in one window; HO-16 is planned, untested.
- **Plain Lightning.** "Forced expiration spam" is named in the Lightning paper (Poon and Dryja 2016, 9.2) [P]; a mass close of an LSP's channels has the same shape. **Factory-specific:** the LSP pays the members' exits, and the paths are longer; sharing nodes softens it.
- **Under N.** Unchanged.

### V7. The host griefing members (delay, freezing, withholding, end-date tricks, LH-1)

- **Withholding a revocation** after the member released (CLAIM-SAFETY 1.6). Cost to the member: **time**, the whole channel balance until the host closes or until E (15 days on average, 30 at most, plus 3 dying days); a payment below its protection level can be lost whole in a fee stretch (10,000 sat in 17% of 30-day lives in 2024–2026, 50,000 in 5.7%; CLAIM-SAFETY 0 item 2); at most one payment per channel per incident (C2). Host's cost: the customer, the routing fee, and its close when it closes.
- **The burn the host chooses.** Closing at a moment of its choice, the host sets the fee the member's claim pays: up to p − 330 (CLAIM-SAFETY 0 item 5: about 115,000 in 2024–2026 and 212,000 since 2017, for payments large enough). In the standard factory L2 caps any incoming payment at `channel_sat` less the member's balance, so the burn is at most **min(212,000, `payment_max_sat`, `channel_sat` − b) − 330 = 99,670** at b = 0, and less with any balance; it needs the claim's 152 vB to price out at (p − 330)/152, about **656 sat/vB** for the largest. It cannot gain (CLAIM-SAFETY 4.3), and its own close in that stretch costs it more than 153,300.
- **Freezing / censorship** (refusing to forward, or going silent). The member's way out is leaving alone, at its own fees above R, or waiting for E, where the channel output pays it everything (`exit.md` 4.4). Leaving alone costs min(b, its fees): 685 at 5 sat/vB, but at 100 sat/vB its 148,330 exceeds any balance, so a rational member **waits**. The cost to the member is **time**, up to the life plus the wind-down (about 33 days at the 30-day term), not sats. A host that freezes to E loses its room (about 101,765), so it must force before E (Z-5).
- **Refusing migration** (HH-5), **lying about fees** (HH-6), **racing the payout** (HH-7, LH-1 B-28: a late host replaces the payout with its commitment and keeps the difference between capacity and balance; #360 recommends LH-1 (b)). **Sending no wake-ups** makes members miss migration (LADDERING-DESIGN puts wake-up pushes later), which is V11i.
- **Repeats.** Per member, every factory; a host can grief all its members at once (CLAIM-SAFETY 1.3 item 6, "one spike robs every member", answered by window D and the ladder).
- **Detection.** #368 4.4's tagged incidents A1 to A6, counted per stretch against other hosts (D-feetime-7).
- **Plain Lightning.** A Lightning peer can also stall and close at a bad moment; the factory-specific parts are the choice of moment for a coinless member's claim and the time trap to E. Addressed as far as the designs reach (CLAIM-SAFETY, NO-REFUSALS, #360).
- **Under N.** A spiteful host can destroy a withheld member payment below the cap at its own close's cost (COVER-1.0 5.6); today it cannot destroy it.
- **Under #369's hold.** V12b.

### V8. Towers and watchers

- **(a) Update spam against one member.** Every channel update gives the member's towers blobs: per revoked host state one state blob (9,216 bytes, `watchtower.md` WT-3) and one backup blob (2.4), so **20,544 bytes per payment** at each tower, backups included (`channel.md`, changes of 2026-12-17, rev306a L2); 18.46 MB per 1,000 payments is the state blobs alone. Updates can be pushed **for no fee**, but not by anyone (corrected in round 4): a public payer reaches a member only through a hold invoice the member asked for (PW-11, PW-14), accepted once, so it cannot send unknown hashes. **Another member with a balance** can: the host forwards a member-to-member payment for any hash (PM-10 checks no invoice), so it is committed, then failed (`channel.md` 7.4, "Fail back"), which is two revoked states in each channel, no fee, and the payer's balance as capital. The member's own invoices, paid and then failed by the member, do the same (self-spam). Backup blobs are stored under a session (2.4), so they count against its 20,000 blobs [R]: **5,000 failed payments fill a public-tower session**; settled payments at 1 sat would cost about 10,005 for the same (table 4.6). Storage is cheap (about $0.004 a month for 10,000 payments), so the effect is quota exhaustion: the member must open new sessions, and while no counting tower acknowledges, its releases wait (L9) and incoming payments fail back after 10 minutes (NO-REFUSALS 4.3).
- **(b) The free public tower's whole budget** (rev370a M2b). `watchtower.md` 11: the tower "MUST refuse `session_open` (`quota_full`) when the free part of its budget is below a reserve", keeps accepting existing sessions' stores until the whole budget is used, and keeps blobs up to 52,560 blocks. Failed payments pushed into many members' channels (from payer seats with a balance, or by members failing their own invoices) fill **the project's preselected free tower for everyone**: 100 GB takes 4.9 million failed payments, about 1.4 hours across 1,000 channels at one a second each [A]; 1,000 GB about 13.5 hours (table 4.6). Then new members get `quota_full` and have no counting tower, so their releases above `UNPROTECTED_MAX` wait (L9) until they add another tower; once the whole budget is used, existing members' stores are refused too. The attacker pays no fee: only payer seats with a balance (each has settled one payment, so term 64's joining fee, 0 to 2,000, was taken once) and their capital. The binding limits are the operator's budget and the one-year retention, not the storage price. Under M10 as narrowed in round 4 (a budget of failures each seat itself causes), filling 100 GB in a day takes about 4,868 payer seats with a balance (table 4.6, at 1,000 a seat a day [A]). Per-address session caps do not help: the blobs are written by the victims' own sessions.
- **(c) A per-victim budget would be an outsiders' lever** (rev370a RM2). Round 3's M10 counted failed incoming updates **per payee seat**, and over budget made that seat's further incoming payments wait, then fail after `hold_max_s`. The failures are the payer's doing, so any member with a balance could exhaust another member's budget and have its honest payments failed, for no fee: a class F refusal ("a budget is full", NO-REFUSALS 1) that the payee did nothing to cause, and the lying-server problem of round 2 with another trigger. Round 4's M10 counts only failures **the seat itself causes** (its own sends that fail, fail-backs of its own invoices, withheld fulfils), and over budget delays only that seat's own new sends and invoice requests; a payee is never slowed or failed because a payer's payments failed (D-grief-18).
- **(d) Session floods** against the public tower: bounded by its rate limits per connection and address, and live sessions per address and prefix (`watchtower.md` 11).
- **(e) Replacement cycling or pinning** against fee-paying towers' P2A children (REPLACEMENT-CYCLING; HH-4).
- **Griefing by towers.** A tower that never acknowledges stops the member's releases (HH-15a); one that acknowledges and drops (HH-15b, HH-15f); a host-run tower never counts (HH-15d); a tower cannot frame the host (HH-14b).
- **Plain Lightning.** The same: towers store one blob per state (BOLT 13 draft: paid slots against storage abuse) [P].
- **Gaps.** G5: no rate on failed updates a seat causes, as payer or as the issuer of its own invoices; `payment_min_sat` optional (it adds capital, not cost, to failed payments); G10: one free public tower's budget is shared by every member.
- **Under N.** Unchanged.

### V9. Fee-market timing used for griefing (the FEE-TIMING monitor)

- **Member against host.** The attacker chooses when to stall (V1). The monitor (#368 4.2, five levels on public data) tells it when a spike has begun, as it tells everyone. Moving a stall from 5 to 100 sat/vB multiplies the host's cost 25-fold (7,640 to 194,800; four payments 319,300). I-2's 15 blocks leave the host no room to wait the spike out (the upstream expiry comes first), except by the write-off.
- **Host against member.** The host picks its close in a stretch already under way (#368 finding 4: "timing cannot defend against a cheating host"), to burn the member's claim (V7).
- **A lying or faulty fee server** (rev370a M4, rev370b M5). #368's monitor takes the **higher** reading of the counted servers and climbs at once ("fails closed"); its premise is that a high reading only moves optional work and banners. Fee-level **gating of payments** (round 2's M3: k = 1 at level ≥ 2, none to unseasoned seats at level ≥ 3) breaks that premise: one lying counted server could hold or fail incoming payments to every unseasoned seat of every host that reads it, for at least 144 blocks. Round 3 removes the fee input from the pending cap (M3: one pending payment per unseasoned seat at every level). Any later fee-level tightening must use the higher reading **only for alerts**, and block only on the host node's own estimate **and** two counted servers agreeing (D-grief-16).
- **Detection.** #368 A1 to A6 tag incidents with the level (host side); nothing yet tags member stalls by level.
- **Mitigation.** M3's flat cap takes the four-slot multiplier off unseasoned seats (319,300 to 194,800) without any fee input; the host may already pause new factories at level 3 (D-feetime-6).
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

- **V11a. Spoiling signing rounds** (creation and renewal). One member that withholds nonces or partial signatures stops the round for all. Creation: H2, H11, after partials a retry costs a new funding outpoint (HO-1, defended by tests). Renewal: T-7, "sockpuppets fill a day's rung, or check in and never sign": standby seats, removal of non-signers, retry the next rotation day (LADDERING-DESIGN T-7, R17). Fresh keys escape blame (HO-4, not planned). Laddering is covered by T-7. Plain Lightning has no n-party round; **factory-specific**.
- **V11b. Free seats collecting payouts** (HO-5, HH-8): a silent seat receives its capacity at E if the host does not force it; the host forces it (V2).
- **V11c. Pinning and replacement cycling of the host's forced path during a stall** (HO-15; the 2023 disclosure, CVE-2023-40231 to -40234). The payee, with a colluding upstream payer, cycles the host's tree steps, commitment or HTLC-timeout (P2A anchors are anyone's, `exit.md` 5.5) until the upstream expiry, then claims downstream: V1 turned into theft of p. Defence: the router's dated path with the payment in every step's stake (EX 5.4, planned). HO-15's host-side `max_htlc` is at least 5,000,000 sat by default, so no cap binds; the take is bounded per seat only by L2's room and L3's slots. Planned, untested (HH-4 covers pinning of payouts, not this).
- **V11d. Probing** members' balances through the host (LN-3): privacy, not money; as Lightning.
- **V11e. The close request.** A `close_request` makes the host answer with a cooperative close (CH-21), whose fee the host pays at R (`close.md` 3). Cheaper for the host than a forced exit; a member asking for it is not griefing.
- **V11f. Revoked-state bound with trimmed payments.** Up to `UNPROTECTED_MAX` + 4 × (`htlc_min` − 1) = 1,000 + 8,876 = **9,876 sat** in the standard factory (18,876 at the 10,000 ceiling, NO-REFUSALS' general figure) for a member if the host publishes a revoked state after small incoming payments settle one by one; the host forfeits its whole output (NO-REFUSALS 2.4, D-norefuse-21).
- **V11g. The straggler's free exit.** A member with a balance that wants out on chain does better by going silent than by leaving alone: the host pays its exit (685 sat saved at 5 sat/vB; at 100 sat/vB min(b, 148,330), all of a standard balance). The designer's rule for silent clients makes this rational; only pricing answers it (G6), and his sample terms (1242/2:668-670) charge a client its own forced close.
- **V11h. Siblings of a forced member.** A forced path puts shared tree nodes on chain. The siblings' money is unchanged (every shared output has its payout at E, `exit.md` 3.1), and their channels go on; their part of the factory can no longer end by a cheap reaping, and the host's prepaid fees on those nodes are spent (CLAIM-SAFETY 1.5). A griefer makes the host pay for the siblings' shared steps too: that is in the straggler and stall figures (the whole path). HH-G14 asserts the siblings' balances.
- **V11i. The host leaving a member out of renewal** (HH-5, censored migrations), or sending no wake-ups: the member's way out is then E or its own exit, possibly in a spike (V7's figures). Covered by HH-5.
- **V11j. Holds for offline members and wake-up spam** (rev370b L4). An outsider pays an offline member's open invoices; the host holds each payment up to `hold_max_s` on an upstream slot and tries to wake the member, with no fee on failure. Each invoice is accepted once (PW-11, PW-14) and member-to-member payments need the payee connected (PM-10 step 3), so the holds are bounded by the invoices the member itself published. It jams the host's incoming slots (V3) and spams any wake-up mechanism, which no spec rate-limits yet. Answer: M13's count of held payments per upstream source (the previous hop), never per payee, so an outsider's holds never fail a payment to another of the member's invoices; and a wake-up rate per seat when wake-ups are specified.
- **V11k. Neighbours in liquidity sales** (after 1.0, Slice 4b). A leaf neighbour that withholds its co-signature of a sale ("by simply not co-signing a spend" [S 1242/1:525]; SPARE-LIQUIDITY) stops the sale, or forces the shared leaf on chain. Priced when sales are designed.
- **V11l. Capital locked twice when a member moves between factories.** While a move is in progress the host funds the new channel before the old one's capacity is free; a member that starts moves and abandons them locks the host's capital twice for the window. Capital only; bounded by the move protocol's deadlines (LADDERING-DESIGN).

### V12. #369's capped cover and its hold (only if #369 is adopted; COVER-1.0 at `5953a9fa`)

- **V12a. The cover drain** (0R.0 item 3, 0R.4, 0W.7). With the allowance paying first, "any member can burn F + 330 per seat and factory" through the highest rung it pays nothing on: **20,330 at F = 20,000**, at no cost to itself, once per seat (the channel ends). #369 withdrew its per-factory budget B: "the host's worst case is seats × (F + 330) per factory (325,280 at 16 seats)", priced up to 6.5% draining seats a seat-month, with per-seat terms N_s (covered only after N_s settled payments, default 0) and k_c as the host's levers. **With a free seat it adds to V1 on the same seat**: one covered payment burned plus three withheld costs the host **24,455 / 32,335 / 76,750 / 302,430** at 1 / 5 / 20 / 100 sat/vB, above the four-payment stall at f ≤ 5 (13,865 at 5), so if 1.0 takes capped cover it is **the costliest calm-market griefing per seat**; 517,360 for 16 seats at 5 sat/vB (table 4.8). With M3's one pending payment per unseasoned seat it is 26,110 at 5.
  - **No answer may add a refusal** (rev370a RM3). The owner ruled "I don't want refusals of payments" (D-norefuse-0, #359), and decided that a payment without host cover follows the member's three-mode setting (D-chat-18: Smart, the default, accepts when the member's balance can back it and otherwise returns it to the sender; Always accept with a notice; Never). Under the zero-balance gate no member can back anything, so Smart acts as Never. Round 3's answer, N_s = 1 with Smart as written, would therefore **return a coinless newcomer's first untrimmed payment** (COVER-1.0: "With N_s > 0, a newcomer's first payments would be returned. That is why N_s = 0 is the default for 1.0"; a class F return, D-cover10-44). Withdrawn.
  - Answers that add no refusal (D-grief-14, Q5):
    - (a) **accept, N_s = 0**, priced per seat as #369 does (seats × (F + 330) per factory, up to 6.5% draining seats a seat-month);
    - (b) **the seat price** (D-grief-1, Q1 (b)) at F + 330 or above, invitation-only lobbies (M1) until then: the drain then costs the attacker at least what it costs the host;
    - (c) **cover only after N_s = 1 settled payment, the first payment still accepted uncovered**: a payment uncovered only because N_s is not reached is released uncovered under Smart as under Always, with the notice "received without host cover"; only Never returns it, as the member chose. Smart's returns stay what COVER-1.0 says they are in 1.0: cover denials. The newcomer's first payment carries the uncovered claim's risk (if the host forces it on chain, network fees come out of it, 0R.6 row 1), and the drain then needs one settled payment first, so term 64's joining fee (0 to 2,000) is collected before cover applies. It does not price the drain (2,000 against 20,330) unless the joining fee is raised to F + 330, which the newcomer would pay from its first payment. It changes Smart's wording in COVER-1.0 (the owner's D-chat-18): **[OPTIONS]** for the owner;
    - (d) N_s = 1 with Smart as written (rejected: the refusal above).
- **V12b. The hold with a way out** (0W.1 to 0W.4). A host that withholds settlement of a released, untrimmed payment leaves the member a choice: wait (the first calm block, the host's commitment or E, up to about 4,750 to 4,950 blocks at the 30-day term) or **leave now**, giving up about 140 sat in calm with #369's delay, or the payment itself after h without it. This is V7's freeze in a new form, with its own cost table (0W.2, W1/W2). Trimmed payments are exempt (0W.1 item 1), which removes the 1-sat lever of the absolute hold. The member's "leave now" is an own exit: the host loses its prepaid share and pays its sweep (table 4.1), the member pays above R. "A pending leave stops new releases" (0W.1 item 5) is the member's own choice and **not a new lever** for either side. After a restore on a new device the way out is the person's choice with the risk shown (0W.4a).
- **Repeats.** V12a once per seat per factory; V12b per released payment the host withholds.
- **Today.** Neither exists until #369 is adopted.

---

## 4. The numbers (model output)

Every table below is printed by `python3 -I tools/grief/model.py`; CTest `grief_model` fails if one differs. Figures in parentheses are dollars at BTC = $100,000.

### 4.1 What one incident costs, per seat

| Incident | Who pays | f = 1 | f = 5 | f = 20 | f = 100 |
| --- | --- | --- | --- | --- | --- |
| Straggler (silent, no renewal): path + cheaper of force or E | host | 2,665 ($2.67) | 5,565 ($5.57) | 30,660 ($30.66) | 153,300 ($153) |
| I-2 stall, one withheld incoming payment | host | 3,123 ($3.12) | 7,640 ($7.64) | 38,960 ($38.96) | 194,800 ($195) |
| I-2 stall, one trimmed payment (below 2,220): close + p lost, at p = 2,219 | host | 4,884 ($4.88) | 7,784 ($7.78) | 30,660 ($30.66) | 153,300 ($153) |
| I-2 stall, four withheld (L3's maximum) | host | 4,497 ($4.50) | 13,865 ($13.87) | 63,860 ($63.86) | 319,300 ($319) |
| Each further withheld payment in the same close | host | 458 ($0.46) | 2,075 ($2.08) | 8,300 ($8.30) | 41,500 ($41.50) |
| Each timed-out payment's second-stage sweep (can wait for a calm night; at 1 sat/vB) | host | 137 ($0.14) | 137 ($0.14) | 137 ($0.14) | 137 ($0.14) |
| Member leaves alone: the host's prepaid share lost and its sweep | host | 2,755 ($2.75) | 5,655 ($5.66) | 7,710 ($7.71) | 18,670 ($18.67) |
| Member leaves alone: its own fees above R | member | 137 ($0.14) | 685 ($0.69) | 25,690 ($25.69) | 148,330 ($148) |
| Host left the seat to E: room and overhead lost | host | 100,967 ($101) | 101,765 ($102) | 101,765 ($102) | 101,765 ($102) |

### 4.2 By factory size, and mass straggling

| Members | f | R | Straggler | I-2 stall (1) | I-2 stall (4) | All members silent at once, per member | Whole factory left to E, per member |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 4 | 1 | 2 | 1,919 | 2,377 | 3,751 | 1,202 | 100,920 |
| 4 | 5 | 5 | 4,060 | 6,135 | 12,360 | 2,716 | 101,671 |
| 4 | 20 | 5 | 22,540 | 30,840 | 55,740 | 14,540 | 101,671 |
| 4 | 100 | 5 | 112,700 | 154,200 | 278,700 | 72,700 | 101,671 |
| 16 | 1 | 2 | 2,665 | 3,123 | 4,497 | 1,248 | 100,967 |
| 16 | 5 | 5 | 5,565 | 7,640 | 13,865 | 2,810 | 101,765 |
| 16 | 20 | 5 | 30,660 | 38,960 | 63,860 | 15,048 | 101,765 |
| 16 | 100 | 5 | 153,300 | 194,800 | 319,300 | 75,238 | 101,765 |
| 64 | 1 | 2 | 3,411 | 3,869 | 5,243 | 1,260 | 100,979 |
| 64 | 5 | 5 | 7,070 | 9,145 | 15,370 | 2,834 | 101,789 |
| 64 | 20 | 5 | 38,780 | 47,080 | 71,980 | 15,174 | 101,789 |
| 64 | 100 | 5 | 193,900 | 235,400 | 359,900 | 75,872 | 101,789 |

"All members silent at once" publishes every tree transaction once and forces each member (or leaves its output to E, whichever is cheaper). "Whole factory left to E" is the host's own failure (#367).

### 4.3 Sybil seats

| Seats | Attacker's cost (seats are free; join fee unpaid) | Host, straggling, f = 5 | Host, stalls, f = 5 | Host, stalls, f = 20 | Host, stalls, f = 100 | Extra under N (four slots, at most the room) |
| --- | --- | --- | --- | --- | --- | --- |
| 1, one per factory (upper bound) | 0 sat + capital time | 5,565 ($5.57) | 7,640 ($7.64) | 38,960 ($38.96) | 194,800 ($195) | 98,685 ($98.69) |
| 16, one per factory (upper bound) | 0 sat + capital time | 89,040 ($89.04) | 122,240 ($122) | 623,360 ($623) | 3,116,800 ($3,117) | 1,578,960 ($1,579) |
| 64, one per factory (upper bound) | 0 sat + capital time | 356,160 ($356) | 488,960 ($489) | 2,493,440 ($2,493) | 12,467,200 ($12,467) | 6,315,840 ($6,316) |
| 256, one per factory (upper bound) | 0 sat + capital time | 1,424,640 ($1,425) | 1,955,840 ($1,956) | 9,973,760 ($9,974) | 49,868,800 ($49,869) | 25,263,360 ($25,263) |
| 16, one whole factory (shared nodes) | 0 sat + capital time | 44,965 ($44.97) | 78,165 ($78.17) | 373,560 ($374) | 1,867,800 ($1,868) | 1,578,960 ($1,579) |

Per factory a seat forces one close; the attacker needs as many seats as closes. The rows "one per factory" are upper bounds (each seat pays its whole path); seats sharing one factory share its nodes (last row). "Extra under N" applies only under proposal N: four withheld sub-cap payments per seat, at most the room.

### 4.4 The host's write-off for small p, and the trimmed write-off

| f now | Force now (I-2 stall) | Write-off cheaper below p, member cooperates after | Write-off cheaper below p, member stays hostile (forced later at f = 1) | Trimmed p (below 2,220): forcing now costs, p included | Four trimmed: forcing now (4 x 2,219) | Four trimmed under M12 (a seasoned seat): forced at f = 1 with slack, the factory's R | One trimmed under M12 (M3's one pending payment): forced at f = 1 with slack, the factory's R |
| --- | --- | --- | --- | --- | --- | --- | --- |
| 1 | 3,123 | 3,123 | 372 | 4,884 at p = 2,219 | 11,541 | 11,541 | 4,884 |
| 5 | 7,640 | 7,640 | 2,408 | 7,784 at p = 2,219 | 14,441 | 13,893 | 7,236 |
| 20 | 38,960 | 38,960 | 33,728 | 30,660 at p = 2,219 | 33,761 | 13,893 | 7,236 |
| 100 | 194,800 | 194,800 | 189,568 | 153,300 at p = 2,219 | 153,300 | 13,893 | 7,236 |

| M12's first form (keep the channel, credit a late fulfil): the loop | Value |
| --- | --- |
| Written off and then credited per round per seat (4 x 2,219) | 8,876 |
| Rounds a day (one per 15 blocks, I-2's date) | 9.6 |
| Taken from the host per seat per day | 85,210 |

A write-off gives the member p (it can claim an untrimmed p on chain or at E, and any p off chain by a late fulfil while the channel goes on). Under M12 (round 4) the seat is frozen for the written-off payment and for new payments at the first write-off: no late fulfil is credited, its other pending payments are still settled or failed off chain, and the close waits for a calm night (here 1 sat/vB [A]), so its cost does not depend on the market at the time of the stall. The factory keeps the R frozen at its creation (term 32): 2 for a factory created at 1 sat/vB, 5 otherwise (rev370a RL1).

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

| Payments pushed into one channel | State blobs per tower (MB) | Tower sessions filled (20,000 blobs each; 4 blobs a payment, backups included) | Attacker's cost, unknown hash sent from a member's channel (committed, then failed) | Attacker's cost, settled at 1 sat each | Tower storage a month |
| --- | --- | --- | --- | --- | --- |
| 1,000 | 18.5 | 0.2 | 0 (no fee on failure; the payer seat's balance as capital) | 2,001 ($2.00) | $0.0004 |
| 10,000 | 184.6 | 2.0 | 0 (no fee on failure; the payer seat's balance as capital) | 20,010 ($20.01) | $0.0037 |
| 100,000 | 1,846.0 | 20.0 | 0 (no fee on failure; the payer seat's balance as capital) | 200,100 ($200) | $0.0369 |

| The free public tower's whole budget (V8b) | Failed payments to fill it | Hours, 100 channels | Hours, 1,000 channels | Attacker's cost | Under M10 (round 4, 1,000 failed sends per payer seat a day): payer seats to fill it in a day |
| --- | --- | --- | --- | --- | --- |
| 100 GB (20,544 bytes a payment, 1 a second a channel) | 4,867,601 | 13.5 | 1.4 | 0 (no fee on failure; payer seats with a balance) | 4,868 |
| 1,000 GB (20,544 bytes a payment, 1 a second a channel) | 48,676,012 | 135.2 | 13.5 | 0 (no fee on failure; payer seats with a balance) | 48,677 |

### 4.7 Ranking

| Rank | Vector | Victim | Victim's cost | Attacker's cost | Exists today |
| --- | --- | --- | --- | --- | --- |
| 1 | V1 under N: four withheld sub-cap payments destroyed, plus the close | host | 417,985 ($418) | 0 sat | only under N |
| 2 | V9+V1: stall timed into a spike, four payments | host | 319,300 ($319) | 0 sat (free seat) | yes |
| 3 | V12a: cover drain, one covered payment burned (F + 330) and three withheld | host | 302,430 ($302) | 0 sat (free seat) | only under #369's cover |
| 4 | V1: stall, one withheld payment | host | 194,800 ($195) | 0 sat (free seat) | yes |
| 5 | V2: silent seat, no renewal (only if the wind-down's whole slack sits in a spike; 5,565 at 5) | host | 153,300 ($153) | 0 sat (free seat) | yes |
| 6 | V7: host chooses the moment; a released payment's claim burns up to p - 330 (L2: p at most channel_sat; needs about 656 sat/vB) | member | 99,670 ($99.67) | its own close in that stretch (more than 153,300) | yes (CLAIM-SAFETY 0 item 5) |
| 7 | V7: host freezes or censors; the member waits for E | member | time: to E (up to the life + wind-down); leaving alone costs min(b, its fees) | the member's custom; its room at E | yes |

The member-side burn is capped by L2 at `channel_sat` less the balance, less 330 (99,670); it needs about 656 sat/vB, where the host's own close costs more than its 153,300 at f = 100. The silent seat's 153,300 applies only if the wind-down's whole slack sits in a spike.

### 4.8 Under #369's capped cover

| f | I-2 stall (4) | Cover drain alone (one covered payment burned) | Cover drain and three withheld | Worst per seat | 16 seats, one per factory |
| --- | --- | --- | --- | --- | --- |
| 1 | 4,497 | 23,081 | 24,455 | 24,455 | 391,280 ($391) |
| 5 | 13,865 | 26,110 | 32,335 | 32,335 | 517,360 ($517) |
| 20 | 63,860 | 51,850 | 76,750 | 76,750 | 1,228,000 ($1,228) |
| 100 | 319,300 | 177,930 | 302,430 | 319,300 | 5,108,800 ($5,109) |

### 4.9 M12 with the seat's other pending payments

| f (stall and factory) | R | Others settle or fail off chain, then the close at f = 1 (round 4) | The seat withholds the other payment too: forced at its deadline, at f (round 4) | Round 3's freeze, an honest member: the other payment stranded, forced at f | Today, no M12: forced at once, at f |
| --- | --- | --- | --- | --- | --- |
| 1 | 2 | 4,884 | 5,342 | 5,342 | 5,342 |
| 5 | 5 | 7,236 | 9,859 | 9,859 | 9,859 |
| 20 | 5 | 7,236 | 38,960 | 38,960 | 38,960 |
| 100 | 5 | 7,236 | 194,800 | 194,800 | 194,800 |

One trimmed payment of 2,219 written off and one other payment pending (an untrimmed incoming one of a seasoned seat, or an outgoing one the host has paid downstream). Round 4 keeps settling the other payment off chain, so an honest member's case is the first column. A seat that withholds the other payment forces the host at that payment's deadline, at the market then: the same close as today without M12. Round 3's freeze stranded the other payment, so an honest member's case cost what an attacker's does.

---

## 5. Gaps

| Gap | Vectors | What is missing |
|---|---|---|
| G1 | V1, V2, V5, V6, V11b, V12a | Seats cost nothing before they can force a close; the joining fee is collected only from a settled payment |
| G2 | V1, V9 | The attacker chooses the moment of a stall; the host has 15 blocks and no cheap way to wait a spike out; four slots multiply it |
| G3 | V3, V4, V11j | No per-seat slot and amount budget on the host's public channels; members and outsiders share them; LN-1 not planned |
| G4 | V6 | No bound on how many seats a host must force in one window (HO-16 untested) |
| G5 | V8a, V8c | No rate on failed updates a seat itself causes (as payer, or by failing its own invoices); `payment_min_sat` optional; a budget counted per payee would let payers fail the payee's payments |
| G6 | V2, V11g | Forced exits are unpriced: a member gains by straggling instead of leaving alone |
| G7 | V1 | PM-13 forces the payee's channel for a withheld **trimmed** payment (below `htlc_min`), where forcing recovers nothing; writing it off while the channel goes on is a theft loop |
| G8 | V1, V3, V11c | A stall keeps up to 4 upstream slots and p per seat locked through window D; stalls can be cycled (HO-15) with no binding cap |
| G9 | V12a | Only under #369's cover: any seat burns F + 330 at no cost |
| G10 | V8b | The free public tower's whole budget can be filled by free failed payments, for every member at once |
| G11 | V9 | A fee-level trigger read at the higher of the counted servers would let one server gate payments |
| G12 | V1, V12a | A fix that freezes a seat, spends a budget others can fill, or returns a payment adds a stranding, an outsiders' lever or a refusal (rev370a RM1 to RM3); every mitigation below is checked for the three |

---

## 6. Mitigations: options, costs, and what fits 1.0

| # | Option | Gaps | Cost to an honest member, and to the host | Fits 1.0? |
|---|---|---|---|---|
| M1 | **Invitation-only design-2 lobbies** until a seat price exists (term 38, valid from Slice 2) | G1 | No charge; public discovery waits; compatible with recommendation 7 | **Yes**: already the threat model's ask (HO-5) |
| M2 | **A seat price**: the four forms of D-grief-17 (non-refundable joining fee paid upfront; deposit kept or burned on abuse; deposit as the first settled payment's fee; refundable minimum deposit) | G1, G9 | Per form, section 9 D-grief-17: X once per seat for the upfront fee; capital only for a refundable deposit | The upfront fee, as a **reversal of recommendation 7** for the owner (D-grief-1) |
| M3 | **One pending incoming payment per unseasoned seat, as a wait**: until a seat has settled N payments (or one renewal), the host offers it at most one pending incoming payment (trimmed or not) and **holds** the next upstream, offering it when the first settles; only if the first is still unsettled after `hold_max_s` is the next failed upstream for capacity, as the fifth payment under C2 (D-norefuse-20). At every fee level; **no fee input**. **The queue is served fairly per source** (each paying member, and the seat's own invoices), and a payer's failing payments count against that payer under M10, so another member's flood of failing payments cannot keep the one slot busy and push an honest payment past `hold_max_s` (round 4, the RM2 shape); a stall outstanding (M13) is the seat's own doing | G2, G1, G7, G11 | Honest bursts wait seconds (C2 settles four in about 5.6 s); only a stalling seat's payers are failed (class C, as the fifth payment). The four-payment stall falls from 319,300 to 194,800 and the upstream hold from 4 slots to 1 | **Yes** as host policy, disclosed; **the owner must weigh it against the no-refusals ruling** (D-grief-3 [CRITICAL]) |
| M4 | **Write-off of an untrimmed p below a threshold**: the host may fail upstream and stay off chain for p below min(table 4.4, a per-seat budget B per factory) | G2 | Gives the member p each time: theft for a self-routing Sybil, bounded by B per seat | Only as a host policy, **off by default**; not a spec rule (D-grief-2) |
| M5 | **A larger I-2 patience** (D-claim2-7's options: up to 30 blocks at D = 144) or a PM-13 grace | G2 | Each block adds one to every payer's lock and to `c` | Owner's choice already open (D-claim2-7); does not remove the timing choice |
| M6 | **Per-seat buckets on the host's public channels**: members' outgoing payments limited to s slots and v sats per seat across all public channels, with a member share apart from outsiders | G3 | Host-node configuration; a busy member may hit it | **Yes** as host-node guidance (`host-node.md`), no protocol change |
| M7 | **Reputation / HTLC endorsement and upfront fees** if Lightning adopts them (bLIP 4 is experimental; bolts #1071 is a closed draft; unconditional fees are research) | G3 | Not standard; upfront fees cost honest failures | Later: follow the implementations |
| M8 | **Pricing forced exits**: a move fee or monthly fee covering the expected cost [S 1143/1:404; 1242/2:92-93]; #367 D-hostecon-13 warns a large move fee makes stragglers | G6, G1 | Members pay for others' exits | **Yes** (terms exist: joining fee; move fee in LADDERING-DESIGN 9) |
| M9 | **An exit fee inside the host's commitment**: the host's commitment pays the host min(b, X) from the member's side when published unilaterally, X at most the host's prepaid loss so a host never profits by forcing; the designer's sample terms charge a client's forced close to its account [S 1242/2:668-670] | G6 | A commitment format change; honest members forced by a host outage also pay | No: post-1.0, SAFE |
| M10 | **A per-seat budget on failures the seat itself causes** (round 4, D-grief-18): its own sends that fail at the payee, its fail-backs of payments to its own invoices, and its withheld fulfils; over budget, only **that seat's own new sends and invoice requests wait**. A payer's failed payment is never counted against the payee, and no incoming payment is delayed or failed by it. Round 3's form (a budget per payee, over which its incoming payments waited, then failed) is withdrawn: any member with a balance could spend another member's budget for no fee (V8c). And a default `payment_min_sat` (adds capital, not cost) | G5, G10 | A member whose own sends fail in bulk sends later; nothing for a payee | **Yes**: host policy; no refusal of an incoming payment |
| M11 | **Forcing schedule**: force silent seats early in the window, on calm nights (D-feetime-3); keep the float sized for a spike month | G4 | Capital | Yes; HO-16 test owed |
| M12 | **A trimmed stall ends the seat without a spike close** (round 3, narrowed in round 4): PM-13's outgoing rule applies only to a payment with an output. For a withheld trimmed payment the host fails upstream at its date and (a) **credits no late fulfil** of it: it never signs a commitment that includes one; a fulfil of it is answered by an `error` and a disconnect, and the unsigned update is dropped at `channel_reestablish`; (b) offers the seat **no new payment**, and fails upstream any payment held for it and not yet offered, as for a leaving channel (class S); (c) **keeps signing the updates that settle or fail the seat's other pending payments**, incoming and outgoing; (d) once those are resolved, forces the seat with slack on a calm night (D-feetime-3), or closes cooperatively if the member asks, with the written-off payments counted as failed. A seat that withholds another payment is forced at that payment's deadline, as today (table 4.9). **One strike per seat**: the written-off total per seat is at most its pending trimmed payments, k × 2,219 (2,219 under M3 for an unseasoned seat; up to 4 × 2,219 for a seasoned one) | G7, G12 | The host: at most 4 × 2,219 + a calm close, 11,541 at R = 2 and 13,893 at R = 5 (4,884 and 7,236 with one), against 153,300 forcing four in a spike; once per seat; with another payment withheld, today's close (table 4.9). An honest member that was offline past the date loses p (≤ 2,219, as today's forced close) and its seat, closed on a calm night instead of at once; its other payments complete; its balance waits for that close | A SAFE spec change to PM-13 (small); fits 1.0 |
| M13 | **Count stalling seats' upstream slots** in M6's per-seat bucket, and offline holds per upstream source, never per payee (V11j); offer no new incoming payment to a seat with **a stall outstanding**: a payment to it past the host's PM-13 date unresolved, or written off under M12. Only the seat causes a stall, and its channel is then ending (forced at the date, or scheduled under M12), so the failure is NO-REFUSALS' class S ("the channel ends"), as for a leaving channel (PM-10 step 3) (rev370a RL2) | G8, G3 | None for honest seats | Yes: host policy |
| M14 | **The public tower's budget** (V8b): M10 at the hosts, which bounds the fill rate at payer seats × the budget a day (the operator sizes its budget and reserve against it; it does not close the fill, rev370a RL3); a second built-in free tower; the operator's budget and reserve sized against M10's rate, and the tower's per-prefix session caps; a paid tier later (`watchtower.md` 14) | G10 | Operator cost; members add a tower on `quota_full` | Yes: M10 plus a second default tower |
| M15 | **Fee-level triggers**: the higher reading of the counted servers drives alerts and banners only; any gating of payments needs the host node's own estimate and two counted servers to agree | G11 | None | Yes (D-grief-16) |

### 6.1 The ranked fixes for 1.0

Each is checked for the three failure shapes of round 4 (G12): it strands no other payment, no outsider can spend a member's budget, and it adds no refusal beyond NO-REFUSALS' classes S and C.

1. **Price the seat before it can hold a pending incoming payment** (G1). Invitation-only design-2 lobbies now (M1, no charge). For public lobbies, an upfront non-refundable joining fee, the designer's deducted initial fee, as the owner's reversal of recommendation 7 (D-grief-1, D-grief-17). Removes "attacker pays 0" from V1, V2, V5, V11b and V12a. No payment is refused: a coinless newcomer joins by invitation.
2. **One pending incoming payment per unseasoned seat, as a wait, plus M13** (M3, M13; G2, G8). No fee input; the queue is fair per paying source, and payers' failures count against the payer (M10), so no outsider can keep the slot busy. The four-payment spike stall falls from 319,300 to 194,800 per seat, and a seat's hold on upstream slots from 4 to 1. The wait's rare failure is class C, as the fifth payment; M13's is class S (a stall outstanding: past the PM-13 date or written off). Needs the owner's reading of the no-refusals ruling (D-grief-3, Q2).
3. **M12, narrowed** (SAFE PM-13 change; G7): a withheld trimmed payment is written off once and ends the seat, with no credit for a late fulfil; the freeze covers that payment and new payments only, and the seat's other pending payments still settle or fail off chain before a calm close. A trimmed stall in a spike costs the host at most 11,541 (R = 2) or 13,893 (R = 5) per seat for four, 4,884 or 7,236 for one, instead of 153,300 at 100 sat/vB; a seat that withholds another payment forces no more than today (table 4.9); no loop.
4. **A per-seat budget on failures the seat itself causes, and a second default tower** (M10 narrowed, M14; G5, G10): never counted against a payee, never delays an incoming payment. It bounds the public tower's fill rate (about 4,868 payer seats with a balance to fill 100 GB in a day [A]); the operator sizes its budget against it.
5. **Per-seat slot buckets on the host's public channels** (M6; G3): the member's own outgoing slots; holds counted per upstream source, never per payee.
6. **If #369's cover is adopted, price its drain without a refusal** (D-grief-14, Q5): the seat price at F + 330 or above; otherwise accept per #369, or cover after N_s = 1 settled payment with the first payment still accepted uncovered.
7. **M11 and M8**: the forcing schedule and pricing forced exits; M9 after 1.0.

### 6.2 The owner's questions

| # | Question | Options | Recommendation |
|---|---|---|---|
| Q1 | Reverse recommendation 7 ("seats stay free in 1.0") for public design-2 lobbies? (D-grief-1) | (a) keep free, invitation-only design-2 lobbies only (M1); (b) upfront non-refundable joining fee X, about the calm forced-exit cost (3,123 to 7,640 at 16 members; above T1's 2,000 maximum, so a terms change); (c) a deposit kept or burned on abuse; (d) a refundable minimum deposit (capital only) | (a) now; (b) before public design-2 lobbies, with invitation as the free path |
| Q2 | Is a **wait** on a second pending payment to an unseasoned seat, failed only after `hold_max_s` if the first is still unsettled, compatible with "I don't want refusals of payments"? And is M13's failure of new payments to a seat with a stall outstanding (past its PM-13 date, or written off) class S, as for a leaving channel? (D-grief-3, D-grief-13) | (i) yes to both: the wait's failure is class C (the fifth payment), M13's class S (the channel ends); the queue fair per paying source so no outsider holds the slot; (ii) no cap (the four-slot multiplier: 319,300 against 194,800); (iii) a refusal at once (rejected) | (i) |
| Q3 | M12: a withheld trimmed payment ends the seat, no credit for a late fulfil, calm close (D-grief-12) | (a) keep PM-13 (a close at the market of the stall); (b) M12 narrowed: freeze the written-off payment and new payments only, keep settling the seat's other pending payments, then the calm close (table 4.9); (c) round 3's freeze of every update (rejected: strands the other payments, so an honest member's case costs the host what an attack does); (d) write off and keep the channel (rejected: the loop) | (b) |
| Q4 | Fee-level gating of payments (D-grief-16) | none; the host's own estimate and two servers agreeing; the higher reading (rejected: one server gates) | None in 1.0 (M3 is flat); the higher reading for alerts only |
| Q5 | Under #369's capped cover, the drain of F + 330 per free seat, with no new refusal (D-grief-14) | (a) accept, N_s = 0, priced as #369; (b) the seat price at F + 330 or above (Q1 (b)); (c) cover after N_s = 1 settled payment, the first payment **accepted uncovered** under Smart and Always (only Never returns it, as the member chose): a change to Smart's wording, prices the drain only at the joining fee; (d) N_s = 1 with Smart as written (rejected: returns a coinless newcomer's first payment, class F, against D-norefuse-0) | (b) with Q1 (b); while seats are free, (a), with (c) if the owner accepts the change to Smart's wording |
| Q6 | The free public tower's budget, and update spam (D-grief-15, D-grief-18) | (a) M10 narrowed: a budget of failures each seat itself causes, over which only its own sends and invoice requests wait; (b) round 3's per-payee budget (rejected: any member with a balance fails another's payments for no fee); (c) batching several adds into one update (fewer blobs, no bound); (d) a second default tower; (e) a paid tier | (a) and (d); (c) later if measured rates need it |

---

## 7. Hostile test cases (HH)

Existing cases that already cover a vector: HH-14a (withheld fulfil, V1, owed), HH-8 (free seats, V2, V11b, owed), HH-5, HH-6, HH-7, HH-12 (V7), HH-15 (V8 griefing towers), HH-16 (external timing), HH-4 (pinning), `test_review_b` (transport act-one flood, V10), `messages.md` test 25 (`hello` flood). The manifest (`tests/hostile/ctest-manifest.json`) registers 12 ctests today; none covers V3, V4, V6, V9's timing, V8's update spam, V11a at renewal, V12 or the write-off.

**Proposed cases** (to be added to THREAT-MODEL-2 5.2 and registered as expected-red when their features are built; D-grief-9):

- **HH-G1, a stall timed into a spike** (V1, V9; extends HH-14a). The fee-market driver holds 72 blocks at 100 sat/vB; a hostile member takes incoming payments and withholds all. Assert: the host forces within its PM-13 date; its net on each payment is exactly −(330 + the HTLC-timeout's child) and the second-stage sweep; its on-chain outlay is recorded and at most table 4.2's I-2 stall for the payments held plus the measured size difference; with M3 on, an unseasoned seat never holds a second pending payment (the second payer waits and is failed for capacity after `hold_max_s`). Defence off: four payments, the four-payment figure.
- **HH-G1t, a trimmed stall** (V1, M12). Four payments of 1 sat are withheld. Assert: with M12 the host does not force at the date, fails upstream, offers the seat no new payment, keeps settling its other pending payments and forces it with slack; its write-off is at most 4 sat; without M12, a close plus 4 sat.
- **HH-G1t-loop, the late fulfil** (V1, V5, M12). A self-routing seat withholds trimmed payments to the host's date, the host fails upstream (the sender is refunded), then the seat sends `update_fulfill_htlc`. Assert: the host credits nothing (no commitment with the fulfil is signed; it answers with an `error`, and after `channel_reestablish` the fulfil is gone), the seat gets no new payment and its close is scheduled; a second round of payments to that seat is never offered; the host's loss after the late fulfil is at most the written-off p. **With other payments pending** (rev370a RM1): the seat also has an outgoing payment the host has paid downstream, and (for a seasoned seat) an untrimmed incoming one. Assert: when the member answers, both settle off chain after the write-off and the close is on a calm night (table 4.9's first column); when the member withholds one, the host is forced at that payment's deadline and its outlay is at most today's close for the same payments; payments held for the seat and not yet offered fail upstream as for a leaving channel.
- **HH-G2, outgoing holds** (V3). A member sends 4 payments to a colluding node that holds each until 1 block before its expiry; a fifth is attempted. Assert: the fifth is refused `too_many_pending` before anything is signed; nothing goes on chain on the member's channel; the host fails each back after the downstream fails; with M6 on, the member's fifth slot on the host's public channels is refused across its seats; other members' payments succeed.
- **HH-G3, outsider slot jam** (V4, LN-1). Regtest Lightning nodes route held payments through the host's public channel until its slots are full. Assert: members' payments via another channel succeed; the host reports the jam; no member channel moves on chain. Reported, not a pass condition, until M6 or M7 exists.
- **HH-G4, mass straggling at a stretch** (V6, HO-16). k of n members silent at renewal while the driver holds 20 sat/vB. Assert: every silent member is forced before `host_force_by`, each paid its exact balance; the host's total outlay at most table 4.2's "all silent" row times k / n plus the measured difference; no seat is left to E unless the host chose it and its loss is recorded.
- **HH-G5, the write-off guard** (V1, V5). A mutant host fails an untrimmed payment upstream before the outgoing payment to the member is resolved. Assert: with M4 off (default) no such failure happens; with the mutant, the member's claim (on chain or by a late fulfil) takes p and the oracle records the host's loss of p exactly.
- **HH-G6, update spam** (V8a, V8c). Another member with a balance sends 10,000 payments of 1 sat for unknown hashes to one member, while honest payers pay that member's invoices. Assert: **no honest payment to the victim waits or fails because of the spam** (M10 never counts a payer's failures against the payee); with M10 on, the spamming payer's own further sends wait past its budget; a public payer cannot get an unknown hash committed to the victim (PW-14); the victim opens a new tower session before 20,000 blobs; no release proceeds without a counting acknowledgement (L9); no balance is lost.
- **HH-G7, a renewal spoiler** (V11a, T-7). One seat checks in for every rotation attempt and never signs. Assert: the others are carried on the next attempt or day with exact balances; the spoiler is removed from the rung after one failed attempt.
- **HH-G8, the frozen host** (V7, Z-5). The host stops answering after a member's balance is non-zero. Assert: either the host forces before E (the member gets its balance) or at E the payout pays the member at least its capacity; the member's own exit is offered with its fee shown, and the wallet does not leave alone when its fees exceed its balance.
- **HH-G9, a cycled stall** (V11c, HO-15). The payee and a colluding upstream payer cycle the host's forced path and HTLC-timeout until the upstream expiry. Assert: the host's dated path gets the payment output confirmed before its upstream expiry, or the host's loss is recorded exactly; the upstream slot is held at most c_ext.
- **HH-G10, the cover drain** (V12a; only if #369's cover is adopted). A seat takes a covered payment, burns its F through the highest free rung, and withholds three more. Assert: the host's loss is at most F + 330 plus the stall of table 4.8; with N_s = 1 no rung is signed before the seat's first settled payment, and a coinless newcomer's first untrimmed payment is **released** uncovered under Smart and Always (returned only under Never): no new return.
- **HH-G11, a lying fee server** (V9). One counted server reports 500 sat/vB while the others and the host's node report 2. Assert: banners and alerts rise; no incoming payment is held or failed because of it; with any fee-level gating on, gating needs the host's own estimate and two servers to agree.
- **HH-G12, the public tower's budget** (V8b). Many channels receive committed-then-failed payments until the test tower's budget nears its reserve. Assert: the tower refuses new sessions `quota_full` and keeps existing ones; members told so add another tower; with M10 on at the host, the fill rate per seat stays within the budget; no accepted blob is lost.
- **HH-G13, holds for an offline member** (V11j). An outsider pays an offline member repeatedly. Assert: the host holds each at most `hold_max_s`; each invoice is accepted once; holds are counted per upstream source, so a payment to another of the member's invoices from another source is never failed because of them; wake-ups to that member are rate-limited when specified.
- **HH-G14, siblings of a forced member** (V11h). One member of a shared node is forced. Assert: each sibling's balance is exact, its channel goes on, and its payout at E is unchanged.

---

## 8. Lightning comparison and literature

| Vector | In plain Lightning | Factory-specific part |
|---|---|---|
| V1 withheld payment | Yes: BOLT 2's timeout deadline makes the offering node fail the channel, so a payee or hop that withholds forces its peer's close; for dust HTLCs implementations do not go on chain (LND's channel arbitrator skips them) [P] | Free seat; the host pays a tree path; I-2 makes the patience short; PM-13 forces even for a trimmed payment (G7) |
| V2 silent | Yes, one commitment close | The path; the designer's rule that the LSP pays [S 1143/26:18] |
| V3, V4 jamming | Yes, unsolved: slot and liquidity locking [P: Mizrahi and Zohar, "Congestion Attacks in Payment Channel Networks", FC 2021, arXiv 2002.06564]; proposals: unconditional (upfront) fees and local reputation [P: Shikhelman and Tikhomirov, "Unjamming Lightning", Chaincode Labs, 2022], HTLC endorsement [P: bLIP 4, experimental; lightning/bolts #1071, a closed draft]; BOLT 2's dust exposure limit bounds the trimmed value per channel | The host knows every seat, so per-seat budgets are cheap; members cannot route around their host |
| V5 self-routing | Yes (circular payments) | Free seat |
| V6 mass exits | Yes: "forced expiration spam" [P: Poon and Dryja, The Bitcoin Lightning Network, 2016, 9.2] | The LSP pays; shared nodes; E concentrates forcing |
| V7 host griefing | Partly (a peer's close at a bad moment) | Coinless claims; the host picks the moment; the time trap to E |
| V8 towers | Yes (one blob per state; BOLT 13 draft); failing HTLCs are "fast jamming" there too | 4-slot fixed blobs and backup blobs; release waits on acknowledgements; one free public tower |
| V9 fee timing | Yes for any forced close | Attacker-chosen stall plus the path; a fee monitor must not gate payments on one server |
| V10 floods | BOLT 1 and 8: yes | The lobby and discovery |
| V11a round spoiling | No | n-party signing |
| V12 cover | No (no host-funded cover) | Only under #369 |

---

## 9. Decisions

Each line: [TAG] title — position — options — choice and reasoning — revisit.

- **D-grief-1 [CRITICAL] Free seats make the costliest member attacks free: a proposed reversal of the owner's free-seats decision** — the owner accepted recommendation 7 on 2026-12-03, "seats stay free in 1.0; hosts may later set a fee or minimum" (register row 7, ACCEPTED; owner decision 10 of 2026-11-12: free in 1.0.0, then proof of a coin or channel; register row 160 and THREAT-MODEL-2 HO-3 and HO-5 carry the conflict with the safety rule's deposit). The register's 2026-12-10 note reads "1.0" there as the first milestone (Q21), so whether the real 1.0 may charge is open; this row asks the owner. Seats free and the joining fee taken from the first payment received (term 64) mean V1, V2, V5 and V12a cost the attacker 0 and the host up to 194,800 per seat at 100 sat/vB (319,300 with four payments) — options: invitation-only design-2 lobbies (M1, no charge, compatible with recommendation 7); an upfront non-refundable joining fee, the designer's deducted initial fee (1242/2:504-506, 520-527), **reversing** recommendation 7 for public lobbies; a deposit kept or burned on abuse; a refundable deposit (capital only, prices nothing) — M1 now; the upfront fee before public design-2 lobbies, for the owner to decide; a calm-priced fee (3,123 to 7,640) does not cover a spike stall and needs M3; it is above T1's 2,000 maximum, so a terms change — revisit with the owner, HO-5 and Q1.
- **D-grief-2 [OPTIONS] The host's write-off of an untrimmed payment (fail upstream, stay off chain)** — not in the spec (PM-13: MUST go on chain); the payee keeps the preimage and can claim p later, on chain or by a late fulfil, so a write-off pays the attacker p — forbid; host policy below min(table 4.4, a per-seat budget); a spec rule — host policy only, off by default, never a member-facing promise, because it turns griefing into theft for a self-routing Sybil — revisit with HH-G5 and signet stall counts.
- **D-grief-3 [CRITICAL] One pending incoming payment per unseasoned seat, against the no-refusals ruling** — the owner ruled on 2026-12-21, "I don't want refusals of payments" (NO-REFUSALS, #359; D-norefuse-0); a cap on pending payments fails some payments to the coinless newcomer that ruling protects. Round 2's fee-level form also let one fee server trigger it (D-grief-16) — options: (i) a **wait, not a refusal**: the host holds the next payment upstream and offers it when the first settles; only if the first is still unsettled after `hold_max_s` is it failed for capacity, the same class as the fifth payment under C2 (D-norefuse-20); (ii) no cap (accept the four-slot multiplier: 319,300 against 194,800); (iii) a refusal at once (rejected) — (i), at every fee level, with no fee input, the queue fair per paying source and payers' failures counted against the payer (M10), so no outsider can keep the one slot busy: honest bursts wait seconds, and only a seat already stalling makes a payer fail — revisit with the owner (Q2) and HH-G1.
- **D-grief-4 [UNCLEAR] I-2's patience and griefing** — D-claim2-7's 15 blocks (153 before) shorten the stall but leave the host no room to wait a spike out; the upstream slots stay locked through D either way — R = A; up to 30 blocks; a PM-13 grace (D-claim2-7's options) — no choice here; D-grief-3 and M13 are the complements — revisit with D-claim2-7.
- **D-grief-5 [OPTIONS] Pricing forced exits** — the designer passes costs to clients ([S 1143/1:404]) and charges a client its own forced close (1242/2:668-670); a straggler gains a free exit (V11g) — a move or monthly fee (M8); an exit fee inside the host's commitment (M9) — M8 for 1.0, M9 post-1.0 because it changes the commitment format (SAFE) — revisit with #367 D-hostecon-13.
- **D-grief-6 [OPTIONS] Jamming of the host's public channels (LN-1)** — LN-1 is NOT PLANNED; members and outsiders share the host's slots, and stalls and offline holds hold its incoming slots — per-seat buckets counting stalls and holds (M6, M13); follow endorsement and upfront fees (M7: bLIP 4 is experimental, bolts #1071 a closed draft); nothing — M6 and M13 as host-node guidance for 1.0, M7 if the implementations ship it — revisit before mainnet.
- **D-grief-7 [UNCLEAR] Mass straggling in a spike (HO-16)** — cheaper per member together (shared nodes) but concentrated before `host_force_by` — a forcing schedule and float (M11); a cap on silent seats per window; accept — M11 and HH-G4, since a cap cannot stop members from going silent — revisit with signet straggler rates.
- **D-grief-8 [OPTIONS] Update spam against one member's towers** — failed payments for unknown hashes, sent by another member with a balance (public payers reach a member only through its own hold invoices, PW-14), add two revoked states (four blobs with backups) each at no fee, and 5,000 fill a session — M10 narrowed (D-grief-18); a default `payment_min_sat` (capital only, no cost); paid tower tiers — M10 narrowed for 1.0 — revisit with measured update rates.
- **D-grief-9 [DEVIATION] HH cases proposed here, not registered** — THREAT-MODEL-2 5.2's cases must each be a registered ctest checked by `hostile_cases_listed`, and this is a documents job — add them to 5.2 with red ctests now; list them here — listed here as HH-G1 to HH-G14 (with G1t and G1t-loop) for the coordinator to move into 5.2 with their features — revisit when the first feature lands.
- **D-grief-10 [UNCLEAR] rev369a's text is not filed in the repository or the review folder** — its H1, as reported, is that withheld sub-cap payments let a member make the host destroy up to the receiving room; this note derives that bound, min(4 × (cap − 1), room) per seat per factory — cite the review; derive independently — derived here (V1, table 4.3; 417,985 with the close at 100 sat/vB), so nothing rests on the unfiled text — revisit when the review is filed.
- **D-grief-11 [OPTIONS] The model's assumptions** — public-channel slots, cost of capital, hold length, storage price, spam size and rate, the public tower's budget and a calm night's rate are not measured — the values chosen (483 and 30 slots, 5% a year, 2,016 blocks, $0.02 per GB-month, 1-sat payments, one failed payment a second a channel, 100 and 1,000 GB, 1 sat/vB) or others in the named constants — none changes a conclusion's direction — revisit with measurements.
- **D-grief-12 [CRITICAL] A withheld trimmed payment: PM-13's spike close, or a write-off that ends the seat** — below `htlc_min` (2,220) a payment has no output, so the host's close recovers nothing; but writing it off while the channel goes on lets the seat fulfil late and be credited, a loop of 8,876 per seat per 15 blocks (85,210 a day) — keep PM-13 (a close at the market of the stall: up to 153,300); write off and keep the channel (rejected: the loop); round 3's M12: fail upstream at the date, credit no late fulfil, offer the seat nothing more, force it with slack on a calm night, one strike per seat; round 3's freeze of every update (rejected in round 4: it strands the seat's other pending payments, so the host is forced at their deadlines at a moment the attacker, or an honest member's absence, sets) — **M12 narrowed**, a small SAFE change to PM-13: the freeze covers the written-off payment and new payments only; the seat's other pending payments still settle or fail off chain; a late fulfil of the written-off one is answered by an `error`, never signed; then the calm close: at most k × 2,219 + a calm close per seat (11,541 for four at R = 2, 13,893 at R = 5; 4,884 and 7,236 for one), once; a seat that withholds another payment forces no more than today's close (table 4.9); an honest member late past the date loses p as today and its seat on a calm night, and its other payments complete — revisit at the SAFE pass of `payment.md` with HH-G1t-loop.
- **D-grief-13 [OPTIONS] A stall's upstream slots** — each withheld payment holds its upstream slot and p through window D, at most about 208 blocks for an external payment (at most c_ext = 228), so stalls also jam the host's incoming side — count them in the per-seat bucket and offer no new incoming payment to a seat with a stall outstanding (M13); accept — M13 as host policy, since the seat's channel is closing anyway; "a stall outstanding" is a payment to the seat past the host's PM-13 date unresolved, or written off under M12, both caused by the seat alone; the failure is class S (the channel ends), as for a leaving channel (PM-10 step 3); offline holds are counted per upstream source, never per payee — revisit with HH-G1, HH-G9 and Q2.
- **D-grief-14 [OPTIONS] #369's cover drain** (only if #369's capped cover is adopted) — any seat burns F + 330 = 20,330 per factory at no cost; with three payments withheld, 32,335 per seat at 5 sat/vB, the costliest calm-market vector per seat; no answer may add a refusal (D-norefuse-0), and a payment without cover follows the member's setting (D-chat-18: Smart, the default, returns it when no balance backs it, which under the zero-balance gate is always) — (a) accept, N_s = 0, priced per seat as #369 (up to 6.5% draining seats a seat-month); (b) a seat price at F + 330 or above (D-grief-1); (c) cover after N_s = 1 settled payment, the first payment accepted uncovered under Smart and Always (only Never returns it), which changes Smart's wording and prices the drain only at the joining fee unless that is raised to F + 330; (d) N_s = 1 with Smart as written (rejected: it returns a coinless newcomer's first untrimmed payment, class F, as COVER-1.0 itself says) — (b) with Q1 (b); while seats are free, (a), with (c) if the owner accepts Smart's change; round 3's recommendation (N_s = 1 as written) is withdrawn — revisit when #369 is decided, with Q1 and Q5.
- **D-grief-15 [OPTIONS] The free public tower's whole budget** — failed payments into many channels, from payer seats with a balance or members failing their own invoices, at no fee, fill it (100 GB in about 1.4 hours across 1,000 channels [A]), after which new members have no counting tower — M10 at the hosts; a second built-in free tower; a paid tier; accept — M10 narrowed (D-grief-18) and a second default tower for 1.0; M10 bounds the fill rate (about 4,868 payer seats with a balance to fill 100 GB in a day [A]) and the operator sizes its budget against it — revisit with the operator's budget and measured rates.
- **D-grief-16 [OPTIONS] Fee-level triggers must not let one server gate payments** — #368's monitor reads the higher of the counted servers (fail closed), which is safe only while a high reading moves optional work and banners — the higher reading for alerts only; gating needs the host's own estimate and two counted servers agreeing; no fee-level gating — no fee-level gating of payments in 1.0 (M3 is flat); the higher reading for alerts — revisit if a fee-level step is proposed.
- **D-grief-17 [OPTIONS] What form a seat price takes, and what each costs an honest member** — a refundable deposit prices nothing (on a forced close it is the member's balance, paid out at the host's expense) — (a) **a non-refundable joining fee paid upfront** by Lightning before signing (the designer's express open): X once per seat; X at the calm stall cost is 3,123 to 7,640 at 16 members (a terms change above T1's 2,000); a coinless newcomer needs another wallet or an invitation; (b) **a deposit kept or burned on abuse**: the honest member pays capital only (about 0.45% of X per 33-day life at 5% a year) but loses X if forced while offline; burned removes the host's motive to force honest members, kept compensates the host but gives that motive; in 1.0 the refund is a host promise the member cannot enforce, or needs M9's commitment change; (c) **the deposit as the first settled payment's fee** (today's term 64, raised): X from the first payment, nothing upfront, but a seat that never settles pays nothing, so it prices neither V1 nor V12a; (d) **a refundable minimum deposit** (the designer's first tool): capital only, a Sybil bar, no price — (a), for the owner with D-grief-1 — revisit with Q1.
- **D-grief-18 [OPTIONS] Whose budget a failed payment spends** (rev370a RM2) — round 3's M10 counted failed incoming updates per payee seat and, over budget, made its incoming payments wait and then fail; the failures are the payer's doing, so any member with a balance could fail another member's honest payments for no fee: a class F refusal the payee never caused — (a) count only failures the seat itself causes (its own sends that fail, fail-backs of its own invoices, withheld fulfils), over which only its own new sends and invoice requests wait; (b) per payee (rejected); (c) drop M10 and rely on towers' quotas and a second tower; (d) batch adds into one update (fewer blobs, no bound) — (a): it bounds spam per payer seat (each needs a balance, so term 64's joining fee was taken once) and never touches a payee's incoming payments; the public tower's fill rate is then payer seats × the budget — revisit with measured failure rates and HH-G6.

## 10. What this study did not check

- Real sizes of the I-2 stall's transactions on regtest (the model uses #367's vbytes).
- Host-node implementation limits on its public channels (`host-node.md`), and Phoenix-style LSP practice.
- Stage 2 (sales, timed states): new rounds and new spoilers (V11k only named).
- Discovery-level Sybil (fake listings) beyond the budgets cited.
- How often stalls and stragglers happen: unmeasured (#367 D-hostecon-3, -6).
- The public tower operator's actual budget and reserve (V8b uses 100 and 1,000 GB [A]).

## 11. Reproducing

```
python3 -I tools/grief/model.py            # every table above
python3 -I tools/grief/model.py --check    # #367 3.2 and 2.9 at 08e3a6b4 reproduced to the sat, and the property checks
python3 -I tests/tools/test_grief.py       # the CTest: the document's tables equal the model's
```

## 12. Changes, fix rounds 1 and 2 (independent review: NACK, 2 High, 6 Medium, 6 Low)

- H1, trimmed payments: priced (table 4.1, 4.4; round 2: p credited against the commitment's child bump), G7, M12, D-grief-12, HH-G1t.
- H2, upstream slots held through D (round 2: about 208 blocks, c_m + D + A, at most c_ext = 228, not Δ_ext): V1, V3, table 4.5, G8, M13, D-grief-13.
- M1, update spam is free with failed payments: V8, table 4.6, D-grief-8.
- M2, the burn capped, both sides at the same stretch: section 0, table 4.7.
- M3, N per seat derived (four slots, at most the room: 98,685), consistent with rev369a H1: section 0, V1, tables 4.3 and 4.7, D-grief-10.
- M4, Sybil table labelled an upper bound, with a whole-factory row: table 4.3.
- M5, new vectors V11c (cycled stall), V11h (siblings), V11i (left out of renewal); HH-G9.
- M6, the write-off's later close carries the payment output, at the factory's own R: table 4.4.
- Round 2 Lows: internal references dropped (line 3, D-grief-10); `channel.md` 7.4 cited for "Fail back".
- Low: PM-13 forced before I-2 (L1); HO-10 NOT PLANNED (L2); an uncited quote dropped (L3); decision lines reformatted (L4); section references (L5); both sides lock in jamming (L6); nits in the model.

## 13. Changes, fix round 3 (two independent reviews of `02ff5616`: both NACK)

- **#367 re-pinned to `08e3a6b4`** (rev370a M1, rev370b H1): the HTLC-timeout's 330-sat anchor is host money and an own exit includes the host's sweep; `--check` asserts that commit's 3.2 and 2.9; every figure regenerated: one stall 3,123 / 7,640 / 38,960 / 194,800, four 4,497 / 13,865 / 63,860 / 319,300, each further 458 / 2,075 / 8,300 / 41,500, thresholds 372 / 2,408 / 33,728 / 189,568, under N 417,985; "net −(330 + child)" and the second-stage sweep (rev370a L3).
- **Bounds in the standard factory** (rev370b H2): the burn capped by L2 at `channel_sat` less the balance (99,670, about 656 sat/vB); the censored member's cost is time to E, not 148,330 (V6, V7, V11g); re-ranked (section 0, table 4.7).
- **M12 redesigned** (rev370a H1, rev370b M3): the late-fulfil loop priced (85,210 a seat a day; rev370a's "about 850,000" is ten times this); the write-off ends the seat, credits no late fulfil, one strike per seat, a calm close (table 4.4, D-grief-12, HH-G1t-loop).
- **The designer's DoS passage quoted in full** with the initial fee, the ban and the express open, and his sample terms on client-forced closes (rev370a M3, rev370b M1); the deposit recast: a refundable deposit prices nothing; the four forms with their honest cost (D-grief-17).
- **D-grief-1** cites the owner's recommendation 7 and decision 10 and is a proposed reversal for the owner (rev370b M2).
- **M3** flat, with no fee input, as a wait; **D-grief-3 [CRITICAL]** against the no-refusals ruling (rev370b M5); the lying fee server as a vector and D-grief-16 (rev370a M4).
- **New vectors**: V12 (#369's cover drain and its hold, at `acb03efc`; table 4.8), V8b (the public tower's whole budget), V11j (offline holds and wake-ups), V11k (sale neighbours), V11l (capital locked twice); backup blobs counted (4 blobs a payment, 5,000 payments a session).
- **Lows**: `UNPROTECTED_MAX` 1,000 in the standard factory (V11f 9,876); V3's joining fee; "never on chain" limited to the member's channel; the silent seat's spike figure labelled; 208 an upper bound; Lightning citations (Mizrahi and Zohar for slot locking; BOLT 2's deadline for the forced close; LND for dust; bLIP 4 experimental, bolts #1071 closed); HH-G10 to HH-G14, HH-G8 before HH-G9; the README's case range.
- **Sections 6.1 and 6.2**: the ranked fixes for 1.0 and the owner's questions.

## 14. Changes, fix round 4 (re-check of `d3363c15`: NACK, three Mediums in the proposed fixes and the owner's questions)

- **RM1, M12 stranded the seat's other pending payments**: the freeze now covers only the written-off payment and new payments; the host keeps settling or failing the seat's other payments off chain, answers a late fulfil of the written-off one with an `error` (never signed), fails held payments not yet offered as for a leaving channel (class S), then closes on a calm night. The orderings are priced in table 4.9: the honest case is the calm close (4,884 / 7,236); a seat that withholds another payment forces exactly today's close (5,342 / 9,859 / 38,960 / 194,800), so M12 adds nothing to what the seat could force. V1, M12, 6.1 (3), Q3, D-grief-12, HH-G1t-loop.
- **RM2, M10 let any member spend another member's budget**: M10 now counts only failures the seat itself causes (its own failed sends, fail-backs of its own invoices, withheld fulfils), and over budget delays only that seat's own sends and invoice requests; a payee is never slowed. V8c added, and V8a corrected: a public payer reaches a member only through its own hold invoices (PW-14), so unknown-hash spam comes from other members with a balance. Table 4.6 gives the payer seats needed to fill the public tower under M10 (4,868 for 100 GB in a day [A]). M10, M14 ("bounds the fill rate", RL3), 6.1 (4), Q6, D-grief-8, D-grief-15, new D-grief-18, HH-G6.
- **RM3, N_s = 1 returned a newcomer's first payment**: under the owner's setting (D-chat-18) Smart returns an uncovered payment no balance backs, a class F refusal (D-cover10-44) against D-norefuse-0. Q5 and D-grief-14 now offer only answers that add no refusal: accept (N_s = 0), the seat price at F + 330, or N_s = 1 with the first payment accepted uncovered under Smart and Always (a change to Smart's wording, for the owner); round 3's recommendation is withdrawn. V12a, 6.1 (6), HH-G10.
- **The other fixes, rechecked for the same three shapes** (G12): M3's single slot could be kept busy by another member's failing payments, so its queue is fair per paying source and payers' failures count against the payer; offline holds (V3, V11j, M13) are counted per upstream source, never per payee, and are bounded by the member's own invoices; M13's "stall outstanding" is defined (past the PM-13 date, or written off) and its failure classed S (RL2, Q2); M1, M2, M4 to M9, M11, M14 and M15 strand nothing, spend no member's budget and refuse no payment.
- **Lows and nit**: the calm close keeps the factory's R (11,541 at R = 2, 13,893 at R = 5; 7,236 with one payment; RL1, table 4.4); "2,219 under M3" applies to unseasoned seats; #369 pinned at its head `5953a9fa`.
