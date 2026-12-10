# 2. Liquidity sales: buying receiving room inside a factory

Design proposal, draft 1, 2026-12-10. Not in force. For review before any spec or code.

**Status in one paragraph.** Today a member's receiving room is fixed for the factory's life: one member per leaf (K = 1), one channel per member, and the leaf's spare liquidity (the designer's "LSP liquidity stock", L-stock) is never spent except by the host's own sweep after a forced exit (`spec/exit.md` 3.1). Selling room is the designer's whole reason for the stock output, and the path audit of 2026-12-07 (local notes) lists 14 pseudo-Spilman paths with no specification, two of them CRITICAL (PS-4, PS-6). This document designs sales on Gazpacho's advanceless trees: each sale is a **chained step** that spends the current stock into a new channel for the buyer plus the remaining stock, existing channels never move (owner decision 5), every new shared output gets its own payout at E in the same round (design 2), and **no poison or burn transaction exists**, because a chained step never replaces anything. It resolves PS-6 by construction and PS-4 with a forward-step duty for the wallet and the tower, a minimum delay on the stock's host path, and a no-credit rule until the tower holds the step. K = 1 sales come first. Shared stock (K > 1) follows, with "limited coverage" shown beside the balance.

---

## 1. What it is and why

A member's receiving room is the host's side of its channel: the host's money in the channel, which the host can push to the member as payments arrive. When a member has received almost up to its channel's capacity, it can receive no more until it spends. The designer's account model calls this the **account limit**. Buying room raises it.

A **sale** moves some of the host's spare liquidity in the member's leaf into a **new channel** between the host and the buyer, funded entirely by the host, so the buyer can receive that much more. The buyer pays a price. Nothing goes on chain at the time of the sale: the sale is a pre-signed transaction that hangs below the leaf, like the rest of the tree.

Who gains:
- **The member** gets more room without waiting for the next factory and without an on-chain channel open.
- **The host** earns the price and the routing fees on the extra payments, and keeps its capital working instead of idle in the stock.
- **Everyone else** in the factory is untouched: their channels and the tree above the leaf do not change.

