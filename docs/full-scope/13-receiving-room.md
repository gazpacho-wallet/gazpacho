# 13. Receiving room: every way to get more, compared

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Design proposal, draft 2, 2026-12-17 (job liqplan). Docs only; not in force. **SAFE lane** (it plans money-moving features and tags money choices, though it changes no spec rule). For review before any spec or code. It adds to `02-liquidity-sales.md`, `03-timed-levels.md`, `04-rotation-laddering.md`, `12-many-factories.md`, `docs/MULTI-FACTORY.md` and `docs/design-2026-12/SPARE-LIQUIDITY.md`. It replaces none of them. Where it differs from a specification, the specification wins.

**The owner (2026-12-17), in three parts:**
- **The request:** "get jit and all other liquidity management schemes on the roadmap or design docs for those distant steps after the solo leaf factories are done".
- **The order:** payments, safe exits, renewal, then shared leaves and liquidity sales. 1.0 is the whole of SuperScalar: "shared leaves with a real spare the host can sell from; solo leaves are the first stage of building it, not a separate mode".
- **JIT, after draft 1 of this file:** "build jit first but keep it a rare fallback, an option we all allow and are setup for and exhibit in the wallet but isn't necessarily the norm with shared leaf balances replacing it". The owner's reason: a JIT channel is an ordinary on-chain channel and shares nothing.

**So the order is decided:** after renewal comes one receiving-room phase, **JIT first, then shared leaves**. Every wallet and host supports JIT and the wallet shows it, but it stays a rare fallback; shared leaves are the normal way to add room. Money choices here are **tagged for the owner, not decided**.

**Changes in draft 2 (review rev296a, NACK, M1 to M5 and L1 to L7):**

| Finding | Change | Where |
|---|---|---|
| M1 | The break-even is shown as a range with its drivers (top-up size, price of capital, partner uptime, demand, how long JIT capital is held): about 0.05 to 93 sat/vB at the extremes. "Today's fees" removed: 0.1 sat/vB is signet policy, not a market observation | 5.3, plain-English page |
| M2 | Fee-spike exposure added, as the designer's own reason, counted for the shared stage | 5.4 |
| M3 | Solo is the first stage, not a rival; section 5 is now "how urgent is the shared stage, and what covers the gap until it lands" | 5, plain-English page |
| M4 | The order is the owner's decision of 2026-12-17; the delay JIT causes to shared leaves is stated | 7, D-liqplan-1 |
| M5 | A JIT channel is **never folded into a shared transaction**: drained over Lightning, then closed alone (265 vB per use, not 212) | 3.4, D-liqplan-12 |
| Owner | New: chain space per member at 0 to 100% JIT use against shared leaves and plain channels; block share for a million users; a proposed JIT ceiling; when the wallet offers each way | 4, 6 |
| L1 to L7 | Citations corrected against the per-post raw text; rounding; the sale-price comparison; the wake odds; a coinless member's JIT exit as an open point; money choices tagged; "none extra" | throughout |

**Marks.** **[S]** the designer's own words, cited as topic/post:line of the per-post raw text (`https://delvingbitcoin.org/raw/<topic>/<post>`, fetched 2026-12-17), or as the Optech podcast of 2024-10-31 by its transcript heading. **[V]** checked against our own documents. **[C]** computed by `docs/full-scope/receiving_room_calc.py` (standard library only; run it to check every figure). **[I]** our inference or an assumption. **[P]** a proposal. Decisions use the project's form with IDs `D-liqplan-<n>`.

---

## In plain English (one page)

A member's **receiving room** is how much more it can be paid before its channel is full. The designer calls it the **account limit**: "how much you can ***receive*** until you have to spend it (or increase your account limit)" [S 1242/2:134-137]. When room runs out, a payment to the member fails. There are seven ways to get more:

1. **A bigger channel from the start.** Simple and safe. The host locks the extra money for the whole month whether it is used or not, about twice the capital per member.
2. **Spend, or swap out.** Every satoshi paid away frees a satoshi of room. A swap to an on-chain coin costs a swap fee and an on-chain fee.
3. **A bigger channel at renewal, or a second factory.** No extra on-chain cost; the catch is waiting until the renewal day.
4. **An on-chain channel from the host, opened when needed (a "JIT" channel).** An ordinary channel from the host's own coins. Room arrives once the opening is confirmed, about half an hour. It costs one transaction to open and one to close: about 27 sat at 0.1 sat/vB, 2,650 at 10, 13,250 at 50, and 53,000 in a 200 sat/vB spike. **Built first in the receiving-room phase, kept rare.**
5. **Buy from a shared leaf's stock.** Members share a leaf and a pot of the host's money. Buying from the pot takes seconds with no transaction, if the leaf partner's wallet is online to co-sign. **The normal way, once built.**
6. **Go up a level.** Take stock from a neighbouring leaf by waking more members. Needs a replaceable ("timed") tree level, which makes every exit up to about 3 days longer. At most one such level, and only if needed.
7. **Splice.** Add money into an existing channel. Inside a factory the designer calls it unsafe: a host posing as another member can undo it. On a confirmed on-chain channel it is safe but complex: after 1.0.

**How solo and shared fit.** Solo leaves (one member per leaf) are the first stage. Until shared leaves land, a member who runs short has three ways: wait for renewal (free), swap or spend, or a JIT channel. Shared leaves then take over as the normal way, and JIT stays the fallback when a partner is asleep.

**How urgent shared leaves are depends on five things, not on the member count:**
- how big top-ups are;
- what the host's capital costs;
- how often partners are online together;
- how many members run short between renewals;
- fees, especially fee spikes.

In our central case (top-ups of 100,000 sat, capital at 5% a year, a quarter of members short, partners online 80% of the time), shared leaves cost less than the solo stage with JIT above **2.8 sat/vB**. Across plausible inputs that point moves from about **0.05 to 93 sat/vB**. Fee spikes favour shared leaves in every case, because they keep most top-ups off the chain. Shared leaves always lock more host capital than JIT at 100,000-sat top-ups (158,095 against 126,776 sat per member); with smaller top-ups they can lock less.

**Chain space.** A factory member uses about 12 vB of chain a month at 64 members with few forced exits, against about 27 for a plain Lightning channel. If every member used a JIT channel every month it would be about 277 vB, worse than plain channels. **Proposed ceiling:** JIT for at most 5% of a host's members in any 30 days, watched by the host and the owner. That is where a 64-member factory member stops using less chain space than a plain channel user (section 4).

**Order.** Payments → safe exits → renewal → **JIT, then shared leaves** (decided) → one timed level only if needed → splicing on-chain channels after 1.0. JIT first delays shared leaves by about 30 to 45 builder-days [I].

---

## 1. The seven ways in one table

Amounts: `channel_sat` 100,000, extra room X = 100,000 [I], R = 0.1 sat/vB pre-signed, the market rate r at 0.1 / 1 / 10 / 50 sat/vB [C]. "Capital" is what the host locks in addition to a solo factory's 101,776 sat per member (64 members; 101,724 at 8, 101,786 at 23 [C]).

