# 13. Receiving room: every way to get more, compared

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Design proposal, draft 1, 2026-12-17 (job liqplan). Docs only; not in force. **SAFE lane** (it plans money-moving features and tags money choices, though it changes no spec rule). For review before any spec or code. It adds to `02-liquidity-sales.md`, `03-timed-levels.md`, `04-rotation-laddering.md`, `12-many-factories.md`, `docs/MULTI-FACTORY.md` and `docs/design-2026-12/SPARE-LIQUIDITY.md`. It replaces none of them. Where it differs from a specification, the specification wins.

**The owner (2026-12-17):** "get jit and all other liquidity management schemes on the roadmap or design docs for those distant steps after the solo leaf factories are done". The order is decided: payments, safe exits, renewal, then shared leaves and liquidity sales. 1.0 is still the whole of SuperScalar. Money choices here are **tagged for the owner, not decided**.

**Marks.** **[S]** the designer's own words, cited as topic/post:line of the raw post (`https://delvingbitcoin.org/raw/<topic>`, fetched 2026-12-17; line n counted from the post's own header, as `SPARE-LIQUIDITY.md` does), or as the Optech podcast of 2024-10-31 by its transcript heading. **[V]** checked against our own documents. **[C]** computed by `docs/full-scope/receiving_room_calc.py` (standard library only; run it to check every figure). **[I]** our inference or an assumption. **[P]** a proposal. Decisions use the project's form with IDs `D-liqplan-<n>`.

---

## In plain English (one page)

A member's **receiving room** is how much more it can be paid before its channel is full. The designer calls it the **account limit**: "how much you can ***receive*** until you have to spend it (or increase your account limit)" [S 1242/2:134-137]. When room runs out, a payment to the member fails. There are seven ways to get more:

1. **A bigger channel from the start.** Simple and safe, but the host locks the extra money for the whole month whether it is used or not, so it costs about twice the capital per member. Good for a member who knows it will need it and pays for it.
2. **Spend, or swap out.** Every satoshi the member pays away frees a satoshi of room. Swapping to an on-chain coin frees room too, for a swap fee and an on-chain fee. No new machinery beyond payments.
3. **A bigger channel at renewal, or a second factory.** At the next monthly renewal the member asks for a larger channel. No extra on-chain cost at all; the catch is waiting until the renewal day. Joining a second factory adds a second channel the same way.
4. **An on-chain channel from the host, opened when needed (a "JIT" channel).** The host opens an ordinary channel to the member from its own coins. Room arrives in about half an hour (once the opening is confirmed). It costs one on-chain transaction to open and a little more to fold it into the next factory: about 21 sat at 0.1 sat/vB, 2,120 sat at 10 sat/vB, 10,600 sat at 50 sat/vB. The designer's universal fallback: whenever anything else fails, the host opens one of these.
5. **Buy from a shared leaf's stock.** Two (or more) members share a leaf and a pot of the host's money. One buys room from the pot in seconds, with no on-chain transaction, but only if the leaf partner's wallet is online to co-sign. Grouping partners by the hours they are online, and paying the partner who wakes, make that more likely.
6. **Go up a level.** If the pot is empty, the host could take money from a neighbouring leaf, but only by waking every member under the shared level and only if the tree has a replaceable ("timed") level. Each timed level makes every exit and every incoming payment's timelock up to about 3 days longer. Gazpacho allows at most one such level, and only conditionally.
7. **Splice.** Adding money into an existing channel. Inside a factory the designer calls it unsafe: a host posing as another member can undo the splice. On an already-confirmed on-chain channel it is safe, but complex; after 1.0.

**The honest answer to "is a solo factory with renewal and JIT good enough?"** Yes, for most hosts at today's fees. A member who can wait for renewal day costs the host nothing extra. For one who cannot, a JIT channel costs the host about 212 vB of chain space. At 1 sat/vB, that is 212 sat; at 10 sat/vB, 2,120 sat, about two sale prices. Shared leaves only clearly win when three things hold together: fees are high, many members run out of room between renewals, and partners are online together. Our model puts the break-even at about **3.5 sat/vB** (one member in four runs short, partners online 80% of the time). With partners online half the time it is **6.8 sat/vB**; at 0.1 sat/vB, shared leaves never pay. The member count (8, 23 or 64) changes the totals, not the answer. Shared leaves always lock **more** host capital than solo leaves with JIT (about 158,000 against 127,000 sat per member in that model). Their gains are fewer on-chain transactions, room in seconds instead of about half an hour, and no trust in an unconfirmed opening. Section 5 has the full figures.

**Where they go** (section 6). 1 and 2 are available as soon as payments are; 3 comes with renewal; **4 (JIT) right after renewal and before shared leaves**, because folding a JIT channel away needs renewal and because shared leaves need JIT as their fallback; 5 is shared leaves and sales; 6 is conditional after sales; 7 is out inside a factory, and after 1.0 for on-chain channels.

---

## 1. The seven ways in one table

Amounts: `channel_sat` 100,000, extra room X = 100,000, R = 0.1 sat/vB pre-signed, the market rate r at 0.1 / 1 / 10 / 50 sat/vB [C]. "Capital" is what the host locks in addition to a solo factory's 101,776 sat per member (64 members; 101,724 at 8, 101,786 at 23 [C]).