Without sales, a member who outgrows its capacity must wait for the next rung of the ladder and pick a bigger channel there (feature 4), or receive nothing more. That is acceptable for small balances (it is today's 1.0.0 scope) but it is not the product the designer describes.

## 2. The designer's version

The designer's construction has changed across three posts. Gazpacho follows the latest, 1242/1, and keeps the earlier ones only where 1242/1 is silent.

**Why the stock exists** (Delving 1242/1, "Why Take The `L`?") [V]:
> "Thus, the only way for the LSP to provide actual inbound liquidity is to lock up funds in an `L`-only output, effectively the "sales stock" of liquidity."
>
> "The important part is that `B` would never participate in a scheme where it loses inbound liquidity."

**Wide leaves with pseudo-Spilman factories** (1242/1, "Pseudo-Spilman Factories At Leaves") [V]:
> "Instead of having leaf tree nodes that are Decker-Wattenhofer mechanisms, we instead have "wide" leaves (i.e. more than the arity of the tree), and have pseudo-Spilman factories in addition to client-LSP channels."
>
> "Generalizing, for arity of `k`, leaves would have `k^2` clients and `k` pseudo-Spilman channel factories with `k` clients each."
>
> "Then, when client `A` wants to buy inbound liquidity, and `B` is online and the sub-factory with `A` and `B` has available funds, the LSP can use the pseudo-Spilman factory to create a new channel with `A`"

**Chaining, not replacing** (1242/1, "Pseudo-Spilman Channel Factories") [V]:
> "For the pseudo-Spilman I present here, instead of *replacing* old state, the mechanism *chains* new state on top of old state. This has the disadvantage that unilateral exit cost is proportional to the number of updates."
>
> "So that publication of old state becomes safe, each new state must strictly depend on old state, so that publication of old state also implies the possibility of publishing new state (or in other words, new state requires old state anyway). The transaction output can only be spent exactly once, and the clients, including client `A` that knows itself to be real and that the rest of the world may or may not be The Matrix, can ensure the correct operation of the mechanism by simply not co-signing a spend."

And in 1143/16 ("Wide Leaves With Pseudo-Spilman Multiparty (N>2) Channel Factories") [V]:
> "the above scheme forces the LSP to only spend each of the liquidity stock UTXOs at most once, and protects against double-spending by clients simply refusing to sign for a transaction that spends an already-used liquidity stock UTXO. Even if the other participants are sockpuppets of `L`, as long as the buying participant is a signatory, it can ensure the correct operation of the scheme."

**A new channel, not a splice** (1143/16, "Against Internal Splicing") [V]:
> "Thus, it is not safe to use internal splicing inside offchain mechanisms; we should use cut-through instead when transaction replacement is possible (which is not true in this scheme; it is dependent on a parent node being able to perform replacement)."

**The inversion applies to every new output** (1242/1, "Inversion of Timeout Defaults and Old State Poisoning On Hosted Pseudo-Spilman") [V]:
> "One can consider the pseudo-Spilman channel factory as a dynamically extendable part of the timeout tree. Thus, when co-signing for the new transaction that spends from the channel factory, the clients and LSP also create an `nLockTime`d transaction that redistributes that output to the clients"
>
> "Similarly, the new channel can also have the same treatment."

**The poison is for replaced timed-layer states** (same section) [V]:
> "In addition, when the Decker-Wattenhofer state transaction is updated, the current old state tranaction will need to be poisoned, but in addition to the root pseudo-Spilman factory output being poisoned, the sub-factory and the new channel needs to be poisoned as well"

**The earlier burn** (1143/16) [V]: every client signs two spends of the stock, the state transaction and "a `nLockTime`d transaction, with timelock equal to the timeout of the tree, and with a single `OP_RETURN` output … its fee is effectively the entire value of the liquidity stock". 1143/13 proposed a revealed-secret `<secret> | L` stock script so that clients "can then retaliate by burning the `L` output to miner fees". Both predate the inversion (1143/26) and 1242/1.

**Limited coverage** (1242/1, "Old State Poisoning") [V]:
> "In general, the LSP cannot really present any proof that `A` is indeed a genuine client that is not a sockpuppet the LSP actually controls, so for maximum security for `B`, it should assume that `A` is a sockpuppet of the LSP `L`."
>
> "This concept can be presented to end-users as "deposit insurance"; the default case is "limited deposit insurance" (in the worst case, the client can only get back up to the poisoned protection limit), but if the client has substantial funds in the factory, it can pay to move some funds into a reserve fund and get "unlimited deposit insurance" that protects all their funds in the factory."

The UX notes (1242/2, "Upgrade Account Limit Flow") [V]: the upgrade "may take several minutes to an hour to finalize; the user can send and receive normally even while the account limit upgrade is ongoing"; if another client times out, "the LSP can instead fund an onchain channel with the client, with a timeout equal to the timeout of the current SuperScalar the client is on", and "The LSP takes on this risk (i.e. the price it quoted remains the same …)".

**Paying the helper** (1242/1, "Incentivizing Onlineness") [V]: "for simply participating, `B` can be paid some small fraction of the price … Alternatively, the LSP can simply offer a small amount of free inbound liquidity to `B`."

**Fallback when a partner is offline** (1143/7) [V]: "A simple heuristic is that if the client leaf partner is offline, the LSP just falls back to opening an onchain JIT channel."

**Where the designer is silent:** the price's atomicity against the signatures; the relative delay on the stock's `L & CSV` branch versus a buyer who holds the next step; how many steps a chain may have; what a restored client does with steps it lost.

**Evidence only.** superscalar.win describes "a pre-signed redistribution TX per stale leaf state", "co-signed at every state advance", splitting the stock equally among clients (its saved copy of 2026-12-06). Applied to chained steps that would be a misfire (PS-6, section 5). The imported upstream code poisons the stock behind a revealed secret, paying each member's factory key (`spec/exit.md` open point 36).

## 3. Where Gazpacho stands today

- **Owner decision 9 (2026-11-12):** trees are advanceless; no timed levels; "liquidity changes arrive with 1.1.0" (`docs/DESIGN.md` 7).
- **Owner decision 5:** in 1.1.0 "every sale spends only the spare liquidity and creates a new channel for the buyer; existing channels stay where they are" (`spec/safety-rule.md` 4.2). Shared leaves (K > 1) come with sales, under "limited coverage", the coverage fixed when the factory is built and shown beside the balance (`docs/DESIGN.md` 7). A member above its coverage keeps a small on-chain coin (`docs/KNOWLEDGE-BASE.md`).
- **The leaf today** (`spec/exit.md` 3.1): output 0 the channel (key path host + member, payout at E to the member), output 1 the spare liquidity (key path everyone in the leaf, payout at E to the leaf's member when it covers fee, anchor and 546 sat, and the host alone 144 blocks after the leaf transaction confirms). The leaf transaction has nSequence 1, no timed layer.
- **Reserved numbers:** sale messages 320 to 383 and round purpose 2 (`spec/PROTOCOL.md` 10), "`sale.md`; 1.1.0; Reserved". The withdrawn draft-2 "leaf change" must not be built from (`spec/signing-round.md` 14.1, `spec/safety-rule.md` 4.2).
- **Requirements already written** for whoever specifies sales (`spec/safety-rule.md` 4.2): the second-spend guard on the shared stock; "the stale-chain penalty must not fire on honest exits"; owed and exit value with several channels; the coverage figure and the coin a member above coverage needs.
- **Payments:** no multipath (`spec/payment.md` PM-2, decision S2-D8: "one channel per member per factory, `basic_mpp` not set"). Several channels per member breaks that assumption.
- **The tower** holds penalties only; blob kind 3 is reserved for the poison (`spec/watchtower.md`, WT-7).
- **The path audit of 2026-12-07** (local notes): PS-1 to PS-14 all N; PS-4 and PS-6 CRITICAL, with proposed rows.

## 4. Transactions and who signs each

Notation: leaf signers H (host) and members m₁…m_K of the leaf. S_k is the stock after k sales (S₀ is leaf output 1). P_k is the k-th sale step. C^m_j is the j-th channel of member m (C^m_0 is leaf output 0, or the m-th channel output of a K > 1 leaf). R is the factory's exit-fee rate (term 32, default 100 sat/kvB = 0.1 sat/vB). P(R) = ⌈R·125/1000⌉ + 240 is the payout reserve each channel output carries above its capacity (`spec/exit.md` 5.9).

| Transaction | Inputs | Outputs | Signers | Lock time, nSequence | Fee source |
|---|---|---|---|---|---|
| **Sale step P_{k+1}** | S_k, key path | C^b_{j+1} for buyer b (capacity c + P(R)); optional helper channels C^h for other online leaf members (the designer's incentive); S_{k+1}, the change stock, unless below the minimum stock; P2A 240 sat last | Every leaf signer (H and all K members), MuSig2 key path of S_k | Version 3 (TRUC); lock time 0; nSequence 1 | From S_k (the host's stock), at rate ≥ R, exact for its size |
| **Payout at E of C^b_{j+1}** | C^b_{j+1}, key path | b's `payout_script`: the output less fee and anchor (≥ c); P2A | H and b (the channel's two keys) | Version 3; lock time E; nSequence 1 | From the channel output's P(R) |
| **Payout at E of S_{k+1}** | S_{k+1}, key path | Each leaf member an equal share (remainder to fee), only if each share ≥ 546 sat after fee and anchor, as #508's spare payout (`spec/exit.md` 3.1); P2A | Every leaf signer | Version 3; lock time E; nSequence 1 | From S_{k+1} |
| **Commitment 0 of C^b_{j+1}** (both sides) | C^b_{j+1} | Host's commitment pays the host everything, buyer 0 (`spec/channel.md` 4.5) | H and b, by the channel engine's own nonce rules (`spec/safety-rule.md` 4.3) | As `spec/channel.md` | As `spec/channel.md` |
| **Host's stock sweep** | S_k, script path `<S_spare> OP_CSV OP_DROP <H> OP_CHECKSIG` | Host's wallet | H alone | Relative lock S_spare from S_k's confirmation | Host |
| **Helper payouts and commitments** | As the buyer's, for each helper channel | | H and that helper | | |

Not present, on purpose: **no poison, no burn, no redistribution transaction that spends a chain output before E.** Section 5 (PS-6) and section 10 explain why.

**Per-channel keys.** `spec/channel.md` CN-3a binds one key pair to the channel output and the leaf kickoff's output, and forbids signing any spend of any other outpoint under it. A second channel for the same member needs its own pair: the member derives a fresh hardened **sale-channel key** per new channel (the next index of the seat's key family, `docs/notes/keys.md`), and the host does the same. Reusing the seat's factory key for every channel would put two outputs under one aggregate and break CN-3a [P].