| Way | Room arrives | On chain, when | Chain fee at 0.1 / 1 / 10 / 50 sat/vB | Host capital extra | Who must be awake | If they are not | Safety risk | Needs first | Order |
|---|---|---|---|---|---|---|---|---|---|
| **1. Bigger at join** | At join | Nothing extra (a larger output in the same funding) | 0 / 0 / 0 / 0 | **+X per member, for the whole life**, used or not (201,776 per member at 64) | Member at join (as today) | — | None new; the host's stake at E grows with the capacity (design 2 pays it) | Per-member capacities (`spec/terms.md` open point 6), or one lobby per size | Now per lobby; per member with 6a's spec |
| **2. Spend or swap out** | When the payment settles | Spend: nothing. Swap-out: the provider's lock-up and the member's claim, about 265 vB [I] | Spend 0. Swap 27 / 265 / 2,650 / 13,250, plus the provider's fee, paid by the member | 0 | Member and host (and the swap service) | No payment; room unchanged; nothing lost | Swap: the standard HTLC swap's timeouts, on the member | Payments (Slice 2), the wider network (06, Slice 5), an outside swap (OD-11) | With payments |
| **3a. Bigger at renewal** | On the next renewal day | Nothing extra (a larger output in the rotation transaction) | 0 / 0 / 0 / 0 | +extra, only for those who asked, from the next rung | Member in one renewal window; host | Left behind: paid at E (design 2); room not raised | As rotation (04) | Renewal (4a, 4b); per-member capacities | With renewal |
| **3b. A second factory** | At that factory's start | Its share of a funding transaction, about 210/n vB | about 0.4 / 3 / 33 / 164 at 64 members [C] | One more channel's capacity | Member at the other lobby | No second channel | Two end dates to watch; payments above one channel's room need multipath | 9a, 9b (`12-many-factories.md`); payer-side or local multipath | With renewal (9b) |
| **4. JIT channel** | When the opening is buried (3 blocks, about 30 min) [P] | Open 154 vB now; drained and closed alone at the next renewal, 111 vB (265 vB) | **27 / 265 / 2,650 / 13,250** | +X for the buyer only, from the open to the close | Host and buyer at the open; buyer at renewal (to drain) | No JIT, the request waits; not drained: the JIT channel runs to its end date, then its payout | Zero-conf double-spend if credited early (so: no credit before burial); a new channel kind to back up and watch; a coinless member's lone close (open point) | Payments and exits for a stand-alone channel; renewal; local multipath | **First in the receiving-room phase, after renewal (decided)** |
| **5. Shared leaf stock** | Seconds | Nothing now. +167 vB on the buyer's own exit path per sale | Now 0. Only if the buyer exits alone: 0 / 0 / 2,763 / 13,883 per sale step [C] | The stock: X/K per member for the whole life (+50,000 at K = 2), sold or not | Buyer, **every other leaf member**, host | A JIT channel | Coverage (gate (c)), longer exits per sale, a host sockpuppet as partner can refuse (not steal) | 6a, 6b, gate (c), OD-40; waking (08) for phones | **After JIT (decided); the normal way** |
| **6. Up a level** | Seconds to minutes | Nothing now. One more state transaction on every exit path below | Now 0. Up to 432 more blocks on every exit and every incoming timelock | Moves existing stock; none new | Every member under the timed level (the other 3 of the designer's 2-by-2 wide leaf) | JIT fallback | Old states needing a poison; gate (b) | `03-timed-levels.md` (one timed layer), after 6b | Conditional, after sales |
| **7. Splice** | Inside a factory: never. On-chain channel: when the splice is buried | On-chain channel: about 212 vB | 22 / 212 / 2,115 / 10,575 | +X for the buyer | Host and member | No splice | **Inside a factory: unsafe** (the designer); on chain: safe once confirmed | A splice protocol; JIT channels | Inside: out of 1.0 (D-roadmap-6). On-chain: after 1.0 |

---

## 2. What the designer says, and what he does not

### 2.1 His words [S]

| Topic | Quote | Where |
|---|---|---|
| The account limit | "the account limit is really just the total channel capacity of all channels between LSP and client, minus the channel reserve requirement imposed by the client on the LSP" | 1242/2:138-142 |
| Room is capital | "the LSP needs to provide, upfront, some funds of its own, before it can cater to the needs of large users" | 1242/2:176-177 |
| It must be shown | "it is infeasible to ***not*** expose the account limit concept to end-users; a higher account balance is a larger risk on the LSP and must be paid for" | 1242/2:207-211 |
| No fractional reserve | "the LSP cannot have "fractional reserve" of the account limit" | 1242/2:226-228 |
| Leaf first | "The LSP can wake up `B` --- and only `B` ... in order to update the leaf node" | 1143/1:261 |
| Partner offline | "if `B` cannot come online, the LSP does have to fall back to alternate methods, such as onchain. This can lead to onchain fees needing to be paid, which the LSP would pass on to `A`." | 1143/1:263 |
| Going up | "the LSP can move up the tree to the next higher state transaction, waking up more clients ... but does not necessarily require that *all* clients are online" | 1143/1:267 |
| JIT, what it is | "the LSP takes *other* LSP-single-sig funds outside of the mechanism and then adds a JIT channel to the client" | 1143/7:3 |
| JIT, the rule | "if the client leaf partner is offline, the LSP just falls back to opening an onchain JIT channel"; also when `C` or `D` are offline after going up | 1143/7:16 |
| The bet | "at most 2 channels per client: one inside this mechanism, and one onchain ... (1 + FRACTION x N where the LSP bets that FRACTION < 100%)" | 1143/9:5 |
| JIT end date | "The onchain channel itself can be infected with a `CLTV` branch for the LSP so that after the period, the client has to move to a new factory and consolidate both channels into a single channel" | 1143/9:7 |
| JIT end date (later) | "fund an onchain channel with the client, with a timeout equal to the timeout of the current SuperScalar the client is on. (the timeout on the onchain channel can be implemented as an `nLockTime`d transaction that can spend the funding transaction output)" | 1242/2:767-773 |
| Who carries the risk | "The LSP takes on this risk (i.e. the price it quoted remains the same, thus, the LSP has to factor in the risk that other client apps do not come online fast enough)" | 1242/2:774-777 |
| Splice the on-chain channel | "If the LSP has already opened an onchain channel, and the other clients do not respond fast enough ... then the LSP can splice into the existing channel. Basically, onchain is used as a fallback in case of coordination problems" | 1242/2:779-783 |
| Fixed prices | "The cost of purchasing the inbound liquidity can be made fixed via the use of onchain feerate futures" | 1242/2:164-165 (with 99) |
| JIT at onboarding | "the client uses a JIT channel flow, such as [LSPS2] ... the app presents this as being unable to increase the account limit until after the app moves the user funds from the onchain JIT channel to a SuperScalar" | 1242/2:541-554 |
| On-chain room costs more | "the cost of adding new inbound liquidity in an onchain channel is higher" | 1242/2:548-549 |
| Automatic upgrades | "The app may provide an option that authorizes it to automatically upgrade account limit when the account limit is being approached" | 1242/2:745-747 |
| Why a stock | "the only way for the LSP to provide actual inbound liquidity is to lock up funds in an `L`-only output, effectively the "sales stock" of liquidity" | 1143/1:414 |
| One member is pointless | "If there is only one client, such a construction is pointless" | 1242/1:452 |
| Pay the partner | "`B` can be paid some small fraction of the price"; "the LSP can simply offer a small amount of free inbound liquidity to `B`" | 1143/1:424, 1143/1:426 |
| The partner's free room | "we "simply" add another `B & L` output as an extra channel" | 1143/16:85 |
| Grouping | "The LSP can monitor the uptime of clients, and bin them according to what time of a 24-hour day they are most likely to be online" | 1242/1:947 (1143/1:432) |
| Grouping, why | "if an LSP has clients globally, grouping them by timezone would be helpful" | 1143/1:436 |
| Arity | "The best arity for leaf nodes is 2" | 1242/1:955 |
| Bigger groups | "If the group that needs to be awoken is big enough ... the chances all of them are online is low enough that you would not bet on it anyway and would just fall back to onchain" | 1242/1:970 |
| Local multipath | "the LSP and client now have to implement local multipath" | 1242/1:795; 1143/16:150 |
| Sales lengthen exits | "The cost of unilateral exit increases with each state change, i.e. each time a client buys liquidity" | 1242/1:792 |
| Splice inside: unsafe | "the LSP can trivially invalidate the splice transaction by simply spending from the `B & L` output"; "it is not safe to use internal splicing inside offchain mechanisms"; "Splicing in general is only safe if confirmed onchain" | 1143/16:184, :197, :201 |
| Why not a plain timeout tree | "the big problem with just using a timeout-tree is that you cannot really buy additional liquidity dynamically ... you need to actually wait around for the daily period when the LSP creates a new timeout-tree. So, that's even worse than a JIT channel ... we always have this JIT channel mechanism as a fallback" | Podcast 2024-10-31, answer before "What about overloading channels with liquidity from the start?" |
| Why off-chain first: fee risk | "nobody can control the onchain feerates easily, right? It could go up, it could go down, it could spike, it could drop ... our hope here is that this fallback of doing a JIT channel onchain is rare enough that even if it happens during a fee spike, we can swallow this additional cost ... our goal here is to try to minimize our use of the blockchain in order to keep our risk from onchain feerate spiking low" | Podcast 2024-10-31, same answer |
| Overloading at the start | Asked "why can't the LSP just overload the individual channels with liquidity at the start?" together with a second question, he answered "Yeah, that certainly can be done. So the question is, are we going to wait for a bunch of LSPs to make that happen" | Podcast 2024-10-31, "What about overloading channels with liquidity from the start?" |

### 2.2 What he does not say [I]

- **Whether overloading every channel at the start is wise.** His podcast answer goes straight to the second half of a two-part question (many LSPs opening trees every block). His position on capital is in 1242/2 instead: room is capital, it must be paid for, and it cannot be fractionally reserved. Our reading: overloading is allowed, priced and opt-in. It is not the default (D-liqplan-5, an owner's money choice).
- **How a JIT channel is backed up, watched, or credited before confirmation.** LSPS2 (which he cites) leaves zero-conf trust to the client; Gazpacho's rules decide it (section 3.4).
- **Whether the JIT end date favours the host or the member.** 1143/9 gives the host a `CLTV` branch, which is the old default. 1242/2 (2024-11-25, written after the inversion of 1143/26, 2024-10-09) only says "an `nLockTime`d transaction". Section 3.4 takes the inversion's side (D-liqplan-3).
- **How the channels are consolidated.** "consolidate both channels into a single channel inside the next ... mechanism" (1143/9:7) gives no mechanism. Section 3.4 does it by balance, not by spending the JIT outpoint in the shared transaction (D-liqplan-12).
- **Numbers.** No prices, rates, uptimes, break-even points or chain-space budgets. Every number in sections 4 and 5 is ours.

---

## 3. Each way in detail

### 3.1 A bigger channel at join

**What.** The member's channel is created larger than it needs today. Under spare rule 1 the host funds each member's subtree bottom-up (`spec/terms.md` 4.2a), so +X of room is +X of funding [C: 101,776 → 201,776 per member at 64 members].

**Costs.** No transaction and no vbyte more. The host locks X for the whole life, sold or not; at a 5% a year price of capital [I] that is about 417 sat per member-month for X = 100,000 [C]. Exits are unchanged in size. Under design 2 the payout at E pays the member its capacity, so the host's stake against abandoning it is larger. That is safer for the member, and dearer for a host that abandons it.

**Today.** `channel_sat` is one lobby term, so a host can only offer lobbies of different sizes. Per-member capacities are `spec/terms.md` open point 6, "not scheduled" (`SPARE-LIQUIDITY.md` 8). The roadmap proposes deciding them in 6a's spec (its G6).

**Order.** Per lobby: available now. Per member: with 6a's spec, or earlier if the owner wants it as the cheap first answer (D-liqplan-5, an owner's money choice).

### 3.2 Spending, or swapping out, to free room

**What.** Room is capacity less balance, so any payment out frees room. Three kinds:
- **Spend** over Lightning: routing fees only.
- **Swap out** to an on-chain coin: the designer's "mutual exit where the client swaps funds inside the mechanism for onchain funds using standard HTLCs" [S 1143/1:386]. The swap service funds an on-chain HTLC, and the member pays it over Lightning and claims the coin.
- **Move** to another of the member's factories (`MULTI-FACTORY.md` 3, paths B and C).

**Costs.** Spending costs nothing on chain. A swap-out costs about 154 vB for the provider's lock-up and 111 vB for the member's key-path claim [I]: 27 / 265 / 2,650 / 13,250 sat at 0.1 / 1 / 10 / 50 sat/vB, plus the provider's fee, all paid by the member. A move costs the host's internal fee (`12-many-factories.md`'s `internal_fee`), possibly 0.

**Awake.** The member and the host, plus the swap service for a swap. If the host is away, nothing moves and nothing is lost.

**Needs first.** Payments (Slice 2), the wider network (06, Slice 5), and an outside swap service in 1.0 (OD-11, `01-early-leave.md` EL-C7). A host-run swap (the designer's assisted closure) comes after 1.0 unless the owner pulls it in.

**Order.** With payments: the first of the owner's steps.

### 3.3 A bigger channel at renewal, and several factories

**(a) At renewal.** On the renewal day the member is carried into the next rung (`04-rotation-laddering.md`, `LADDERING-DESIGN.md`) with a larger channel. The extra room is one larger output in the rotation's single transaction, so it costs **no vbyte more** [C]. The price is a host term (F11: the move fee, a room price; 02 C-7 (c) already lists "at rotation only, as a bigger capacity in the next rung"). The catch is the wait: up to the host's cadence. The designer gives a 30-day life with a 3-day dying period [S 1242/1, "Laddering"], and our 04 proposes a cadence of k ≤ D days. A member that misses every window is left behind and paid at E (design 2); its room is not raised.

**(b) Several factories.** The member joins another lobby, with the same or another host, and gets a second channel there (`12-many-factories.md`, 9a and 9b). Its share of that factory's funding transaction is about 210/n vB (0.4 / 3 / 33 / 164 sat at 64 members [C]). The designer names the downside: "you need to join a different timeout-tree ... Now you've still got two channels on two separate trees that you are managing" [S podcast]. A payment bigger than either channel's room needs payer-side multipath (two hosts) or local multipath (one host, section 3.4).

**Order.** (a) with renewal (4b carries balances); (b) with 9b.

### 3.4 An on-chain JIT channel from the host: the design sketch [P]

The designer's fallback for every other way (1143/7:16; 1242/2:763-783). The owner's decision makes it the first piece of the receiving-room phase and keeps it rare. Nothing of it exists in Gazpacho today. **It is an ordinary on-chain channel: it shares no output, transaction or state with any factory.**

**When it is opened.**
1. **The member asks** ("upgrade account limit"), by hand or by a standing rule that fires when room falls below a threshold [S 1242/2:745-747], and the wallet has nothing cheaper to offer first (section 6). Once shared leaves exist, the host first tries a sale (3.5), and opens a JIT channel when the partner does not answer within `WAKE_WAIT` (`08-phone-wake.md` 5.4).
2. **Not on an incoming payment by default.** LSPS2's payment-triggered open needs zero-conf credit (below), or a held HTLC for about 30 minutes while the opening is buried. Both are worse than asking ahead. The standing rule exists so that the member asks before the room is gone.

**What is on chain, and who signs.**

| Transaction | Inputs | Outputs | Signers | Fee |
|---|---|---|---|---|
| **JIT funding** | The host's own coins (the designer's "LSP-single-sig funds") | The channel output, X + P(R), a key-path-only P2TR MuSig2 aggregate of the host's and the member's fresh channel keys; the host's change | The host alone, broadcast only after it holds the member's signature on the host's commitment 0 and the signed payout at E | The host's, at the market rate: 154 vB |
| **Commitments** | The channel output | As `spec/channel.md` | Host and member, by the channel engine | As `spec/channel.md` |
| **Payout at E_jit** | The channel output, key path | The member's payout script: the capacity X; P2A | Host and member, at the open, before the funding is broadcast | From P(R), prepaid by the host (as `spec/exit.md` 5.9) |
| **Drained close** | The channel output, key path, after the member's balance is 0 | The host's own output; no P2A needed (signed live at the market rate) | Host and member, cooperatively, in its own transaction | The host's: 111 vB |

**Keys.** A fresh hardened channel key per JIT channel, as 02 does for a sale channel. `spec/channel.md` CN-3a forbids one key pair across two outputs.

**Trust and zero-conf.** Until the funding is buried, the host can double-spend its own coins and wipe the channel. Whatever the member was credited in it is then lost. **Proposal: no credit before burial at the member's depth**, the same rule as C11 for a factory (`spec/safety-rule.md`). Room then arrives after about 3 blocks (D-liqplan-2). A zero-conf mode, crediting up to a cap such as `UNPROTECTED_MAX`, is an owner's money choice for later, shown to the person as trust in the host. The member signs nothing that spends any other coin of its own, so the worst case of a failed JIT is the amount credited in it.

**Its end date.** E_jit = the end date E of the factory the member is in when the JIT channel opens, as the designer's later text says ("a timeout equal to the timeout of the current SuperScalar") [S 1242/2:767-771]. At E_jit the pre-signed payout pays the member the channel's **capacity**: the inversion of the timeout default [S 1143/26], as design 2 does for factory channels. The host must therefore drain and close, or force-close, the channel before E_jit, or lose its side. That rules out the host-favouring `CLTV` branch of 1143/9 (D-liqplan-3). A JIT channel opened in the dying period takes the next rung's E.

**Ending it at renewal: drain, then close alone (review M5)** [P]. Draft 1 folded the JIT channel into the rung's rotation transaction as one more input. Review rev296a's M5 showed the flaw:
- The JIT funding output is confirmed, and both the host and the member hold a signed commitment that spends it.
- If either broadcasts that commitment between the signing of the rotation and its confirmation, the rotation transaction is invalid for **every** member of the rung.
- This is the same shape as the designer's warning against splicing inside a mechanism [S 1143/16:184-201]: a shared transaction depending on an input that one party can spend alone.

Draft 2 never puts a JIT outpoint in a shared transaction (D-liqplan-12):
1. At renewal the member's new factory channel is sized for its factory balance, its JIT balance and the room it asks for (3.3 (a)).
2. Once the new factory is live (C11), the member pays its whole JIT balance over Lightning into its new factory channel, through the host (`MULTI-FACTORY.md` 3.1 path B; the host's internal fee, possibly 0). This is a normal payment between two of its own channels: every part or none, and it fails back if anything goes wrong.
3. With the member's balance at 0, host and member sign a cooperative close paying everything to the host, in its own transaction (111 vB).
4. If the member then refuses to sign, the host force-closes. Its own commitment pays the member 0 and the host everything after its delay. That costs the host, and nobody else.

The designer's "consolidate both channels into a single channel" [S 1143/9:7] holds by balance: after renewal the member has one channel, holding both balances. The cost is 53 vB more per use than the fold (265 vB, not 212). A spoiled close now harms only the two parties to that channel.

**Who pays what.** The host funds X and pays the open and the close at the market rate. The member pays a price quoted beforehand. The designer's model is a fixed price, with the LSP carrying the fee risk [S 1242/2:774-777], or LSPS2's `min_fee_msat` plus `proportional` for an express open [S 1242/2:541-546]. **Owner's money choice** (D-liqplan-4); for illustration only: the on-chain cost at a planning rate of 10 sat/vB (2,650 sat) plus 02's sale price (500 sat + 1% of the room, 1,500 sat for 100,000) [I]. The price is collected as 02 C-7 (a): from the first receipts in the new channel, so the member never pays for room it did not get. Because JIT is to stay rare, its price should not undercut the shared stage's sale price once that exists [I].

| r (sat/vB) | Open (154 vB) | Drained close (111 vB) | Total to the host | If closed with a member output (308 vB) |
|---|---|---|---|---|
| 0.1 | 16 | 12 | **28** | 31 |
| 1 | 154 | 111 | **265** | 308 |
| 10 | 1,540 | 1,110 | **2,650** | 3,080 |
| 50 | 7,700 | 5,550 | **13,250** | 15,400 |
| 200 (spike) | 30,800 | 22,200 | **53,000** | 61,600 |

[C; at 0.1 sat/vB the open and the close round up separately (28); the calculator rounds 265 vB once (27), which is the figure used elsewhere in this file]

**Who must be awake.** At the open: the host, and the member for the channel's opening exchange, the payout's signature and, under the no-zero-conf rule, until burial before using the room. At renewal: the member, in one window, as it must be anyway, and once more afterwards to drain and sign the close. If the member misses every window, the JIT channel stays open to E_jit. The host then closes it cooperatively, force-closes it (its cost, as H6), or pays the capacity at E_jit.

**Backup and the tower.** A JIT channel is the first stand-alone channel Gazpacho would have, outside any tree.
- **Journal:** new record types for the JIT channel (funding outpoint, key index, E_jit, the signed payout), added to `gz_journal_type_known` (`spec/journal.md`).
- **Backup and restore:** the backup carries them, and restore finds the channel by its key index (`spec/exit.md` 3.4's gap scan, roadmap G5).
- **The tower:** it gets the usual penalty blobs per revoked commitment (`spec/watchtower.md`). No new blob kind is needed, since the commitment spends a confirmed outpoint rather than a tree path [I].
- **Two engines extended:** the funding guard (`core/funding`) follows the JIT funding to its depth, with the same `funding_reorganised` and `funding_double_spent` answers; the exit engine learns a channel whose path is just "the funding is already on chain".

**Local multipath.** With a factory channel and a JIT channel to the same host, a payment bigger than either channel's room arrives in parts, one per channel, under one hash [S 1242/1:795]. The member releases the secret only when every part is committed and passes the channel checks: "every part or none" (MT-71's target, `docs/MILESTONE-TEMPORARY.md`). MT-71 now lifts at 6a; the JIT slice, which comes before 6a, brings it forward (D-liqplan-10). Until then, the member's invoices are capped at the larger channel's room, as today's PW-17.

**A second request in the same life.** A second JIT channel, up to a host-term count, or a splice into the first (3.7, after 1.0). Proposal: a second JIT channel; the count is a host term the owner sets for Gazpacho's own hosts (D-liqplan-9).

**Open points for the JIT slice's spec.**
- **JIT-OP-1: a coinless member's lone close before E_jit** (review L5). If the host stops serving, the member can wait for E_jit's payout, which it can bump from its own output. Closing earlier needs its commitment's anchor child and a coin, and `to_local` is delayed. With payments in flight near their deadlines it must close early. Options: the designer's "deposit insurance" reserve coin above a threshold (1242/2); a cap on a JIT channel's in-flight amount for a coinless member; or a host-prepaid fee on the member's commitment. To decide in the spec, failing closed: no credit above what the member can enforce.
- **JIT-OP-2: the tower's handling of a stand-alone channel**, confirmed against `spec/watchtower.md`.
- **JIT-OP-3: the restore scan** finding a JIT channel from the seed alone.

**Tests the slice must carry** (regtest; outcomes, not just refusals):
- open, credit only after burial, pay into it, drain at renewal, drained close: amounts to the satoshi and the host's change txid;
- **M5's case:** the member broadcasts its JIT commitment during the renewal window. The rung's rotation transaction still confirms, every other member's new channel opens with its exact balance, and the JIT channel resolves on its own: the member's balance by its commitment, the host's by its delay;
- not drained: the payout at E_jit pays the member exactly X;
- a double-spent funding before burial: nothing credited, `funding_double_spent`;
- a payment split across the factory and JIT channels: all parts or none.

**Needs first.**
- Payments to the wider network (06, Slice 5), so a JIT channel is useful at all.
- The channel engine and the funding guard on a stand-alone funding.
- The exit engine and the tower for a stand-alone channel.
- Renewal with carried balances (4b), for the drain into the next factory.
- Local multipath.

**Rough effort** [I]: about 30 to 45 builder-days, SAFE lane, two reviews. That is the delay it puts in front of 6a (section 7). The parts:
- channel, guard and exit for a stand-alone channel: about 15;
- journal, backup and tower: about 6;
- drain and close at renewal: about 4;
- local multipath: about 8;
- the host side (coin selection, pricing, the standing rule, the ceiling's counter of section 4.4): about 5;
- the wallet's display: about 2.

### 3.5 Buying from a shared leaf's stock

The design is `02-liquidity-sales.md`, with the stock described in `SPARE-LIQUIDITY.md`. Here is only its place among the seven ways, plus the two additions the owner asked about. Per the owner's decision, this becomes **the normal way to add room**.

**Costs.**
- **Now:** no transaction.
- **Each sale:** one chained step (167 vB, 210 vB with a helper channel), published only if the buyer exits alone. The buyer's bump then costs 0 / 0 / 2,763 / 13,883 sat at 0.1 / 1 / 10 / 50 sat/vB per step [C; same as `SPARE-LIQUIDITY.md` 3.3].
- **Capital:** the host locks the stock for the whole life, X/K per member if each leaf's stock is one sale of X. That is +50,000 per member at K = 2 [C].

**Awake.** The buyer, **every** other member of its leaf, and the host. With partners each online with probability p, a sale needs p^(K−1): 0.8 at K = 2, 0.51 at K = 4 for p = 0.8 [C]. That is the designer's reason for arity 2 [S 1242/1:955].

**Grouping neighbours by active hours** [S 1242/1:947; 1143/1:430-436] [P]
- **How the host groups.** It records, per member, the hours of the day the member connected over the past weeks: a histogram of 24 bins it sees anyway. When it proposes a new factory (creation or rotation), it pairs members whose busiest hours overlap most, and puts pairs with neighbouring hours in adjacent subtrees, so a later "up a level" (3.6) also finds them awake.
- **What the member checks.** The tree's placement order is part of the proposal the member checks (`docs/DESIGN.md` 7). Nothing in the member's safety depends on the order.
- **A sockpuppet partner.** A host could pair a member with its own sockpuppet. Under 02's chaining (C-1, C-15) a sockpuppet can only refuse to sign, never take back sold room. Each refusal is then a JIT channel at the host's quoted price, and counts against the host's JIT ceiling (4.4). The host harms only its own margin.
- **Privacy.** Nothing new: the host already sees when members connect (`docs/THREAT-MODEL.md` 2.1). The member's wallet learns nothing about its partner beyond what a sale round shows.
- **Where.** In 6a's spec, where placement is set (roadmap G1). The data can be gathered from the first factory on.

**Paying the neighbour who wakes** [S 1143/1:424-426; 1143/16:85] [P]
- **The options.** (a) A share of the sale price, paid to the partner over Lightning by the host when the step is signed. (b) The designer's free room: a helper channel in the same step (02 6.2's sale 2).
- **Proposal: (a) by default.** It adds no channel, no key, no exit step and no coverage case to the partner. (b) costs the partner a longer exit and the host 43 vB of step per helper.
- **The share** is an owner's money choice (D-liqplan-7); for illustration, 10% of the price [I].
- **If the partner never wakes,** nothing is paid, and the buyer gets a JIT channel.

**Order.** Shared leaves (6a), then sales (6b), after the JIT slice, with gate (c).

### 3.6 Going up a level in a timed tree

**What.** When a leaf's stock is sold out, the host replaces a higher state transaction to move stock from a neighbour leaf, waking everyone under it [S 1143/1:267; 1242/1:969-970].

**In Gazpacho.** Every level is fixed (owner decision 9), so there is nothing to replace. `03-timed-levels.md` proposes at most one timed layer: the leaf state transaction over K > 1 sub-factories (TLV-1). That is the designer's 2-by-2 wide leaf, so going up once means waking the leaf's other members, not the whole tree. Nothing above it ever moves; the designer allows removing state transactions "beyond a few layers away from the leaves" [S 1242/1, "Arity"].

**Costs.**
- **At the time:** nothing on chain.
- **On every member's exit:** one more state transaction on the path, and up to 432 more blocks of relative delay (about 3 days) on every exit and on every incoming payment's `min_final_cltv_delta` [V: 03 section 4].
- **The odds of waking everyone.** The buyer is already online, so going up in a 4-member wide leaf needs the other 3: 0.8³ = 0.51 at p = 0.8. In an 8-member group it would need the other 7: 0.8⁷ = 0.21 [C]. This is why the designer would "just fall back to onchain" for big groups.

**If they are not awake.** A JIT channel.

**Safety.** Old states need a poison, and a member above its coverage has under a day of safe absence (03). Gate (b) applies.

**Order.** Conditional, after 6b, only if signet shows sub-factories running out of stock between renewals (03 TLV-1, roadmap F7). Never more than that one layer (D-liqplan-8).

### 3.7 Splicing, and why the designer calls it unsafe inside a factory

**Inside a factory.** Suppose a splice of `A`'s channel also spends `B & L`, because `B` was given free room or bought room first. If `B` is a sockpuppet of the host, "the LSP can trivially invalidate the splice transaction by simply spending from the `B & L` output, as it is actually in possession of both keys" [S 1143/16:184-185]. The host takes back sold room by spending an input the splice depends on. Hence "it is not safe to use internal splicing inside offchain mechanisms; we should use cut-through instead when transaction replacement is possible" and "Splicing in general is only safe if confirmed onchain" [S 1143/16:197-201]. Sales therefore open new channels (02; `docs/DESIGN.md` 7), and the roadmap proposes taking in-factory splicing out of 1.0 (D-roadmap-6). This document agrees and adds no exception. The same reasoning is why a JIT channel is not folded into a shared transaction (3.4, M5).

**On an on-chain channel** (a JIT channel), a splice-in is a confirmed transaction:
- **What it is:** the channel output and a host coin in; the larger channel output and change out. About 212 vB: 22 / 212 / 2,115 / 10,575 sat [C].
- **What the designer says:** he uses it as the second fallback [S 1242/2:779-781]. It is safe once buried.
- **What it needs:** a splice protocol that keeps two channel states live until the splice is buried. The designer notes this shares code with the account-limit upgrade's two sets of state [S 1242/2:788-797].
- **Why later:** that is a large SAFE piece for a second request in the same life, which a second JIT channel also answers. **After 1.0** (D-liqplan-9).

### 3.8 Who pays, in one place

| Way | Pays the chain | Pays the price | Carries the fee risk |
|---|---|---|---|
| 1 Bigger at join | — | The member, as a room price or a larger fee (owner's choice) | — |
| 2 Spend / swap | The member (swap) | The member (swap fee) | The member |
| 3a Renewal | None extra (the shared rotation transaction is paid by the host anyway) | The member (room price or move fee, F11) | None extra |
| 3b Second factory | The host (that factory's funding) | The member (join fee, if any) | The host |
| 4 JIT | The host (open and close) | The member, a price quoted beforehand | **The host** (the designer: the quoted price stays) |
| 5 Sale | Nobody now; the buyer if it exits alone | The member (02 C-7); a share to the waking partner [P] | The buyer, for its own exit |
| 6 Up a level | Nobody now; everyone below, in exit delay | As a sale | Every member below, in time |
| 7 Splice (on chain) | The host | The member | The host |

---

## 4. Chain space per member

The owner asked how much of the chain each way uses, honestly counted. This section counts every transaction a member causes in a month, in vB per member-month (one 30-day factory life), at 8, 23 and 64 members [C].

### 4.1 What is counted [I]

**A factory, solo or shared stage alike.** The rotation (close-and-fund) transaction once a life: 81 + 43 × (2 + departing outputs) vB, with 5% of members leaving at each renewal. And forced exits: a member absent from every renewal window is forced out, or paid at E, which publishes its tree path, its commitment (224 vB) and a sweep (111 vB). Paths are 1,046 vB at 8 members, 1,380 at 23 and 1,466 at 64; a forced exit counts the whole path, as if no sibling had published any of it (an over-count). Forced exits per month are shown at 0%, 0.5% and 2%. Factory creation for brand-new members rides in a rotation transaction, as an extra output.

**JIT, at a share s of members per month.** 265 vB per use (open, then drained close). A member that needs JIT every month pays 265 vB every month, because the channel is closed at each renewal (3.4).

**Shared stage.** The factory's own, plus its JIT fallbacks. At q = 0.25 and p = 0.8, 7.5% to 8.3% of members a month [C].

**Plain Lightning channels, for comparison.** One channel per user, opened (154 vB) and closed cooperatively (154 vB) over a 12-month life [I]. Forced closes at the same monthly rates (commitment and sweep). Top-ups for a share s by a splice-in (212 vB). Batched opens would be smaller; this is a single-user wallet's honest case.

### 4.2 The figures

**The factory alone (no JIT), vB per member-month, at 0% / 0.5% / 2% forced exits a month:**

| Members | Factory | Plain channel |
|---|---|---|
| 8 | 23.0 / 28.3 / 43.9 | 25.7 / 27.3 / 32.4 |
| 23 | 9.4 / 16.3 / 37.0 | 25.7 / 27.3 / 32.4 |
| 64 | 4.8 / 12.1 / 34.1 | 25.7 / 27.3 / 32.4 |

**With JIT, at 2% forced exits (the conservative case):**

| Members | JIT 0% | JIT 5% | JIT 25% | JIT 100% | Shared stage (q 0.25, p 0.8) |
|---|---|---|---|---|---|
| 8 | 43.9 | 57.2 | 110.2 | 308.9 | 63.8 |
| 23 | 37.0 | 50.3 | 103.3 | 302.0 | 58.9 |
| 64 | 34.1 | 47.3 | 100.3 | 299.1 | 54.0 |
| Plain channel, top-ups at the same share | 32.4 | 42.9 | 85.2 | 243.9 | — |

At 0.5% forced exits, subtract 15.6 (8 members), 20.7 (23) or 22.0 (64) from each factory figure; for plain channels, subtract 5.1.

**What it says.**
- **Forced exits decide the factory's chain advantage.** At 64 members a factory member uses 4.8 vB a month if nobody is forced out, a fifth of a plain channel. At 2% a month forced out (over-counted), it uses about as much as a plain channel. Renewal windows, waking (08) and the notices (09) are what keep the factory cheap, more than its size.
- **Small factories gain little.** At 8 members the factory never beats a plain channel by much, because one rotation transaction is shared by only 8.
- **JIT for everyone is worse than plain channels.** At 100% use a member pays 265 vB every month, where a plain channel opens once a year. This is the owner's point: a JIT channel shares nothing.
- **Shared leaves keep top-ups off the chain.** At the same demand they use about half the JIT stage's space at 25% demand. Most of what remains is the factory itself.

### 4.3 A million users

All block space for a month is 4,320 blocks of 1,000,000 vB, 4.32 billion vB. One million members' share of it [C]:

| Forced exits a month | Members per factory | JIT 0% | JIT 5% | JIT 25% | JIT 100% |
|---|---|---|---|---|---|
| 0.5% | 8 | 0.65% | 0.96% | 2.19% | 6.79% |
| 0.5% | 23 | 0.38% | 0.68% | 1.91% | 6.51% |
| 0.5% | 64 | **0.28%** | **0.59%** | 1.81% | 6.41% |
| 0.5% | Plain channels (top-ups at that share) | 0.63% | 0.88% | 1.86% | 5.53% |
| 2% | 8 | 1.02% | 1.32% | 2.55% | 7.15% |
| 2% | 23 | 0.86% | 1.16% | 2.39% | 6.99% |
| 2% | 64 | 0.79% | 1.10% | 2.32% | 6.92% |
| 2% | Plain channels | 0.75% | 0.99% | 1.97% | 5.65% |

So a million users in 64-member factories with few forced exits need about 0.3% of all blocks. Adding JIT for 5% of them a month roughly doubles that. JIT for everyone needs over 6%, more than plain channels.

### 4.4 A ceiling on JIT use [P]

**The metric.** `jit_share_30d`: JIT channels opened by a host in the last 30 days, divided by its members. The host computes it from its own records, shows it on its dashboard and logs it daily. For Gazpacho's own signet hosts it goes into the owner's reports.

**The ceiling: 5%.** At 64 members with 0.5% forced exits, 5.8% is where a factory member's chain space (12.1 + 0.058 × 265) reaches a plain channel's (27.3) [C]. 5% keeps a factory member below a plain channel user, which is the point of a factory. At 23 members parity is 4.2%, and at 8 members a factory is already at parity without any JIT. So the ceiling also says that small factories should not lean on JIT at all.

**What happens above it:**
- **Above 5% (watch):** the host's planner offers every member that used JIT this month a bigger channel at its next renewal (3.3 (a)), so JIT is not reopened monthly. The wallet's own offer order (section 6) already puts renewal first.
- **Above 10% for two months running (act):** the host reviews its sizing (`channel_sat`, its cadence, its stock once shared leaves exist). For Gazpacho's hosts the owner reviews it. Nothing is refused to a member: a member short of room always gets an answer, at a price.

**Not decided:** the threshold values are the owner's (D-liqplan-13). Our central demand case (q = 0.25 who cannot wait) gives a JIT share of 25% in the solo stage and 7.5% in the shared stage, both above 5%. The ceiling therefore assumes, as the owner does, that most members wait for renewal or buy from the stock, and that q = 0.25 is a stress case.

---

## 5. How urgent is the shared stage, and what covers the gap until it lands

Solo leaves are the first stage of shared leaves, not a rival (the owner, 2026-12-17). The question here is not which to build: both are built, JIT first. It is how much the gap costs before shared leaves land, and what drives that cost.

### 5.1 The model [I]

Per factory life (30 days):
- `channel_sat` 100,000.
- A fraction **q** of members need X more room before their next renewal and cannot wait.
- A leaf partner is online when asked with probability **p**.
- Shared leaves have K = 2 with a stock of X per leaf (one sale). At 23 members: 11 pairs and one solo leaf.
- Every unmet request becomes a JIT channel, opened and closed (265 vB).
- The rotation and forced exits are the same in both stages, and are left out.
- The host's capital is priced at 5% a year, an owner's money choice (D-liqplan-11).

Central case: X = 100,000, q = 0.25, p = 0.8. Every figure is from `receiving_room_calc.py`.

### 5.2 The figures (q = 0.25, per factory-month)

"JIT fees" are the JIT channels' own chain fees. Capital is the host's, priced at 5% a year.

| Members | Stage | Host capital (per member) | JIT channels | JIT fees at 0.1 / 1 / 10 / 50 / 200 sat/vB | Capital at 5%/yr |
|---|---|---|---|---|---|
| 8 | Renewal only (members wait) | 813,790 (101,724) | 0 | 0 | 3,391 |
| 8 | All bigger at join | 1,613,790 (201,724) | 0 | 0 | 6,724 |
| 8 | **Solo stage (renewal + JIT)** | 1,013,790 (126,724) | 2.00 | 53 / 530 / 5,300 / 26,500 / 106,000 | 4,224 |
| 8 | Shared stage, p = 0.5 | 1,317,351 (164,669) | 1.12 | 30 / 298 / 2,981 / 14,906 / 59,625 | 5,489 |
| 8 | **Shared stage, p = 0.8** | 1,264,851 (158,106) | 0.60 | 16 / 159 / 1,590 / 7,950 / 31,800 | 5,270 |
| 23 | Renewal only | 2,341,075 (101,786) | 0 | 0 | 9,754 |
| 23 | All bigger at join | 4,641,075 (201,786) | 0 | 0 | 19,338 |
| 23 | **Solo stage** | 2,916,075 (126,786) | 5.75 | 152 / 1,524 / 15,238 / 76,188 / 304,750 | 12,150 |
| 23 | Shared stage, p = 0.5 | 3,749,479 (163,021) | 3.34 | 89 / 886 / 8,861 / 44,305 / 177,219 | 15,623 |
| 23 | **Shared stage, p = 0.8** | 3,605,104 (156,744) | 1.90 | 50 / 504 / 5,035 / 25,175 / 100,700 | 15,021 |
| 64 | Renewal only | 6,513,634 (101,776) | 0 | 0 | 27,140 |
| 64 | All bigger at join | 12,913,634 (201,776) | 0 | 0 | 53,807 |
| 64 | **Solo stage** | 8,113,634 (126,776) | 16.00 | 424 / 4,240 / 42,400 / 212,000 / 848,000 | 33,807 |
| 64 | Shared stage, p = 0.5 | 10,538,082 (164,658) | 9.00 | 238 / 2,385 / 23,850 / 119,250 / 477,000 | 43,909 |
| 64 | **Shared stage, p = 0.8** | 10,118,082 (158,095) | 4.80 | 127 / 1,272 / 12,720 / 63,600 / 254,400 | 42,159 |

At 64 members, the two stages' JIT fees plus capital:

| Rate | Solo stage | Shared stage (p = 0.8) | Difference |
|---|---|---|---|
| 1 sat/vB | 38,047 | 43,431 | The solo stage is cheaper by 5,384 |
| 10 sat/vB | 76,207 (1,191 per member) | 54,879 (857 per member) | The shared stage saves 21,328 |
| 50 sat/vB | 245,807 | 105,759 | The shared stage saves 140,048 a factory-month (about 2,188 per member-month); across the designer's 33 live rungs, about 4.6 million sat a month for one host |

### 5.3 The break-even and its drivers (review M1)

The break-even is the market rate above which the shared stage costs less, in JIT fees plus capital, than the solo stage [C]. Starting from the central case (X = 100,000, 5%, q = 0.25, p = 0.8, JIT capital counted for the whole life, which favours the shared stage):

| Driver changed | Break-even (sat/vB) |
|---|---|
| None (central) | **2.8** |
| Top-up size X = 25,000 / 50,000 / 200,000 | 0.6 / 1.4 / 5.7 |
| Price of capital 2% / 10% / 15% a year | 1.1 / 5.6 / 8.4 |
| Partner uptime p = 0.5 / 0.6 / 0.9 / 1.0 | 5.4 / 4.3 / 2.3 / 1.9 |
| Demand q = 0.10 / 0.50 | 8.5 / 1.0 |
| JIT capital held half a life | 3.6 |
| All favourable to sharing (q 0.5, p 0.9, X 25,000, 2%) | **0.05** |
| All unfavourable (q 0.1, p 0.5, X 200,000, 15%, half life) | **93** |

The q-by-p grid at X = 100,000 and 5%:

| | p = 0.5 | p = 0.8 |
|---|---|---|
| q = 0.10 | 14.6 | 8.5 |
| q = 0.25 | 5.4 | 2.8 |
| q = 0.50 | 2.5 | 1.0 |

**How the drivers work.**
- **Linear in X and in the price of capital.** The stock, and so the capital gap, grows with X and is priced at the rate. The chain bytes saved do not depend on X.
- **Falls as demand and partner uptime rise.** More sales are made off-chain.
- **Independent of the member count.** The figures at 8 members match 64 to 0.1 sat/vB, because both sides grow in proportion to the members.

**Capital.** At X = 100,000 the shared stage locks more than the solo stage with JIT (158,095 against 126,776 per member). At X = 50,000 it is 129,345 against 114,276. The shared stage saves capital only against making every channel bigger (201,776 per member).

**Fees.** 0.1 sat/vB is the project's fee rate on signet, by policy. It is not a market observation, and no conclusion here rests on it.

### 5.4 What the averages leave out

**For the shared stage:**
- **Fee-spike exposure.** This is the designer's own reason for trying off-chain first [S podcast: "it could spike ... our goal here is to try to minimize our use of the blockchain in order to keep our risk from onchain feerate spiking low"]. A host quoting fixed prices, as he proposes, carries the tail.
  - At 200 sat/vB each JIT costs 53,000 sat.
  - In a spike month at 64 members and q = 0.25, the solo stage puts 848,000 sat of JIT fees at risk, the shared stage 254,400 [C].
  - Shared leaves move only (1 − served) of the top-ups into that tail.
  - An average rate hides this. The break-evens above understate the shared stage's value to a host that must quote stable prices.
- **Room in seconds** rather than about 30 minutes, with no trust in an unconfirmed opening.
- **Chain space** (section 4): about half the JIT stage's at the same demand.

**Against the shared stage:**
- every sale lengthens the buyer's exit (+2,763 sat at 10 sat/vB per step, if it exits alone);
- coverage below capacity needs the member's own coin (02 6.3);
- gate (c), OD-40, and about 68 builder-days (README 1).

### 5.5 Conclusion [I]

The solo stage with renewal and a JIT fallback covers the gap until shared leaves land. Its cost is acceptable while fees are low or top-ups small, and while most members can wait for renewal day. It is not the end state:
- the break-even sits within a few sat/vB for plausible inputs;
- fee spikes always favour the shared stage;
- JIT at any scale uses more chain space than the factory itself.

The owner's order (JIT first, then shared leaves as the normal way) matches the numbers. JIT is needed in both stages, and it is the solo stage's only fast answer. Shared leaves are what keeps JIT rare. The ceiling of section 4.4 measures whether it is.

---

## 6. When the wallet offers each way, and in what order [P]

**When.** The wallet checks room after every payment received and at every start. It offers more room when room falls below a threshold. The threshold is the member's standing rule (1242/2:745-747), by default 20% of total capacity or the largest receipt of the last 30 days, whichever is larger [I]. It also offers room when a payment fails for lack of it. It never acts without the person's standing consent, within its fee cap.

**In what order** (the first that can serve in time is offered first; the others are listed with their prices and waits):

| # | Offer | Shown when | Wait | Cost to the member | Available from |
|---|---|---|---|---|---|
| 1 | **Bigger channel at renewal** (3.3 (a)) | Always, if a renewal window falls before the room is expected to run out | Until the window | The room price or move fee; no chain fee | Renewal (4b) |
| 2 | **Buy from the shared stock** (3.5) | The member is in a shared leaf with unsold stock | Seconds, if the partner wakes | The sale price | Shared leaves (6b) |
| 3 | **Spend, move or swap out** (3.2) | The member has a balance it can move: to another of its factories, or out to its own coin | Seconds (move); a confirmation (swap) | Routing or internal fee; a swap fee and chain fee | Payments; an outside swap |
| 4 | **JIT channel** (3.4) | 1 and 2 cannot serve before the room runs out, or 2 failed (partner asleep) | About 3 blocks | The JIT price, quoted first, with the chain fee in it | The JIT slice |
| 5 | **A second factory** (3.3 (b)) | The member's need lasts beyond one renewal (it used JIT last month too) | Until that factory starts | Join fee | 9b |
| — | **Bigger at join** (3.1) | At join only, as a per-member choice | — | The room price | Per lobby now; per member with 6a's spec |
| — | Up a level (3.6) | Never shown: the host does it inside a sale, as offer 2 | — | As 2 | Conditional |
| — | Splice (3.7) | Not offered in 1.0 | — | — | After 1.0 |

**Before shared leaves exist**, the order is 1, 3, 4, 5. JIT is shown with its price and its wait, never as the default button. It appears only when renewal is too far off.

**What the wallet shows** (the owner: JIT is "exhibited in the wallet"):
- Every channel, labelled "In factory" or "On-chain channel (JIT)".
- The JIT channel's end date and its renewal step ("moved into your factory channel at renewal").
- Total receiving room across all channels.

---

## 7. Where each sits in the order (decided 2026-12-17)

The owner's order: payments → safe exits → renewal → **receiving room: JIT, then shared leaves** → the rest. Slice names are plan draft 5's, as the roadmap uses them (not in force past Slice 3).

| Step | What comes | Ways enabled |
|---|---|---|
| Payments (Slice 2, then 5 for the wider network) | In-host and wider payments | **1** per lobby (already); **2** spend; **2** swap via an outside service (OD-11) |
| Safe exits (Slice 3, 4b's exits) | Forcing, notices, leaving | — (a JIT channel later reuses the exit and forcing engine) |
| Renewal (4a, 4b; 9a, 9b) | Rotation with carried balances; many factories | **3a** bigger at renewal; **3b** a second factory |
| **Receiving room, part 1: the JIT slice** (decided; proposed name "Slice J", after 4b, before 6a) | Stand-alone channel, guard, exit, tower, backup; drain and close at renewal; local multipath; the ceiling's counter; the wallet's offers | **4** |
| **Receiving room, part 2: shared leaves and sales** (6a, 6b) | K > 1, the stock, sales; grouping by hours; paying the waking partner | **5** (the normal way); **1** per member (6a's spec decides G6) |
| Conditional, after 6b (F7) | One timed layer | **6** |
| After 1.0 | Splicing an on-chain channel; a host-run swap (assisted closure) | **7** (on chain only); **2** host-run |
| Never in 1.0 | Splicing inside a factory | — |

**The delay JIT first causes** [I]:
- **Its size.** Shared leaves (6a) start after the JIT slice: about 30 to 45 builder-days later than with JIT left out of the order. With one builder at five days a week, about 6 to 9 weeks.
- **What runs in parallel.** 6a's spec (`spec/sale.md`, gate (c), OD-40) can be written during the JIT slice. The delay then falls on 6a's code only.
- **What it buys.** A fast answer in the solo stage, and the fallback 6b needs. Local multipath, which 6a would otherwise bring, is built once, earlier.
- **MT-71.** It moves from 6a to the JIT slice (D-liqplan-10).

---

## 8. Decisions, tagged

- `[OPTIONS] D-liqplan-1 Where the JIT channel sits — owner's decision, 2026-12-17: "build jit first but keep it a rare fallback ... with shared leaf balances replacing it"; designer: the fallback for every failed in-factory purchase (1143/7:16; 1242/2:763-783) — options: (a) after renewal, before shared leaves; (b) with shared leaves (6b), as their fallback only; (c) after shared leaves — choice: (a), the owner's order choice; its cost is 30 to 45 builder-days in front of 6a's code (6a's spec can run alongside) and MT-71's local multipath moved earlier — revisit if the owner reorders.`
- `[OPTIONS] D-liqplan-2 Credit in a JIT channel before its funding is buried — designer: silent (LSPS2 leaves zero-conf trust to the client) — options: (a) no credit before burial at the member's depth, as C11; (b) zero-conf up to a cap such as UNPROTECTED_MAX, shown as trust (an owner's money choice); (c) zero-conf without a cap — choice: (a), fail closed: until burial the host can double-spend its own coins and wipe the channel — revisit if members find the wait of about 3 blocks unacceptable and the owner accepts a stated trust cap.`
- `[DEVIATION] D-liqplan-3 The JIT channel's end date pays the member — designer: 1143/9:7 a "CLTV branch for the LSP" (the old default); 1242/2:767-773 a timeout equal to the current SuperScalar's, as "an nLockTime'd transaction" — options: (a) a pre-signed payout at E_jit paying the member the capacity (the inversion, 1143/26; as design 2); (b) a host-alone CLTV branch; (c) no end date — choice: (a): it matches design 2 and 1143/26, keeps the host's incentive to drain and close, and needs no wallet coin from the member; (b) lets a host keep a coinless member's balance stuck after E; (c) loses the consolidation the designer wants — revisit if hosts find the stake (the whole capacity per undrained JIT channel) too high to offer JIT at all.`
- `[OPTIONS] D-liqplan-4 The JIT price — owner's money choice — designer: a fixed quoted price with the LSP carrying the fee risk (1242/2:774-777), or LSPS2's min_fee_msat plus proportional (1242/2:541-546) — options: (a) a fixed price per request; (b) on-chain cost at a planning rate plus a proportional part; (c) the live on-chain cost plus a margin — proposal for the owner: (b), illustrated as 2,650 sat (265 vB at 10 sat/vB) plus 500 sat and 1% of the room, taken from the first receipts (02 C-7 (a)), and never below the shared stage's sale price, so JIT stays the fallback — revisit with the owner's fee decisions (register rows 7, 160; F11).`
- `[UNCLEAR] D-liqplan-5 Overloading every channel at the start — owner's money choice (host capital) — designer: asked on the podcast, "that certainly can be done", while answering the second half of a two-part question; 1242/2: room is capital, must be paid for, no fractional reserve — options: (a) bigger channels by default; (b) bigger channels as a priced per-member choice; (c) per lobby only (today) — proposal: (b) when per-member capacities come (6a's spec, roadmap G6), (c) until then: (a) doubles the host's capital per member (201,776 against 101,776) for room most members never use — revisit if the owner wants (b) earlier as the cheapest first answer, or if the designer states a view.`
- `[OPTIONS] D-liqplan-6 Grouping neighbours by active hours — designer: bin clients by the hours they are online and group them in the same and adjacent leaves (1242/1:947; 1143/1:430-436) — options: (a) the host groups from observed connection hours; (b) the member declares its hours; (c) no grouping — choice: (a) in 6a's spec: the host sees the hours anyway, the member's safety does not depend on placement, and a sockpuppet partner can only refuse, at the host's own cost (a JIT channel at the quoted price, counted against its ceiling) — revisit if hosts are seen to pair members with partners who never sign.`
- `[OPTIONS] D-liqplan-7 Paying the partner who wakes — owner's money choice for the share — designer: "some small fraction of the price" or "a small amount of free inbound liquidity" (1143/1:424-426; 1143/16:85) — options: (a) a share of the price over Lightning; (b) a helper channel in the sale step; (c) nothing — choice: (a) by default (no new channel, key, exit step or coverage case for the partner); (b) kept as the designer's option; the share illustrated as 10% — revisit if partners' wake rates stay low with (a).`
- `[OPTIONS] D-liqplan-8 Going up a level — designer: move up the tree waking more clients, else fall back to JIT (1143/1:267; 1143/7:16); remove state transactions beyond a few layers (1242/1) — options: (a) none, JIT at once when the leaf's stock is empty; (b) the one timed layer of 03 TLV-1 (the wide leaf's other members); (c) more layers — choice: (b) only if 03's condition holds, else (a); never (c): at p = 0.8 the other 7 of 8 members are all online only 21% of the time, and every layer adds up to 432 blocks to every exit — revisit with 03's signet data.`
- `[OPTIONS] D-liqplan-9 A second request in the same life — the count is an owner's money choice (a host term) — designer: splice into the existing on-chain channel (1242/2:779-781) — options: (a) a second JIT channel, up to a host-term count; (b) a splice of the first; (c) wait for renewal — choice: (a) in the JIT slice, splicing after 1.0: a splice protocol keeps two channel states live and is a large SAFE piece for a rare case — revisit if signet shows many members needing two or more JIT channels in one life.`
- `[OPTIONS] D-liqplan-10 Local multipath arrives with JIT — MT-71 lifts at 6a; the designer: "the LSP and client now have to implement local multipath" (1242/1:795) — options: (a) build it in the JIT slice; (b) cap invoices at the larger channel's room until 6a — choice: (a), with (b) as the rule until the JIT slice lands; MT-71's row is updated by the job that owns MILESTONE-TEMPORARY when the slice is placed — revisit if the owner moves the JIT slice.`
- `[OPTIONS] D-liqplan-11 The comparison's assumptions — owner's money choices — options: the top-up size X, the price of capital (5% a year used), the share of members needing room mid-life (q), partner uptime (p), churn and forced exits — choice: none decided; sections 4 and 5 show the ranges, the break-even from 0.05 to 93 sat/vB, and the calculator takes any value — revisit with signet data on q, p and forced exits, and the owner's price of capital.`
- `[OPTIONS] D-liqplan-12 How a JIT channel ends at renewal (review rev296a M5) — designer: "consolidate both channels into a single channel inside the next ... mechanism" (1143/9:7), mechanism unspecified; his own warning against a shared transaction that one party can invalidate (1143/16:184-201) — options: (a) fold the JIT outpoint into the rung's rotation transaction (draft 1); (b) drain over Lightning into the new factory channel, then a cooperative close in its own transaction; (c) fold, and on a spent JIT input re-sign the rotation without it — choice: (b): no shared transaction ever depends on an outpoint two parties can spend alone, so a spoiled close harms only that channel; it costs 53 vB more per use (265 against 212); (c) costs every member of the rung another signing round on each conflict — revisit if a covenant or a pre-signed exclusion path makes (a) safe, or if JIT turns out common enough that the 53 vB matter.`
- `[OPTIONS] D-liqplan-13 The JIT ceiling — owner's choice of the thresholds — options: (a) a watched share, 5% of a host's members in 30 days, with planner action above 5% and a review above 10% for two months; (b) a hard cap that refuses JIT; (c) no ceiling — proposal: (a): 5% keeps a 64-member factory member's chain space below a plain channel's (parity at 5.8%), and a member short of room is never refused, only steered to renewal and the shared stock — revisit with signet data, or if the owner wants a hard cap.`

---

## 9. Roadmap text

`docs/ROADMAP-1.0.md` belongs to job roadmap. The exact text proposed for it is in this pull request's description, not in this file, so the two jobs do not conflict.

## 10. Not checked

- The Optech podcast is quoted from a transcript (no line numbers).
- Swap-out sizes (265 vB), the commitment (224 vB) and sweep (111 vB) sizes are typical, not measured [I].
- The JIT funding size assumes one host input [I]; more inputs add about 58 vB each.
- Churn (5%), forced exits (0 to 2%) and a plain channel's 12-month life are assumptions [I].
- The tower's handling of a stand-alone channel needing no new blob kind is an inference to confirm in the JIT slice's spec (JIT-OP-2) [I].