| Way | Room arrives | On chain, when | Chain fee at 0.1 / 1 / 10 / 50 sat/vB | Host capital extra | Who must be awake | If they are not | Safety risk | Needs first | Order |
|---|---|---|---|---|---|---|---|---|---|
| **1. Bigger at join** | At join | Nothing extra (a larger output in the same funding) | 0 / 0 / 0 / 0 | **+X per member, for the whole life**, used or not (201,776 per member at 64) | Member at join (as today) | — | None new; the host's stake at E grows with the capacity (design 2 pays it) | Per-member capacities (`spec/terms.md` open point 6), or one lobby per size | Now per lobby; per member with 6a's spec |
| **2. Spend or swap out** | When the payment settles | Spend: nothing. Swap-out: the provider's lock-up and the member's claim, about 265 vB [I] | Spend 0. Swap 27 / 265 / 2,650 / 13,250, plus the provider's fee, paid by the member | 0 | Member and host (and the swap service) | No payment; room unchanged; nothing lost | Swap: the standard HTLC swap's timeouts, on the member | Payments (Slice 2), the wider network (06, Slice 5), an outside swap (OD-11) | With payments |
| **3a. Bigger at renewal** | On the next renewal day | Nothing extra (a larger output in the rotation transaction) | 0 / 0 / 0 / 0 | +extra, only for those who asked, from the next rung | Member in one renewal window; host | Left behind: paid at E (design 2); room not raised | As rotation (04) | Renewal (4a, 4b); per-member capacities | With renewal |
| **3b. A second factory** | At that factory's start | Its share of a funding transaction, about 210/n vB | about 0.4 / 3 / 33 / 164 at 64 members [C] | One more channel's capacity | Member at the other lobby | No second channel | Two end dates to watch; payments above one channel's room need multipath | 9a, 9b (`12-many-factories.md`); payer-side or local multipath | With renewal (9b) |
| **4. JIT channel** | When the opening is buried (3 blocks, about 30 min) [P] | Open 154 vB now; fold 58 vB at the next renewal (212 vB) | **22 / 212 / 2,120 / 10,600** (308 vB, 31 / 308 / 3,080 / 15,400, if closed instead of folded) | +X for the buyer only, from the open to the fold | Host and buyer at the open; buyer at the fold | No JIT, the request waits; at the fold: the JIT channel runs to its end date, then its payout | Zero-conf double-spend if credited early (so: no credit before burial); a new channel kind to back up and watch | Payments and exits for a stand-alone channel; renewal (the fold); local multipath | **After renewal, before shared leaves** [P] |
| **5. Shared leaf stock** | Seconds | Nothing now. +167 vB on the buyer's own exit path per sale | Now 0. Only if the buyer exits alone: 0 / 0 / 2,763 / 13,883 per sale step [C] | The stock: X/K per member for the whole life (+50,000 at K = 2), sold or not | Buyer, **every other leaf member**, host | The designer's fallback: a JIT channel | Coverage (gate (c)), longer exits per sale, a host sockpuppet as partner can refuse (not steal) | 6a, 6b, gate (c), OD-40; waking (08) for phones | Shared leaves and sales |
| **6. Up a level** | Seconds to minutes | Nothing now. One more state transaction on every exit path below | Now 0. Up to 432 more blocks on every exit and every incoming timelock | Moves existing stock; none new | Every member under the timed level (4 in the designer's 2-by-2 wide leaf) | JIT fallback | Old states needing a poison; gate (b) | `03-timed-levels.md` (one timed layer), after 6b | Conditional, after sales |
| **7. Splice** | Inside a factory: never. On-chain channel: when the splice is buried | On-chain channel: about 212 vB | 22 / 212 / 2,115 / 10,575 | +X for the buyer | Host and member | No splice | **Inside a factory: unsafe** (the designer); on chain: safe once confirmed | A splice protocol; JIT channels | Inside: out of 1.0 (D-roadmap-6). On-chain: after 1.0 |

---

## 2. What the designer says, and what he does not

### 2.1 His words [S]

| Topic | Quote | Where |
|---|---|---|
| The account limit | "the account limit is really just the total channel capacity of all channels between LSP and client, minus the channel reserve requirement imposed by the client on the LSP" | 1242/2:138-142 |
| Room is capital | "the LSP needs to provide, upfront, some funds of its own, before it can cater to the needs of large users" | 1242/2:177-178 |
| It must be shown | "it is infeasible to ***not*** expose the account limit concept to end-users; a higher account balance is a larger risk on the LSP and must be paid for" | 1242/2:207-211 |
| No fractional reserve | "the LSP cannot have "fractional reserve" of the account limit" | 1242/2:226-228 |
| Leaf first | "The LSP can wake up `B` --- and only `B` ... in order to update the leaf node" | 1143/1:261 |
| Partner offline | "if `B` cannot come online, the LSP does have to fall back to alternate methods, such as onchain. This can lead to onchain fees needing to be paid, which the LSP would pass on to `A`." | 1143/1:263 |
| Going up | "the LSP can move up the tree to the next higher state transaction, waking up more clients ... but does not necessarily require that *all* clients are online" | 1143/1:267 |
| JIT, what it is | "the LSP takes *other* LSP-single-sig funds outside of the mechanism and then adds a JIT channel to the client" | 1143/7:3 |
| JIT, the rule | "if the client leaf partner is offline, the LSP just falls back to opening an onchain JIT channel"; also when `C` or `D` are offline after going up | 1143/7:17 |
| The bet | "at most 2 channels per client: one inside this mechanism, and one onchain ... (1 + FRACTION x N where the LSP bets that FRACTION < 100%)" | 1143/9:7 |
| JIT end date | "The onchain channel itself can be infected with a `CLTV` branch for the LSP so that after the period, the client has to move to a new factory and consolidate both channels into a single channel" | 1143/9:9 |
| JIT end date (later) | "fund an onchain channel with the client, with a timeout equal to the timeout of the current SuperScalar the client is on. (the timeout on the onchain channel can be implemented as an `nLockTime`d transaction that can spend the funding transaction output)" | 1242/2:767-773 |
| Who carries the risk | "The LSP takes on this risk (i.e. the price it quoted remains the same, thus, the LSP has to factor in the risk that other client apps do not come online fast enough)" | 1242/2:774-777 |
| Splice the on-chain channel | "If the LSP has already opened an onchain channel, and the other clients do not respond fast enough ... then the LSP can splice into the existing channel. Basically, onchain is used as a fallback in case of coordination problems" | 1242/2:779-783 |
| Fixed prices | "The cost of purchasing the inbound liquidity can be made fixed via the use of onchain feerate futures" | 1242/2:164-165 (with 99) |
| JIT at onboarding | "the client uses a JIT channel flow, such as [LSPS2] ... the app presents this as being unable to increase the account limit until after the app moves the user funds from the onchain JIT channel to a SuperScalar" | 1242/2:541-554 |
| On-chain room costs more | "the cost of adding new inbound liquidity in an onchain channel is higher" | 1242/2:548-549 |
| Automatic upgrades | "The app may provide an option that authorizes it to automatically upgrade account limit when the account limit is being approached" | 1242/2:745-747 (section "Upgrade Account Limit Flow") |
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
| Why try off-chain first | "nobody can control the onchain feerates easily ... it's easier for us if our first step is to try to do this offchain, and if that fails, then we fall back to onchain" | Podcast 2024-10-31, same answer |
| Overloading at the start | Asked "why can't the LSP just overload the individual channels with liquidity at the start?" together with a second question, he answered "Yeah, that certainly can be done. So the question is, are we going to wait for a bunch of LSPs to make that happen" | Podcast 2024-10-31, "What about overloading channels with liquidity from the start?" |

### 2.2 What he does not say [I]

- **Whether overloading every channel at the start is wise.** His podcast answer goes straight to the second part of a two-part question (many LSPs opening trees every block). His position on capital is in 1242/2 instead: room is capital, it must be paid for, and it cannot be fractionally reserved. Our reading: overloading is allowed, priced and opt-in. It is not the default (D-liqplan-5).
- **How a JIT channel is backed up, watched, or credited before confirmation.** LSPS2 (which he cites) leaves zero-conf trust to the client; Gazpacho's rules decide it (section 3.4).
- **Whether the JIT end date favours the host or the member.** 1143/9 gives the host a `CLTV` branch, which is the old default. 1242/2 (written after the inversion, 1143/26) only says "an `nLockTime`d transaction". Section 3.4 takes the inversion's side (D-liqplan-3).
- **Numbers.** No prices, rates, uptimes or break-even points. Every number in section 5 is ours.

---

## 3. Each way in detail

### 3.1 A bigger channel at join

**What.** The member's channel is created larger than it needs today. Under spare rule 1 the host funds each member's subtree bottom-up (`spec/terms.md` 4.2a), so +X of room is +X of funding [C: 101,776 → 201,776 per member at 64 members].

**Costs.** No transaction and no vbyte more. The host locks X for the whole life, sold or not; at a 5% a year price of capital [I] that is about 417 sat per member-month for X = 100,000 [C]. Exits are unchanged in size. Under design 2 the payout at E pays the member its capacity, so the host's stake against abandoning it is larger. That is safer for the member, and dearer for a host that abandons it.

**Today.** `channel_sat` is one lobby term, so a host can only offer lobbies of different sizes. Per-member capacities are `spec/terms.md` open point 6, "not scheduled" (`SPARE-LIQUIDITY.md` 8). The roadmap proposes deciding them in 6a's spec (its G6).

**Order.** Per lobby: available now. Per member: with 6a's spec, or earlier if the owner wants it as the cheap first answer (D-liqplan-5).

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

The designer's fallback for every other way (1143/7:17; 1242/2:763-783). Nothing of it exists in Gazpacho today.

**When it is opened.**
1. **The member asks** ("upgrade account limit"), by hand or by a standing rule that fires when room falls below a threshold [S 1242/2:745-747]. With shared leaves, the host first tries a sale (3.5), and opens a JIT channel when the partner does not answer within `WAKE_WAIT` (`08-phone-wake.md` 5.4).
2. **Not on an incoming payment by default.** LSPS2's payment-triggered open needs zero-conf credit (below), or a held HTLC for about 30 minutes while the opening is buried. Both are worse than asking ahead. The standing rule exists so that the member asks before the room is gone.

**What is on chain, and who signs.**

| Transaction | Inputs | Outputs | Signers | Fee |
|---|---|---|---|---|
| **JIT funding** | The host's own coins (the designer's "LSP-single-sig funds") | The channel output, X + P(R), a key-path-only P2TR MuSig2 aggregate of the host's and the member's fresh channel keys; the host's change | The host alone, broadcast only after it holds the member's signature on the host's commitment 0 and the signed payout at E | The host's, at the market rate: 154 vB |
| **Commitments** | The channel output | As `spec/channel.md` | Host and member, by the channel engine | As `spec/channel.md` |
| **Payout at E_jit** | The channel output, key path | The member's payout script: the capacity X; P2A | Host and member, at the open, before the funding is broadcast | From P(R), prepaid by the host (as `spec/exit.md` 5.9) |
| **The fold** | The channel output, as one more input of the member's rotation (close-and-fund) transaction | The new factory's funding output carries the JIT balance into the member's new, larger channel | Host and member, inside the rotation's tier 2 (`spec/close.md` 1.1) | The host's: about 58 vB more in that transaction |