**The stock's script.** Every S_k has the same form as S₀: key path the MuSig2 aggregate of every leaf signer, script path the host after `S_spare` blocks. `S_spare` is fixed at creation in the terms (section 10, PS-4) and is the same for every step [P].

**Size and fee, exact.** A step with one key-path input, k P2TR outputs and a P2A is 68 + 43·k + 13 vB (the formula of `spec/close.md` 3, PR #210): 167 vB with the buyer's channel and the change (17 sat at 0.1 sat/vB), 210 vB with one helper channel too (21 sat).

**The round.** Purpose 2 (`spec/PROTOCOL.md` 10.5), one tier holding the step, the payout of every new shared output, and the helper channels' payouts; the channel engine's commitment-0 exchange for every new channel runs inside the round before the host releases the tier's results (`spec/safety-rule.md` 4.3, as at creation). Every leaf signer signs; nobody outside the leaf takes part (1143/16: "only the leaf's participants").

## 5. States and paths

### 5.1 States of the stock and of a sale

| Object | States |
|---|---|
| Stock output S_k | **Current** (no successor signed) → **Offered** (a sale attempt's partial signatures released) → **Spent off chain** (P_{k+1} fully signed and held; S_k now has exactly one successor) → on chain: **Confirmed** (S_k on chain, successor not) → **Advanced** (P_{k+1} confirmed) or **Swept** (host's CSV path confirmed) or **Paid** (payout at E confirmed) |
| Sale attempt | Proposed → Nonces → Partials released → Complete (results held by every signer) → Credited (buyer may receive into the new channel) — or Aborted (before any partial), Unfinished (partials out, no result), Dead (S_k spent by a different transaction buried B deep) |
| Buyer's new channel | Not usable (results not held) → Usable, no credit (results held, tower acknowledgement pending) → Usable (tower acknowledged the forward step) → Paused, closing, ended as any channel (`spec/channel.md`) |
| Chain length L | 0 … `max_chain` (a term, proposed 6); at `max_chain` no further sale in this leaf until rotation |

### 5.2 The 14 pseudo-Spilman paths of the path audit, resolved

Every path of the path audit's section 4.2 (local notes), with this design's answer. "Loss" is the worst case for an honest party that follows this design; "running" means the wallet or a tower holding the member's records runs at least once per watch interval.

| # | Path | Trigger | Who acts | End state | Worst loss: member / host | Resolution |
|---|---|---|---|---|---|---|
| **PS-1** | A sale (one chain step) | Member asks for room; host quotes | Host proposes; every leaf signer signs one tier: step, payouts, helper channels; channel engine opens commitment 0 | Buyer holds a new channel with room c; stock smaller by c + P(R) + fee + 240 | 0 / 0 | Specified here (4, 6, 9). The buyer pays nothing until it holds the tier's results fully signed (section 6.3) |
| **PS-2** | A sale fails after partial signatures | A signer or the host stops after partials | Every signer that released a partial keeps an exposure record; the host may retry | Unfinished; existing channels untouched (no channel moves) | 0 / 0 (liveness only) | Existing channels are not paused: the step spends only S_k. Only the **stock** is guarded: while an attempt is Unfinished, the member signs another spend of S_k only if it is the same attempt's exact transaction set, or a later attempt whose outputs for this member are identical (the retry rule of `spec/close.md` 6.5). No credit in the new channel until results are held |
| **PS-3** | A second spend of the same stock output (double sale) | Host asks for a second successor of S_k after a completed sale | Member must refuse | One successor only | K = 1: 0 / 0. K > 1: 0 for the earlier buyer / 0 | The **second-spend guard**: once a member holds a completed step spending S_k, it never signs any other spend of S_k except the payout at E it already holds. Each buyer is a signer of S_k, so a sockpuppet majority cannot double-spend without it (1143/16) |
| **PS-4** | **The host stops the chain at step k** and sweeps S_k by its CSV | Host publishes the path to S_k, then waits S_spare | Buyer, its wallet or its **tower** must publish P_{k+1} (and the rest of the chain) before S_k's CSV opens | Advanced (honest) or Swept (if nobody acts) | If nobody publishes in time: **the balance of every channel bought after step k** / 0 | **CRITICAL, resolved by four rules** (section 10, choice C-1): (1) the wallet's bundle and the tower hold every forward step fully signed, with a trigger "S_k confirmed"; (2) `watch_by` for a confirmed S_k is its confirmation + S_spare − (B + A + M), and the wallet's watch interval becomes the smaller of that and the channel's W − B − A − M; (3) no credit above `UNPROTECTED_MAX` in a bought channel until a tower has acknowledged its forward step; (4) a member refuses a factory with sales whose `S_spare` is below its own minimum (proposed: 144 on signet, 1,008 on mainnet) |
| **PS-5** | An old timed-layer state published above a leaf | — | — | — | — | **Not applicable** while trees are advanceless. If timed levels are built (feature 3), the poison spends only outputs of a **replaced** state transaction (3, section 4) |
| **PS-6** | **The poison or redistribution fires on an honest exit's ancestor** | A member publishes S_k honestly, then a pre-signed spend of S_k other than P_{k+1} | — | — | — / — | **CRITICAL, resolved by construction** (choice C-2): no transaction that spends a chain output (any S_k or bought channel) before E is ever signed, except the step itself, the channel's commitments and a cooperative close of the whole factory. A chained ancestor is never stale (1242/1: "new state requires old state anyway"), so there is nothing to poison. The only pre-signed spends of S_k are P_{k+1} and S_k's payout at E. Invariant I9 of the path audit's model check becomes a test (section 11) |
| **PS-7** | Payments in flight across a sale | A payment is pending in C^b_j when P_{k+1} is signed | Member, host | Payment resolves in its own channel | 0 / 0 | No channel moves, so no HTLC moves (1242/1). Each new step adds A blocks to the buyer's path length n, so the acceptance rule `h ≥ tip + (n + 1)·A + (B − 1) + M` (`spec/exit.md` 4.4) uses the longest path among the buyer's channels; `min_final_cltv_delta` grows by A per step. Local multipath (section 6.4) is a separate change to `spec/payment.md` |
| **PS-8** | Unilateral exit through a long chain | Member leaves alone with L steps | Member publishes d + 3 + L transactions, one per block (TRUC) | Balance less fees | Fees above R for L more transactions / the prepaid R fees | Every step is prepaid at R from the stock. `max_chain` bounds L (proposed 6). The exit-cost display (`spec/exit.md` 5.10) counts the chain. Growth stops at rotation, which carries the member's total into one channel (feature 4) |
| **PS-9** | Restore from a backup older than the last step | Restored wallet holds S_j, j < k | Wallet merges every copy (tower, folder, device) as `spec/exit.md` 6.7 | Every step recovered from the tower, or the channels bought after the backup are at risk | Up to the balances of channels bought after the backup, only if no copy holds the steps / 0 | Steps are fully signed transactions with no secret, so the tower and folder copies hold them as plain records. Rule (3) of PS-4 means no bought channel holds more than `UNPROTECTED_MAX` before a copy exists. The host's hand-back (R7) is a convenience, never relied on |
| **PS-10** | A sale with a needed signer offline | K > 1: a partner is offline | — | No sale | 0 / 0 | K = 1 needs only host and buyer. K > 1 needs every leaf member (the stock's key path). Fallback: room at the next rotation (feature 4), or later an on-chain channel (1143/7), never a sale without every signer |
| **PS-11** | E reached with a chain in progress | Nothing published by E | Anyone holding payouts | Each published output's payout pays its members | 0 if the balance is within coverage; above coverage, the excess, unless the member published its chain before E / unsold stock | Every new output got its payout in its own round (1242/1). Coverage (6.2) tells the member when its balance exceeds what the highest unspent payout on its path guarantees. Above coverage the wallet asks for the reserve coin, or warns (choice C-5) |
| **PS-12** | Watching chained leaves | — | Watcher and tower | — | As PS-4 | Tower blob kind "forward step" (new kind, number at spec time); trigger: the step's input confirmed; action: broadcast the step with an anchor-only child. Watcher bundle carries the same |
| **PS-13** | The burn instead of the poison | — | — | — | — | **Not adopted** (choice C-3): the burn of 1143/16 answers a replaced state and destroys the host's stock; chained steps replace nothing. Revisit only with timed levels |
| **PS-14** | A timed-layer update | — | — | — | — | **Not applicable** while advanceless; see feature 3 |

### 5.3 Other paths specific to sales

| # | Path | Trigger | Who acts | End state | Worst loss: member / host |
|---|---|---|---|---|---|
| SA-1 | Buyer goes silent after the sale | Buyer never pays (price from first receipts, 6.3) | Host | Host's room in the new channel idle until rotation or E | 0 / the room's opportunity cost; at E the new channel's payout pays the buyer its capacity c unless the host forces it out (the free-seat cost, grown by c) |
| SA-2 | Host goes silent after the sale | — | Buyer | Channels stay; at E payouts pay capacities | 0 within coverage / its stock |
| SA-3 | Host refuses to forward into the new channel | Censorship | Buyer | Buyer pays nothing (price from first receipts) | 0 / — |
| SA-4 | Restart or crash mid-sale | Member restarts after releasing partials | Member answers `round_abort` reason 3 on the next message; keeps its exposure record | Unfinished → retry or Dead | 0 / 0 |
| SA-5 | Reorg drops a confirmed step | A reorg of depth < B | Anyone rebroadcasts | Advanced again | 0 / 0; a reorg past B is undefended as everywhere (`spec/exit.md` X-1) |
| SA-6 | Forced exit of a buyer (host's H6) | Host forces before E | Host publishes the path, every step of the buyer's chain, and its commitment of every buyer channel | Each channel's balance on chain | 0 / path fees grow with the chain |
| SA-7 | Fee spike while a step must confirm (PS-4 window) | High fees | Buyer or tower | Step confirms with a child | A member with no coin relies on the anchor-only child and package relay (`spec/exit.md` 5.2); above coverage it needs its reserve coin |
| SA-8 | Two members of a K > 1 leaf both buy at once | Concurrent requests | Host serialises: one attempt per stock output at a time | Second waits for the first's Complete or Dead | 0 / 0 |
| SA-9 | A helper (online partner) refuses | K > 1 | — | No sale | 0 / 0 |

## 6. Accounting to the satoshi

### 6.1 Conservation per step

For every sale step:

```
S_k = Σ (c_i + P(R))  over new channels i        (buyer and helpers)
    + S_{k+1}                                    (absent if below the minimum stock; then it goes to the fee)
    + 240                                        (P2A)
    + ⌈R · V_step / 1000⌉                        (V_step = 68 + 43·(outputs) + 13 vB)
```

For every payout signed in the step's round: `input = member outputs + fee + 240`, as `spec/exit.md` 5.9.

### 6.2 Worked example, K = 1 (rate 0.1 sat/vB)

P(R) = ⌈100·125/1000⌉ + 240 = 13 + 240 = **253 sat**.

Leaf of member A at creation: channel output C^A_0 = 100,000 + 253 = **100,253**; stock S₀ = **200,000**.

**Sale 1: A buys 50,000 sat of room.** P₁ has two P2TR outputs and a P2A: 68 + 86 + 13 = 167 vB, fee ⌈16.7⌉ = **17**.

| Output of P₁ | Amount |
|---|---|
| C^A_1 (new channel, capacity 50,000) | 50,000 + 253 = 50,253 |
| S₁ (change stock) | 200,000 − 50,253 − 240 − 17 = **149,490** |
| P2A | 240 |
| Fee | 17 |
| **Total** | 50,253 + 149,490 + 240 + 17 = **200,000** ✓ |

Payouts signed with it: C^A_1's payout (124 vB, fee 13) pays A 50,253 − 13 − 240 = **50,000** (its capacity). S₁'s payout (K = 1, one member output, 124 vB) pays A 149,490 − 13 − 240 = **149,237**.

**Sale 2: A buys another 50,000.** P₂ spends S₁: C^A_2 = 50,253, S₂ = 149,490 − 50,253 − 257 = **98,980**. Check: 50,253 + 98,980 + 240 + 17 = 149,490 ✓. S₂'s payout pays A 98,980 − 253 = **98,727**.

A's capacities: 100,000 + 50,000 + 50,000 = **200,000**. Its exit path grows from d + 3 to d + 5 transactions; each prepaid at R from the stock.

**The price**, under the recommended model (6.3: taken from the first receipts in the new channel): flat 500 sat + 1% of the room, so 1,000 sat for 50,000. A's first incoming payment of 20,000 into C^A_1: the sender's 20,000 arrives at the host's node; the host forwards 19,000 into C^A_1. After it, C^A_1's commitments: A 19,000, host 31,000 (sum 50,000 = capacity). The host's node is up 1,000. Sender −20,000, A +19,000, host +1,000: 0 created, 0 lost.

**PS-4 in numbers.** If the host published the path to S₁ and nobody published P₂ within `S_spare`, the host sweeps S₁ = 149,490 instead of keeping S₂ = 98,980: it gains 50,510 = C^A_2's output + P₂'s fee and anchor, and A loses whatever balance it held in C^A_2. Rule (3) caps that at `UNPROTECTED_MAX` (1% of the channel, at most 10,000 sat) until a tower holds P₂.

### 6.3 Coverage: what the payouts at E guarantee

A tree payout at E pays each member under its output that member's payout capacity (its channel output at creation) plus an equal share of the rest, the remainder to the fee (`spec/exit.md` 3.1, #508). It was signed at creation, so it knows nothing of later sales. Which payout pays at E depends on how much of the tree is on chain then. The member's **coverage** is the least it is paid over every frontier its path can be cut at:

```
coverage(m) = min over the outputs o on m's path, from the funding output down to its newest chain output,
              of what the payout of o (or, below the leaf, the payouts of the chain outputs) pays m
```

The member's wallet computes it from its own held transactions, shows it beside the balance (the designer's "limited deposit insurance"), and recomputes it after every sale.

**K = 1, equal stocks.** Continue the example with two members A and B, K = 1 each, identical leaves, both leaf kickoffs below one root kickoff on the funding output. Each leaf transaction (167 vB, 17 + 240) needs 100,253 + 200,000 + 257 = 300,510; each leaf kickoff (124 vB, 13 + 240) needs 300,510 + 253 = **300,763**; the root kickoff (167 vB) needs 2·300,763 + 257 = **601,783**, the funding amount. The distribution transaction at E on the funding output (two member outputs, 167 vB, fee 17, anchor 240) pays each member 100,253 + ⌊(601,783 − 200,506 − 257)/2⌋ = 100,253 + 200,510 = **300,763**. After A's two sales, what A is paid at E at each frontier of its path:

| Frontier (what is on chain at E) | Payouts that pay A | A receives |
|---|---|---|
| Nothing (funding output unspent) | Distribution transaction | 300,763 |
| Root kickoff | Payout of the output into A's leaf kickoff (one member output, fee 13, anchor 240) | 300,510 |
| Leaf kickoff only | None: that output has no payout; A publishes the leaf transaction it holds fully signed (`spec/exit.md` 3.1) | as the next row |
| Leaf transaction | C^A_0's payout 100,000 + S₀'s payout 200,000 − 253 = 199,747 | 299,747 |
| P₁ | 100,000 + 50,000 + S₁'s payout 149,237 | 299,237 |
| P₂ | 100,000 + 50,000 + 50,000 + S₂'s payout 98,727 | **298,727** |

A's coverage is the least of these, **298,727**, above its total capacity of 200,000, so above any balance it can hold. **With K = 1 and equal stocks per leaf, every sale is fully covered.** A host that gives some leaves more stock than others can break this at the upper frontiers; the wallet sees it in its own numbers.

**K = 2, shared stock.** Leaf of A and B: C^A_0 = C^B_0 = 100,253, shared S₀ = 200,000. A buys 150,000; B, online as helper, gets 5,000 of free room. P₁ has three P2TR outputs: 210 vB, fee 21. C^A_1 = 150,253, C^B_1 = 5,253, S₁ = 200,000 − 150,253 − 5,253 − 240 − 21 = **44,233**. Check: 150,253 + 5,253 + 44,233 + 240 + 21 = 200,000 ✓. S₁'s payout (two member outputs, 167 vB, 17 + 240) pays each ⌊(44,233 − 257)/2⌋ = **21,988**, the remainder 0.

If at E the leaf transaction is on chain but P₁ is not, S₀'s payout pays each of A and B ⌊(200,000 − 257)/2⌋ = **99,871** (1 sat to the fee). A then gets 100,000 (its C^A_0 payout) + 99,871 = **199,871**, against capacities of 100,000 + 150,000 = 250,000. With P₁ on chain A would get 100,000 + 150,000 + 21,988 = 271,988, but a hostile host chooses the frontier, so **A's coverage is at most 199,871** (lower still if an upper frontier pays less). Any balance above it is protected only if A publishes P₁ before E itself, with a fee coin of its own when R is not enough: the designer's "unlimited deposit insurance".

## 7. What must be online when

| Who | When | Why |
|---|---|---|
| Buyer | For the sale round (seconds to minutes) | Signs the step, its payouts and commitment 0 |
| Every other member of a K > 1 leaf | For the same round | Signs the stock's key path (the designer's online partner) |
| Host | For the round, and to forward payments into the new channel | — |
| Buyer's wallet or its tower | At least once per **sale watch interval** after any S_k confirms: S_spare − (B + A + M) blocks | To publish the forward step (PS-4) |
| A tower | Before credit above `UNPROTECTED_MAX` in a bought channel | Acknowledges the forward-step blob (PS-4 rule 3) |
| A member above coverage | Before E − (n + L + 1)·A − M | Publishes its own path and chain, with its reserve coin if needed (PS-11) |

## 8. Threat model

| Attacker | Attack | Answer |
|---|---|---|
| Hostile host | Stops the chain and sweeps an earlier stock (PS-4) | Tower and wallet publish the forward step within `S_spare`; credit waits for the tower's acknowledgement; `S_spare` bounded below by the member's conditions |
| Hostile host | Double sale of one stock output (PS-3) | Second-spend guard; the buyer is always a signer |
| Hostile host | Quotes a price, takes it, gives nothing | The price is taken only from payments received through the new channel (6.3), or, if paid up front, only after the buyer holds the tier's results |
| Hostile host | Unequal stocks, so a K = 1 member's coverage is below what it buys | The wallet computes coverage from its own held transactions and refuses a sale that would put its total capacity above coverage without a reserve (choice C-5) |
| Hostile host with sockpuppet members (K > 1) | Sockpuppets and host sign a spend of the shared stock without the buyer | Impossible: the stock's key path includes every leaf member. The buyer's protection rests only on its own signature (1143/16) |
| Hostile host with sockpuppets (K > 1) | Sockpuppets buy the whole stock first, so a real member's helper share is small and its own purchases impossible | Liveness only. The member sees its leaf's stock and coverage before joining a K > 1 factory and can require K = 1 in its conditions |
| Hostile host | Publishes a pre-signed "redistribution" of a chain output early | None is ever signed (PS-6) |
| Hostile buyer | Never pays | Price from first receipts: it pays only if it uses the room; the host can stop selling to it |
| Hostile buyer (K > 1) | Signs a sale, then refuses to sign the partner's sales | Liveness; partner's fallback is rotation |
| Third party | Pins the step's anchor | TRUC bounds the pin (`spec/exit.md` 5.5); the step is valid for `S_spare` blocks, and a pin only delays |
| Tower operator | Withholds the forward step | Two towers of different operators recommended (`spec/watchtower.md`); the wallet runs within the sale watch interval anyway |

## 9. Spec changes

| Spec, section | Change |
|---|---|
| New `spec/sale.md` | The sale: purpose 2, kinds in 320 to 383 (`sale_quote_request`, `sale_quote`, `sale_accept`, `sale_cancel`; numbers at spec time), the step's bytes, the payouts, helper channels, `max_chain`, the price models, the member's checks, vectors |
| `spec/safety-rule.md` 4.2 | Replace "Not specified yet" with the sale's rules: second-spend guard, no pre-E spend of chain outputs other than the step, commitments and a whole-factory close; coverage; credit after the tower's acknowledgement |
| `spec/safety-rule.md` 5, 6, 7 | Owed row for a sale (unchanged balances; the new channel at 0); exit value with several channels and a chain; exit time with L more transactions |
| `spec/safety-rule.md` C-rows | New check rows for purpose 2 (rebuild, own outputs, stock bound, `S_spare` ≥ own minimum, chain length, coverage) |
| `spec/signing-round.md` 14.1 | Replace with the sale tier |
| `spec/exit.md` 1.1, 3.1, 4.4, 7 | Scope in; spend rules for chain outputs; `watch_by` for a confirmed stock; paths SA and PS in section 7; open point 36 closed as "no poison on advanceless trees" |
| `spec/channel.md` | Several channels per member; per-channel key pairs (amend CN-3a); the commitment-0 exchange for a sale |
| `spec/payment.md` PM-2 | Allow the host to split an incoming payment across one member's channels (local multipath, 1143/16), or keep one channel per payment and refuse a payment larger than any single channel's room (choice C-6) |
| `spec/watchtower.md` | A blob kind "forward step" with its trigger; WT-7's reserved poison kind stays reserved |
| `spec/terms.md` | Sale terms: `sales_enabled`, `S_spare` (already a proposal parameter), `max_chain`, price (base and proportional), helper reward, minimum stock |
| `spec/journal.md` | Records: sale attempt, step held, step credited, coverage snapshot |
| `spec/local-api.md` | "Raise my limit": quote, accept, progress; coverage beside the balance; attention codes `sale_unprotected` (no tower acknowledgement), `above_coverage` |
| `spec/messages.md` | The sale messages |

## 10. Options and recommendation

- `[CRITICAL] C-1 The chain-continuation deadline (PS-4) — designer: the stock is or(L&CSV) (1242/1); path audit: a new loss deadline not covered by the watch interval or the tower — options: (a) wallet and tower publish forward steps, with a sale watch interval S_spare − (B + A + M); (b) a long S_spare (≥ W) so the existing watch interval covers it; (c) no host CSV path on stock outputs; (d) payouts at E only — choice: (a) together with no credit above UNPROTECTED_MAX until a tower acknowledges the step, and a member-side minimum S_spare (144 signet, 1,008 mainnet proposed) instead of (b)'s full W, because (b) locks the host's capital about two more weeks at every end (host_spare_by moves by S_spare), and (c) lets a silent member collect its leaf's whole stock at E, which pays members for silence (spec/exit.md 4.4 rationale) — revisit after the regtest PS-4 attack runs, or if towers prove unreliable.`
- `[CRITICAL] C-2 The poison on chained steps (PS-6) — designer: poison answers replaced Decker-Wattenhofer states (1242/1); superscalar.win: a redistribution per stale leaf state; the import: a poison of the spare behind a revealed secret (exit.md open point 36) — options: (a) no poison, protection by refusal to co-sign a second spend plus the step held by the buyer; (b) a per-step poison; (c) the burn of 1143/16 — choice: (a); a chained ancestor is never stale, so (b) fires on honest exits and lets a K = 1 member take the host's change stock; the member refuses to sign any pre-E spend of a chain output other than the step, the commitments and a whole-factory close — revisit when timed levels are built (feature 3), where the poison returns for replaced states only.`
- `[OPTIONS] C-3 The burn transaction — designer 1143/16: OP_RETURN burn of the stock at the timeout — options: adopt; not adopt — choice: not adopt; it answers a replaced state (none exist) and under the inversion the stock pays members at E anyway — revisit with feature 3.`
- `[OPTIONS] C-4 K = 1 sales first, K > 1 later — designer: wide leaves of k² clients with k pseudo-Spilman factories of k clients (1242/1); DESIGN.md 7: shared leaves with sales in 1.1.0 — options: (a) K = 1 first; (b) both at once; (c) K > 1 only — choice: (a): K = 1 needs no online partner, has no sockpuppet risk on the stock, and is fully covered with equal stocks (6.3); its cost is capital (each member's stock is reserved to it). K > 1 follows with the coverage display and the reserve coin — revisit if host capital data shows K = 1 stocks sit idle.`
- `[OPTIONS] C-5 A sale that would put the member above coverage — designer: limited coverage by default, unlimited with an on-chain reserve (1242/1, 1242/2) — options: refuse; allow with a warning; allow only with a reserve coin of the member's own — choice: allow only with a reserve coin the wallet sees on chain and sized for the member's path and chain at a stated fee rate; otherwise refuse (fail closed) — revisit after the owner's view on coinless members above coverage.`
- `[OPTIONS] C-6 Local multipath across a member's channels — designer: "the LSP and client now have to implement local multipath" (1242/1) — options: (a) host splits an incoming payment across the member's channels; (b) one payment, one channel, refuse larger; (c) rotation merges channels — choice: (b) for the first sales build (simplest, no payment.md change beyond the check), (a) next; rotation always merges — revisit when members report refused payments.`
- `[OPTIONS] C-7 Pricing — designer: per upgrade, fixed by feerate futures; a monthly maintenance fee waived for high balances (1242/2) — options: (a) per sale, taken from the first receipts in the new channel (LSPS2-like); (b) per sale, paid up front after the buyer holds the results; (c) at rotation only, as a bigger capacity in the next rung; (d) a monthly subscription — choice: (a) by default and (c) always available: neither can make a member pay for room it did not get; (b) allowed when the member opts in, since it then holds the signed step first — revisit with the owner's fee decision (register rows 7, 160).`
- `[OPTIONS] C-8 Atomic pay-and-advance — designer: PTLC pay-for-signature (1242/1), not available on Lightning today — options: PTLC (wait for it); pay after the results are held, route after payment; price from first receipts — choice: price from first receipts (no money moves before the room exists and is used) — revisit when PTLCs reach the host-node adapters.`
- `[OPTIONS] C-9 Purchase limits — designer: "bounded anyway by how much money the LSP can put in the factory" (1242/1) — options: no limit; max_chain per leaf; a per-member cap in the terms — choice: max_chain = 6 per leaf per factory life (each step adds A blocks to every payment deadline and a transaction to the exit), plus the host's own per-member cap — revisit after measuring exit cost at depth 3 + 6.`
- `[OPTIONS] C-10 Helper reward — designer: a fraction of the price, or free room (1242/1) — options: none; a fraction; free room as a helper channel — choice: free room as a helper channel, a term of the factory, at least 546 sat when given — revisit if helper channels make chains too long (each helper channel is another output, not another step).`
- `[DEVIATION] C-11 No cut-through of chains inside a factory — designer: cut-through when the parent node can be replaced (1143/16, 1242/1) — options: a timed level at the leaf for cut-through; cut-through only at rotation — choice: rotation only, since trees are advanceless (owner decision 9) — revisit with feature 3.`
- `[UNCLEAR] C-12 Sale-channel keys — spec/channel.md CN-3a binds one key pair to one channel output — options: a fresh hardened key pair per bought channel; reuse the seat's factory key — choice: fresh pair per channel (one key, one output) — revisit never.`

## 11. Tests and signet proofs

**Unit and simulator** (each asserts amounts, txids and who can spend):
- V-SA-1 to V-SA-4: vectors for a K = 1 step, a K = 2 step with a helper, the payouts, and the step at the TRUC size bound; the amounts of section 6.2 exactly.
- Second-spend guard: a host that offers a second spend of a used S_k is refused; nothing released; the first step's txid unchanged.
- Coverage: the wallet's coverage for the K = 1 and K = 2 examples equals 300,510 and 199,871.
- PS-6 invariant: no transaction in any member's held or exposed set spends a chain output before E except the step, a commitment, or a whole-factory close (model check, path audit section 7, I9).
- Crash at every point of the sale round: exposure record present iff a partial was released; no credit before results.

**Regtest** (needs GZ_BITCOIN_BIN):
- R-SA-1: K = 1, two sales, then E: every payout pays exactly the amounts of 6.2.
- R-SA-2 (PS-4 attack): the host publishes to S₁ and stops; the tower alone (wallet off) publishes P₂ within `S_spare`; the host's sweep is refused by the chain; A's balance in C^A_2 is paid. Then the same with the tower off: the host sweeps and A's loss equals its C^A_2 balance, at most `UNPROTECTED_MAX`.
- R-SA-3: forced exit of a buyer with a chain of 6: every channel's balance on chain; the host's fees equal the sum of the steps' prepaid fees and children.
- R-SA-4: restore from a backup before the last step; the tower's copy restores it; balances unchanged.
- R-SA-5: K = 2 above-coverage member publishes its chain before E with its reserve coin; paid in full.

**Signet milestone:** one factory of 4 members (K = 1), two sales each, one PS-4 attempt answered by the public tower, all coins recovered and logged in FUNDS.md.

## 12. Dependencies

- **Design 2 in code** (payouts on every shared output, `docs/design-2026-12/DESIGN-2-BUILD.md`) and the **channel engine** (`spec/channel.md`, Slice 2).
- **The tower** (`spec/watchtower.md`, PRs #184, #196) with a new blob kind.
- **Feature 4 (rotation):** merges chains and is the cheap way to buy room; cut-through happens there.
- **Feature 3 (timed levels):** only if poisons or in-factory cut-through are ever wanted.
- **Feature 6 (wider Lightning):** local multipath.
- **Feature 8 (phone wake):** K > 1 partners must be woken.
- Owner decisions: 5 (sales as new channels), 9 (advanceless), the fee decision (rows 7, 160).

## 13. Effort estimate

SAFE lane throughout (transaction building, the safety rule, the signer, the tower's blob logic).

| Piece | Builder-days |
|---|---|
| `spec/sale.md` and the spec edits of section 9, two reviews | 8 |
| Builder and checks for the step and its payouts (signer side, C-rows), vectors | 8 |
| Sale round in the round engine (purpose 2), host and member | 6 |
| Channel engine: several channels per member, per-channel keys, commitment 0 inside the round | 6 |
| Coverage computation and display; local API; screens | 5 |
| Tower forward-step blob, watcher bundle, `watch_by` | 5 |
| Tests: unit, simulator, regtest R-SA-1 to R-SA-5, signet milestone | 10 |
| K > 1 extension (helpers, partner wake, above-coverage reserve) | 10 |
| **Total** | **about 58** (K = 1 alone about 48) |