**Keys.** A fresh hardened channel key per JIT channel, as 02 does for a sale channel. `spec/channel.md` CN-3a forbids one key pair across two outputs.

**Trust and zero-conf.** Until the funding is buried, the host can double-spend its own coins and wipe the channel. Whatever the member was credited in it is then lost. **Proposal: no credit before burial at the member's depth**, the same rule as C11 for a factory (`spec/safety-rule.md`). Room then arrives after about 3 blocks (D-liqplan-2). A zero-conf mode, crediting up to a cap such as `UNPROTECTED_MAX`, is an owner's money choice for later, shown to the person as trust in the host. The member signs nothing that spends any other coin of its own, so the worst case of a failed JIT is the amount credited in it.

**Its end date.** E_jit = the end date E of the factory the member is in when the JIT channel opens, as the designer's later text says ("a timeout equal to the timeout of the current SuperScalar") [S 1242/2:767-771]. At E_jit the pre-signed payout pays the member the channel's **capacity**: the inversion of the timeout default [S 1143/26], as design 2 does for factory channels. The host must therefore fold, close or force-close the channel before E_jit, or lose its side. That rules out the host-favouring `CLTV` branch of 1143/9 (D-liqplan-3). A JIT channel opened in the dying period takes the next rung's E.

**Who pays what.** The host funds X and pays the opening and the fold at the market rate. The member pays a price quoted beforehand. The designer's model is a fixed price, with the LSP carrying the fee risk [S 1242/2:774-777], or LSPS2's `min_fee_msat` plus `proportional` for an express open [S 1242/2:541-546]. **Owner's money choice** (D-liqplan-4); for illustration only, a floor of the on-chain cost at a planning rate of 10 sat/vB (2,120 sat) plus 02's sale price (500 sat + 1% of the room) [I]. The price is collected as 02 C-7 (a): from the first receipts in the new channel, so the member never pays for room it did not get.

| r (sat/vB) | Open (154 vB) | Fold (58 vB) | Total to the host | If closed instead of folded (308 vB) |
|---|---|---|---|---|
| 0.1 | 16 | 6 | **22** | 31 |
| 1 | 154 | 58 | **212** | 308 |
| 10 | 1,540 | 580 | **2,120** | 3,080 |
| 50 | 7,700 | 2,900 | **10,600** | 15,400 |

[C; the open and fold rounded up separately in this table, so the total row is the sum of the rounded parts; the calculator's 212 vB rounds once]

**Who must be awake.** At the open: the host, and the member for the channel's opening exchange, the payout's signature and, under the no-zero-conf rule, until burial before using the room. At the fold: the member, in one renewal window, as it must be anyway. If the member misses every window, the JIT channel stays open to E_jit. The host then closes it cooperatively, force-closes it (its cost, as H6), or pays the capacity at E_jit.

**Backup and the tower.** A JIT channel is the first stand-alone channel Gazpacho would have, outside any tree.
- **Journal:** new record types for the JIT channel (funding outpoint, key index, E_jit, the signed payout), added to `gz_journal_type_known` (`spec/journal.md`).
- **Backup and restore:** the backup carries them, and restore finds the channel by its key index (`spec/exit.md` 3.4's gap scan, roadmap G5).
- **The tower:** it gets the usual penalty blobs per revoked commitment (`spec/watchtower.md`). No new blob kind is needed, since the commitment spends a confirmed outpoint rather than a tree path [I].
- **Two engines extended:** the funding guard (`core/funding`) follows the JIT funding to its depth, with the same `funding_reorganised` and `funding_double_spent` answers; the exit engine learns a channel whose path is just "the funding is already on chain".

**Folding into a factory** [S 1143/9:9: "consolidate both channels into a single channel inside the next ... mechanism"]. In the rotation round the member checks one more thing than 04's checks: its new channel's opening balance equals its factory balance plus its JIT balance, less the stated move fee, to the satoshi. Only then does it sign the input spending the JIT channel. A failed fold leaves the JIT channel as it was.

**Local multipath.** With a factory channel and a JIT channel to the same host, a payment bigger than either channel's room arrives in parts, one per channel, under one hash [S 1242/1:795]. The member releases the secret only when every part is committed and passes the channel checks: "every part or none" (MT-71's target, `docs/MILESTONE-TEMPORARY.md`). MT-71 now lifts at 6a; a JIT slice before 6a brings it forward (D-liqplan-10). Until then, the member's invoices are capped at the larger channel's room, as today's PW-17.

**A second request in the same life.** A second JIT channel (three channels, still one fold) or a splice into the first (3.7, after 1.0). Proposal: a second JIT channel, up to a host-term count (D-liqplan-9).

**Needs first.**
- Payments to the wider network (06, Slice 5), so a JIT channel is useful at all.
- The channel engine and the funding guard on a stand-alone funding.
- The exit engine and the tower for a stand-alone channel.
- Renewal with carried balances (4b), for the fold.
- Local multipath.

**Rough effort** [I]: about 30 to 45 builder-days: channel, guard and exit for a stand-alone channel, about 15; journal, backup and tower, about 6; the fold in the rotation round, about 6; local multipath, about 8; the host side (coin selection, pricing, the standing rule), about 5. SAFE lane, two reviews.

### 3.5 Buying from a shared leaf's stock

The design is `02-liquidity-sales.md`, with the stock described in `SPARE-LIQUIDITY.md`; here are only its place among the seven and the two additions the owner asked about.

**Costs.**
- **Now:** no transaction.
- **Each sale:** one chained step (167 vB, 210 vB with a helper channel) that is published only if the buyer exits alone. The buyer's bump then costs 0 / 0 / 2,763 / 13,883 sat at 0.1 / 1 / 10 / 50 sat/vB per step [C; same as `SPARE-LIQUIDITY.md` 3.3].
- **Capital:** the host locks the stock for the whole life, X/K per member if each leaf's stock is one sale of X: +50,000 per member at K = 2 [C].

**Awake.** The buyer, **every** other member of its leaf, and the host. With partners each online with probability p, a sale needs p^(K−1): 0.8 at K = 2, 0.51 at K = 4 for p = 0.8 [C]. That is the designer's reason for arity 2 [S 1242/1:955].

**Grouping neighbours by active hours** [S 1242/1:947; 1143/1:430-436] [P]:
- **How.** The host records, per member, the hours of the day it connected over the past weeks, a histogram of 24 bins it sees anyway. When it proposes a new factory (creation or rotation), it pairs members whose busiest hours overlap most and puts pairs with neighbouring hours in adjacent subtrees, so a later "up a level" (3.6) also finds them awake. The tree's placement order is part of the proposal the member checks (`docs/DESIGN.md` 7); nothing in the member's safety depends on the order.
- **Risk.** A host could pair a member with its own sockpuppet. Under 02's chaining (C-1, C-15) a sockpuppet can only refuse to sign, never take back sold room. Each refusal is then a JIT channel at the host's quoted price, so the host only harms its own margin.
- **Privacy.** Nothing new: the host already sees when members connect (`docs/THREAT-MODEL.md` 2.1). The member's wallet learns nothing about its partner beyond what a sale round shows.
- **Order.** In 6a's spec, where placement is set (roadmap G1). The data can be gathered from the first factory on.

**Paying the neighbour who wakes** [S 1143/1:424-426; 1143/16:85] [P]:
- **The options.** (a) A share of the sale price, paid to the partner over Lightning by the host when the step is signed. (b) The designer's free room: a helper channel in the same step (02 6.2's sale 2).
- **The proposal: (a) by default.** It adds no channel, no key, no exit step and no coverage case to the partner. (b) costs the partner a longer exit and the host 43 vB of step per helper.
- **The share is an owner's money choice** (D-liqplan-7); for illustration, 10% of the price [I].
- **When the partner never wakes:** nothing is paid, and the buyer gets a JIT channel.

**Order.** Shared leaves (6a) then sales (6b), after renewal, with gate (c).

### 3.6 Going up a level in a timed tree

**What.** When a leaf's stock is sold out, the host replaces a higher state transaction to move stock from a neighbour leaf, waking everyone under it [S 1143/1:267; 1242/1:969-970].

**In Gazpacho.** Every level is fixed (owner decision 9), so there is nothing to replace. `03-timed-levels.md` proposes at most one timed layer: the leaf state transaction over K > 1 sub-factories (TLV-1). That is the designer's 2-by-2 wide leaf: going up once means waking the leaf's 4 members, not the whole tree. Nothing above it ever moves; the designer allows removing state transactions "beyond a few layers away from the leaves" [S 1242/1, "Arity"].

**Costs.**
- **On chain at the time:** none.
- **On every member's exit:** one more state transaction on the path, and up to 432 more blocks of relative delay (about 3 days) on every exit and on every incoming payment's `min_final_cltv_delta` [V: 03 section 4].
- **The odds.** At p = 0.8 the chance that all 4 are online is 0.41; for 8 it would be 0.17 [C]. This is why the designer would "just fall back to onchain" for big groups.

**If they are not awake.** A JIT channel.

**Safety.** Old states need a poison, and a member above its coverage has under a day of safe absence (03). Gate (b) applies.

**Order.** Conditional, after 6b, only if signet shows sub-factories running out of stock between renewals (03 TLV-1, roadmap F7). Never more than that one layer (D-liqplan-8).

### 3.7 Splicing, and why the designer calls it unsafe inside a factory

**Inside a factory.** Suppose a splice of `A`'s channel spends `B & L` too, for instance because `B` was given free room or bought room first. If `B` is a sockpuppet of the host, "the LSP can trivially invalidate the splice transaction by simply spending from the `B & L` output, as it is actually in possession of both keys" [S 1143/16:184-185]. The host takes back sold room by spending an input the splice depends on. Hence "it is not safe to use internal splicing inside offchain mechanisms; we should use cut-through instead when transaction replacement is possible" and "Splicing in general is only safe if confirmed onchain" [S 1143/16:197-201]. Sales therefore open new channels (02; `docs/DESIGN.md` 7), and the roadmap proposes taking in-factory splicing out of 1.0 (D-roadmap-6). This document agrees and adds no exception.

**On an on-chain channel** (a JIT channel), a splice-in is a confirmed transaction: the channel output and a host coin in, the larger channel output and change out, about 212 vB (22 / 212 / 2,115 / 10,575 sat [C]). The designer uses it as the second fallback [S 1242/2:779-781]. It is safe once buried. It needs a splice protocol: two channel states kept live until the splice is buried, and the designer notes this shares code with the account-limit upgrade's two sets of state [S 1242/2:788-797]. That is a large SAFE piece for a second request in the same life that a second JIT channel also answers. **After 1.0** (D-liqplan-9).

---

## 4. Who pays, in one place

| Way | Pays the chain | Pays the price | Carries the fee risk |
|---|---|---|---|
| 1 Bigger at join | — | The member, as a room price or a larger fee (owner's choice) | — |
| 2 Spend / swap | The member (swap) | The member (swap fee) | The member |
| 3a Renewal | The host (shared rotation transaction, nothing extra) | The member (room price or move fee, F11) | The host |
| 3b Second factory | The host (that factory's funding) | The member (join fee, if any) | The host |
| 4 JIT | The host (open and fold) | The member, a price quoted beforehand | **The host** (the designer: the quoted price stays) |
| 5 Sale | Nobody now; the buyer if it exits alone | The member (02 C-7); a share to the waking partner [P] | The buyer, for its own exit |
| 6 Up a level | Nobody now; everyone below, in exit delay | As a sale | Every member below, in time |
| 7 Splice (on chain) | The host | The member | The host |

---

## 5. The two questions, with numbers

### 5.1 The model [I]

Per factory life (30 days):
- `channel_sat` 100,000.
- A fraction **q** of members need X = 100,000 more room before their next renewal and cannot wait.
- A leaf partner is online when asked with probability **p**.
- Shared leaves have K = 2 with a stock of X per leaf (one sale). At 23 members, 11 pairs and one solo leaf.
- Every unmet request becomes a JIT channel, opened and folded (212 vB).
- One rotation transaction per factory life (210 vB) in every option.
- The host's capital is priced at **5% a year**: an owner's money choice (D-liqplan-11), used only to compare.

Every figure is from `receiving_room_calc.py`.

Three simplifications favour shared leaves, so the break-even below is if anything too low:
- JIT capital is counted for the whole life, not from the day of the open. Counted from the open, half a life on average, the break-even at q = 0.25, p = 0.8 rises from 3.5 to about 4.5 sat/vB.
- A sale adds nothing to exits unless the buyer exits alone.
- Building the shared leaf costs nothing in the model. In fact it is about 68 builder-days (README 1) and gate (c).

### 5.2 The figures (q = 0.25, per factory-month)

| Members | Option | Host capital (per member) | JIT channels | Chain vB | Fees at 0.1 / 1 / 10 / 50 sat/vB | Capital at 5%/yr |
|---|---|---|---|---|---|---|
| 8 | Renewal only (members wait) | 813,790 (101,724) | 0 | 210 | 21 / 210 / 2,100 / 10,500 | 3,391 |
| 8 | All bigger at join | 1,613,790 (201,724) | 0 | 210 | 21 / 210 / 2,100 / 10,500 | 6,724 |
| 8 | **Solo + renewal + JIT** | 1,013,790 (126,724) | 2.00 | 634 | 63 / 634 / 6,340 / 31,700 | 4,224 |
| 8 | Shared K = 2, p = 0.5 | 1,317,351 (164,669) | 1.12 | 448 | 45 / 448 / 4,485 / 22,425 | 5,489 |
| 8 | **Shared K = 2, p = 0.8** | 1,264,851 (158,106) | 0.60 | 337 | 34 / 337 / 3,372 / 16,860 | 5,270 |
| 23 | Renewal only | 2,341,075 (101,786) | 0 | 210 | 21 / 210 / 2,100 / 10,500 | 9,754 |
| 23 | All bigger at join | 4,641,075 (201,786) | 0 | 210 | 21 / 210 / 2,100 / 10,500 | 19,338 |
| 23 | **Solo + renewal + JIT** | 2,916,075 (126,786) | 5.75 | 1,429 | 143 / 1,429 / 14,290 / 71,450 | 12,150 |
| 23 | Shared K = 2, p = 0.5 | 3,749,479 (163,021) | 3.34 | 919 | 92 / 919 / 9,189 / 45,944 | 15,623 |
| 23 | **Shared K = 2, p = 0.8** | 3,605,104 (156,744) | 1.90 | 613 | 61 / 613 / 6,128 / 30,640 | 15,021 |
| 64 | Renewal only | 6,513,634 (101,776) | 0 | 210 | 21 / 210 / 2,100 / 10,500 | 27,140 |
| 64 | All bigger at join | 12,913,634 (201,776) | 0 | 210 | 21 / 210 / 2,100 / 10,500 | 53,807 |
| 64 | **Solo + renewal + JIT** | 8,113,634 (126,776) | 16.00 | 3,602 | 360 / 3,602 / 36,020 / 180,100 | 33,807 |
| 64 | Shared K = 2, p = 0.5 | 10,538,082 (164,658) | 9.00 | 2,118 | 212 / 2,118 / 21,180 / 105,900 | 43,909 |
| 64 | **Shared K = 2, p = 0.8** | 10,118,082 (158,095) | 4.80 | 1,228 | 123 / 1,228 / 12,276 / 61,380 | 42,159 |

**Break-even rate** (shared leaves cheaper in fees plus capital above it) [C]:

| | p = 0.5 | p = 0.8 |
|---|---|---|
| q = 0.10 | 18.2 sat/vB | 10.7 sat/vB |
| q = 0.25 | 6.8 sat/vB | 3.5 sat/vB |
| q = 0.50 | 3.2 sat/vB | 1.2 sat/vB |

These are the same at 8, 23 and 64 members (to 0.1 sat/vB): both the fee saving and the capital difference grow in proportion to the member count.

### 5.3 When is a solo factory with renewal and JIT good enough?

**When any one of these holds:**
- **Fees are low.** At 0.1 sat/vB the JIT fallback costs 22 sat a time; at 1 sat/vB, 212. Shared leaves never pay back below about 1.2 sat/vB in any case modelled, and below 3.5 sat/vB in the central case.
- **Few members run short between renewals.** At q = 0.10 shared leaves need 10.7 sat/vB (p = 0.8) or 18.2 sat/vB (p = 0.5) to pay.
- **Members can wait for renewal day.** Then room costs nothing on chain at all, and no option beats it on capital: 101,776 per member against 158,095 shared.
- **Partners are rarely online together** (desktops, no phone waking yet; `08-phone-wake.md` puts desktops first). At p = 0.5 the break-even nearly doubles.

In sats, at 64 members, q = 0.25, 10 sat/vB: solo with JIT costs 36,020 in fees and 33,807 in capital (69,827 a factory-month, about 1,091 per member). Shared at p = 0.8 costs 12,276 and 42,159 (54,435; about 851 per member). The saving is 15,392 sat per factory-month, about 240 sat per member. At 1 sat/vB the order flips: solo 37,409, shared 43,387.

### 5.4 When is a shared leaf clearly better?

**When all of these hold:**
- the fee rate stays above about 4 to 7 sat/vB for long periods (the central break-even, with its sensitivity);
- a quarter or more of members need room mid-life;
- partners are online together most of the time, which is what grouping by hours and phone waking are for;
- the product needs room in seconds, or cannot ask members to trust a zero-conf opening or wait about 30 minutes.

At 50 sat/vB, 64 members, q = 0.25, p = 0.8, shared costs 103,539 a factory-month against 213,907 for solo with JIT: half, about 1,724 sat per member-month saved. Across the designer's 33 live rungs that is about 3.6 million sat a month for one host [C: 110,368 × 33].

**What shared leaves never win on: capital.** Against JIT, a stock is locked for the whole life, sold or not, while a JIT channel is locked only for the member who needed it. Shared leaves lock 158,000 per member against 127,000 at q = 0.25. They win on capital only against making every channel bigger (201,776 per member).

**What the comparison leaves out**, all of which count against shared leaves:
- every sale lengthens the buyer's exit (+2,763 sat at 10 sat/vB per step if it exits alone);
- coverage below capacity needs the member's own coin (02 6.3);
- gate (c), OD-40 and about 68 builder-days.

And one that counts for them: the designer's whole construction is built around them ("we always have this JIT channel mechanism as a fallback", podcast), and 1.0 is the whole of SuperScalar.

**Conclusion** [I]. Build the solo path completely first: renewal with a bigger channel at the next rung, then JIT as the fallback. That alone serves a host at today's fees. Then shared leaves, as the owner's order already has them, for high fees, many buyers and members who are online together. They are where SuperScalar's design points; the numbers say they are not urgent while fees are low.

---

## 6. Where each sits in the order

The owner's order: payments → safe exits → renewal → shared leaves and liquidity sales. Slice names are plan draft 5's, as the roadmap uses them (not in force past Slice 3).

| Step | What comes | Ways enabled |
|---|---|---|
| Payments (Slice 2, then 5 for the wider network) | In-host and wider payments | **1** per lobby (already); **2** spend; **2** swap via an outside service (OD-11) |
| Safe exits (Slice 3, 4b's exits) | Forcing, notices, leaving | — (a JIT channel later reuses the exit and forcing engine) |
| Renewal (4a, 4b; 9a, 9b) | Rotation with carried balances; many factories | **3a** bigger at renewal; **3b** a second factory |
| **JIT (new, proposed: "Slice J", after 4b, before 6a)** [P] | Stand-alone channel, guard, exit, tower, backup; the fold in rotation; local multipath | **4** |
| Shared leaves and sales (6a, 6b) | K > 1, the stock, sales; grouping by hours; paying the waking partner | **5**; **1** per member (6a's spec decides G6) |
| Conditional, after 6b (F7) | One timed layer | **6** |
| After 1.0 | Splicing an on-chain channel; a host-run swap (assisted closure) | **7** (on chain only); **2** host-run |
| Never in 1.0 | Splicing inside a factory | — |

**Why JIT before shared leaves** (D-liqplan-1). Three reasons:
- **It needs renewal.** The fold is a rotation input, so JIT needs 4b, and from there it needs nothing from 6a or 6b.
- **Shared leaves need it.** The designer's fallback for a sale whose partner is offline is a JIT channel (1143/7:17), so 6b without JIT has no fallback.
- **It is what the solo path is missing.** Section 5 shows solo plus renewal plus JIT is enough at today's fees.

The cost: local multipath moves earlier than MT-71's 6a.

---

## 7. Decisions, tagged

- `[OPTIONS] D-liqplan-1 Where the JIT channel sits — designer: the fallback for every failed in-factory purchase (1143/7:17; 1242/2:763-783); owner's order: payments, safe exits, renewal, then shared leaves and sales — options: (a) after renewal, before shared leaves; (b) with shared leaves (6b), as their fallback only; (c) after shared leaves — choice: (a): its fold needs 4b, 6b needs it as a fallback, and solo plus renewal plus JIT is enough at today's fees (section 5) — revisit if the owner prefers shared leaves first, or if fees stay at 0.1 sat/vB so long that JIT is rarely used.`
- `[OPTIONS] D-liqplan-2 Credit in a JIT channel before its funding is buried — designer: silent (LSPS2 leaves zero-conf trust to the client) — options: (a) no credit before burial at the member's depth, as C11; (b) zero-conf up to a cap such as UNPROTECTED_MAX, shown as trust; (c) zero-conf without a cap — choice: (a), fail closed: until burial the host can double-spend its own coins and wipe the channel; (b) is an owner's money choice for later — revisit if members find the wait of about 3 blocks unacceptable and the owner accepts a stated trust cap.`
- `[DEVIATION] D-liqplan-3 The JIT channel's end date pays the member — designer: 1143/9:9 a "CLTV branch for the LSP" (the old default); 1242/2:767-773 a timeout equal to the current SuperScalar's, as "an nLockTime'd transaction" — options: (a) a pre-signed payout at E_jit paying the member the capacity (the inversion, 1143/26; as design 2); (b) a host-alone CLTV branch; (c) no end date — choice: (a): it matches design 2 and 1143/26, keeps the host's incentive to fold or close, and needs no wallet coin from the member; (b) lets a host keep a coinless member's balance stuck after E; (c) loses the consolidation the designer wants — revisit if hosts find the stake (the whole capacity per unfolded JIT channel) too high to offer JIT at all.`
- `[OPTIONS] D-liqplan-4 The JIT price — owner's money choice — designer: a fixed quoted price with the LSP carrying the fee risk (1242/2:774-777), or LSPS2's min_fee_msat plus proportional (1242/2:541-546) — options: (a) a fixed price per request; (b) on-chain cost at a planning rate plus a proportional part; (c) the live on-chain cost plus a margin — proposal for the owner: (b), illustrated as 2,120 sat (212 vB at 10 sat/vB) plus 500 sat and 1% of the room, taken from the first receipts (02 C-7 (a)) — revisit with the owner's fee decisions (register rows 7, 160; F11).`
- `[UNCLEAR] D-liqplan-5 Overloading every channel at the start — designer: asked on the podcast, "that certainly can be done", while answering the second half of a two-part question; 1242/2: room is capital, must be paid for, no fractional reserve — options: (a) bigger channels by default; (b) bigger channels as a priced per-member choice; (c) per lobby only (today) — choice: (b) when per-member capacities come (6a's spec, roadmap G6), (c) until then: (a) doubles the host's capital per member (201,776 against 101,776) for room most members never use — revisit if the owner wants (b) earlier as the cheapest first answer, or if the designer states a view.`
- `[OPTIONS] D-liqplan-6 Grouping neighbours by active hours — designer: bin clients by the hours they are online and group them in the same and adjacent leaves (1242/1:947; 1143/1:430-436) — options: (a) the host groups from observed connection hours; (b) the member declares its hours; (c) no grouping — choice: (a) in 6a's spec: the host sees the hours anyway, the member's safety does not depend on placement, and a sockpuppet partner can only refuse, at the host's own cost (a JIT channel at the quoted price) — revisit if hosts are seen to pair members with partners who never sign.`
- `[OPTIONS] D-liqplan-7 Paying the partner who wakes — owner's money choice for the share — designer: "some small fraction of the price" or "a small amount of free inbound liquidity" (1143/1:424-426; 1143/16:85) — options: (a) a share of the price over Lightning; (b) a helper channel in the sale step; (c) nothing — choice: (a) by default (no new channel, key, exit step or coverage case for the partner); (b) kept as the designer's option; the share illustrated as 10% — revisit if partners' wake rates stay low with (a).`
- `[OPTIONS] D-liqplan-8 Going up a level — designer: move up the tree waking more clients, else fall back to JIT (1143/1:267; 1143/7:17); remove state transactions beyond a few layers (1242/1) — options: (a) none, JIT at once when the leaf's stock is empty; (b) the one timed layer of 03 TLV-1 (the wide leaf's 4 members); (c) more layers — choice: (b) only if 03's condition holds, else (a); never (c): at p = 0.8 all of 8 members are online only 17% of the time, and every layer adds up to 432 blocks to every exit — revisit with 03's signet data.`
- `[OPTIONS] D-liqplan-9 A second request in the same life — designer: splice into the existing on-chain channel (1242/2:779-781) — options: (a) a second JIT channel, up to a host-term count; (b) a splice of the first; (c) wait for renewal — choice: (a) in the JIT slice, splicing after 1.0: a splice protocol keeps two channel states live and is a large SAFE piece for a rare case — revisit if signet shows many members needing two or more JIT channels in one life.`
- `[OPTIONS] D-liqplan-10 Local multipath arrives with JIT — MT-71 lifts at 6a; the designer: "the LSP and client now have to implement local multipath" (1242/1:795) — options: (a) build it in the JIT slice; (b) cap invoices at the larger channel's room until 6a — choice: (a), with (b) as the rule until the JIT slice lands; MT-71's row is updated by the job that owns MILESTONE-TEMPORARY when the slice is placed — revisit if the JIT slice is moved after 6a.`
- `[OPTIONS] D-liqplan-11 The comparison's assumptions — owner's money choices — options: the price of capital (5% a year used), the share of members needing room mid-life (q), partner uptime (p) — choice: none decided; section 5 shows q in {0.10, 0.25, 0.50}, p in {0.5, 0.8}, and the calculator takes any value — revisit with signet data on q and p, and the owner's price of capital.`

---

## 8. Roadmap text

`docs/ROADMAP-1.0.md` belongs to job roadmap. The exact text proposed for it is in this pull request's description, not in this file, so the two jobs do not conflict.

## 9. Not checked

- The Optech podcast is quoted from a transcript (no line numbers).
- Swap-out sizes (265 vB) are typical, not measured [I].
- The JIT funding size assumes one host input [I]; more inputs add about 58 vB each.
- The tower's handling of a stand-alone channel needing no new blob kind is an inference to confirm in the JIT slice's spec [I].
