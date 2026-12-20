# 2. Liquidity sales: buying receiving room inside a factory

Design proposal, draft 2, 2026-12-10. Not in force. For review before any spec or code.

**Status in one paragraph.** Today a member's receiving room is fixed for the factory's life: one member per leaf (K = 1), one channel per member. The leaf's spare liquidity (the designer's "LSP liquidity stock", L-stock) is never spent except by the host's own sweep after a forced exit (`spec/exit.md` 3.1). Selling room is the designer's whole reason for the stock output. The path audit of 2026-12-07 (local notes) lists 14 pseudo-Spilman paths with no specification, two of them CRITICAL (PS-4, PS-6). This document designs sales on Gazpacho's advanceless trees, **for shared leaves only (K > 1)**, as the designer draws them. Each sale is a **chained step**: it spends the current stock into a new channel for the buyer plus the remaining stock. Existing channels never move (owner decision 5). Every new shared output gets its own payout at E in the same round (design 2). **A stock output has no host-alone path at all**: it is spent only by every leaf signer together, or by its payout to the members at E. That removes the relative-delay race of PS-4 (finding H1 of the independent check of 2026-12-10), so the only deadline left is E itself, which the coverage rule already handles. **No poison or burn transaction exists**, because a chained step never replaces anything and every step carries its fee; that resolves PS-6 by construction. **A stock output has at most one successor transaction, by txid, for its whole life**: once a member has released a partial signature for a spend of it, that member signs only that exact transaction again (finding H1 of the review of this file, draft 1). For K > 1 leaves the output into the leaf kickoff gets a payout at E too, so coverage has no frontier that pays nothing (finding M1). **BLOCKER for shared-leaf sales (2026-12-10, reviews revkicka and revkickb of PR #215):** a payout signed at creation is irrevocable and pays creation-time shares. With sales, it moves part of a buyer's room to the other leaf members, possibly the host's sockpuppet, and so breaks `spec/exit.md` 3.1's payout invariant (choice C-16 below). Sales in K > 1 leaves MUST NOT ship until M2 has another fix that keeps that invariant. Sales in a one-member leaf are dropped: the designer calls them "pointless", and the same room comes cheaper as a bigger channel at rotation (feature 4). "Limited coverage" is shown beside the balance.

**The spare in one place** (2026-12-13): what the stock is in the designer's model, why it matters, K = 1 against K > 1, spare rules 0 and 1, owner decision OD-16 (b) and who pays on every path are in `docs/design-2026-12/SPARE-LIQUIDITY.md`; this document stays the design of the sales themselves (Slices 6a and 6b, `docs/SLICES.md` "The spare").

---

## 1. What it is and why

A member's receiving room is the host's side of its channel: the host's money in the channel, which the host can push to the member as payments arrive. When a member has received almost up to its channel's capacity, it can receive no more until it spends. The designer's account model calls this the **account limit**. Buying room raises it.

A **sale** moves some of the host's spare liquidity in the member's leaf into a **new channel** between the host and the buyer. The host funds the channel entirely, so the buyer can receive that much more. The buyer pays a price. Nothing goes on chain at the time of the sale: the sale is a pre-signed transaction that hangs below the leaf, like the rest of the tree.

Who gains:
- **The member** gets more room without waiting for the next factory and without an on-chain channel open.
- **The host** earns the price and the routing fees on the extra payments. Its capital works instead of sitting idle in the stock.
- **The leaf's other members** keep their channels; they lend their signature and may get a small free room as a reward. **Everyone outside the leaf** is untouched: their channels and the tree above the leaf do not change.

Shared stock is the point. With one member per leaf, the stock can only ever become room for that one member, so the host may as well have given it a bigger channel at creation or at the next rotation. With K members sharing a stock, the host commits one stock to whichever of them needs room first: the designer's "liquidity broadcast".

Without sales, a member who outgrows its capacity must wait for the next rung of the ladder and pick a bigger channel there (feature 4), or receive nothing more. That is acceptable for small balances (it is today's first-milestone scope), but it is not the product the designer describes.

## 2. The designer's version

The designer's construction has changed across three posts. Gazpacho follows the latest, 1242/1, and keeps the earlier ones only where 1242/1 is silent. Line numbers refer to the posts' raw markdown.

**Why the stock exists** (Delving 1242/1, "Why Take The `L`?") [V]:
> "Thus, the only way for the LSP to provide actual inbound liquidity is to lock up funds in an `L`-only output, effectively the "sales stock" of liquidity."
>
> "The important part is that `B` would never participate in a scheme where it loses inbound liquidity."

**One client is not enough** (1242/1, "`A` Needs Inbound Liquidity, Badly!", line 452) [V]:
> "If there is only one client, such a construction is pointless, as all the money the LSP has in the construction can only go to that client, thus effectively the entire liquidity of the LSP is liquidity towards just that one client."

**Wide leaves with pseudo-Spilman factories** (1242/1, "Pseudo-Spilman Factories At Leaves", lines 713 to 760) [V]:
> "Instead of having leaf tree nodes that are Decker-Wattenhofer mechanisms, we instead have "wide" leaves (i.e. more than the arity of the tree), and have pseudo-Spilman factories in addition to client-LSP channels."
>
> "Generalizing, for arity of `k`, leaves would have `k^2` clients and `k` pseudo-Spilman channel factories with `k` clients each."
>
> "Then, when client `A` wants to buy inbound liquidity, and `B` is online and the sub-factory with `A` and `B` has available funds, the LSP can use the pseudo-Spilman factory to create a new channel with `A`"

In the diagrams there (lines 722 to 731) each sub-factory output is `A&B&L` with an alternative `or(L&CSV)`: the host alone after a relative delay.

**Chaining, not replacing** (1242/1, "Pseudo-Spilman Channel Factories") [V]:
> "For the pseudo-Spilman I present here, instead of *replacing* old state, the mechanism *chains* new state on top of old state. This has the disadvantage that unilateral exit cost is proportional to the number of updates."
>
> "So that publication of old state becomes safe, each new state must strictly depend on old state, so that publication of old state also implies the possibility of publishing new state (or in other words, new state requires old state anyway). The transaction output can only be spent exactly once, and the clients, including client `A` that knows itself to be real and that the rest of the world may or may not be The Matrix, can ensure the correct operation of the mechanism by simply not co-signing a spend."

And in 1143/16 ("Wide Leaves With Pseudo-Spilman Multiparty (N>2) Channel Factories") [V]:
> "the above scheme forces the LSP to only spend each of the liquidity stock UTXOs at most once, and protects against double-spending by clients simply refusing to sign for a transaction that spends an already-used liquidity stock UTXO. Even if the other participants are sockpuppets of `L`, as long as the buying participant is a signatory, it can ensure the correct operation of the scheme."

**The earlier stock and its burn** (1143/16, lines 248 to 290) [V]. There the stock is `A&B&L or(L&CLTV)`, the host's path opening at the tree's **absolute** timeout, and every client signs two spends of it:
> "One is the transaction we showed above, funding new client channel(s) and an optional change output that is the new liquidity stock. This transaction is `nVersion=3`, has 0 fee, and has a P2A output for feebumping."
>
> "Another version is a `nLockTime`d transaction, with timelock equal to the timeout of the tree, and with a single `OP_RETURN` output … its fee is effectively the entire value of the liquidity stock. Call this the "burn" transaction."
>
> "The LSP may attempt to claw back the original state by simply not feebumping the 0-fee state transaction. However, if so, the clients can retaliate by simply publishing the burn transaction."

So the burn answers one specific attack: a **0-fee** step the host will not bump, against a host path that opens only at the timeout. 1143/13 earlier proposed a revealed-secret `<secret> | L` stock script for the same retaliation. Both predate the inversion (1143/26) and 1242/1.

**The inversion applies to every new output** (1242/1, line 615, and "Inversion of Timeout Defaults and Old State Poisoning On Hosted Pseudo-Spilman", lines 799 to 826) [V]:
> "we should use the "inversion of timeout default" technique in actual implementations, i.e. timeouts are implemented as an `nLockTime`d transaction that distributes channels to sole control of clients, and LSP-unilateral `L` outputs are split among clients."
>
> "One can consider the pseudo-Spilman channel factory as a dynamically extendable part of the timeout tree. Thus, when co-signing for the new transaction that spends from the channel factory, the clients and LSP also create an `nLockTime`d transaction that redistributes that output to the clients"
>
> "Similarly, the new channel can also have the same treatment."

The diagram in that section still draws the change stock as `A&B&L or(L&CSV)`. In 1242/1 the CSV path is safe only because a timed Decker-Wattenhofer layer sits above the leaf and the poison, valid before the CSV, splits the stock among the clients (lines 236 to 237: "The LSP liquidity stock cannot be spent unilaterally by the LSP until the `CSV` condition is met. However, the "poisoning" transaction which splits the LSP liquidity stock amongst all the clients is valid before the `CSV` condition is met"). Gazpacho's trees have no timed layer and no poison (owner decision 9), so that protection is absent (section 10, C-1).

**The poison is for replaced timed-layer states** (same section) [V]:
> "In addition, when the Decker-Wattenhofer state transaction is updated, the current old state tranaction will need to be poisoned, but in addition to the root pseudo-Spilman factory output being poisoned, the sub-factory and the new channel needs to be poisoned as well"

**Limited coverage** (1242/1, "Old State Poisoning") [V]:
> "In general, the LSP cannot really present any proof that `A` is indeed a genuine client that is not a sockpuppet the LSP actually controls, so for maximum security for `B`, it should assume that `A` is a sockpuppet of the LSP `L`."
>
> "This concept can be presented to end-users as "deposit insurance"; the default case is "limited deposit insurance" (in the worst case, the client can only get back up to the poisoned protection limit), but if the client has substantial funds in the factory, it can pay to move some funds into a reserve fund and get "unlimited deposit insurance" that protects all their funds in the factory."

The UX notes (1242/2, "Upgrade Account Limit Flow") [V]: the upgrade "may take several minutes to an hour to finalize; the user can send and receive normally even while the account limit upgrade is ongoing". If another client times out, "the LSP can instead fund an onchain channel with the client, with a timeout equal to the timeout of the current SuperScalar the client is on", and "The LSP takes on this risk (i.e. the price it quoted remains the same …)".

**Paying the helper** (1242/1, "Incentivizing Onlineness") [V]: "for simply participating, `B` can be paid some small fraction of the price … Alternatively, the LSP can simply offer a small amount of free inbound liquidity to `B`."

**Fallback when a partner is offline** (1143/7) [V]: "A simple heuristic is that if the client leaf partner is offline, the LSP just falls back to opening an onchain JIT channel."

**Where the designer is silent:** the price's atomicity against the signatures; the relative delay on the stock's `L & CSV` branch versus a buyer who holds the next step, on a tree with no timed layer; how many steps a chain may have; what a restored client does with steps it lost.

**Evidence only.** superscalar.win describes "a pre-signed redistribution TX per stale leaf state", "co-signed at every state advance", splitting the stock equally among clients (its saved copy of 2026-12-06). Applied to chained steps that would be a misfire (PS-6, section 5). The imported upstream code poisons the stock behind a revealed secret, paying each member's factory key (`spec/exit.md` open point 36).

## 3. Where Gazpacho stands today

- **Owner decision 9 (2026-11-12):** trees are advanceless; no timed levels; "liquidity changes arrive with 1.1.0" (`docs/DESIGN.md` 7, as written then; since 2026-12-17 DESIGN.md says "in the receiving-room phase of 1.0": there is no 1.1).
- **Owner decision 5:** in the receiving-room phase of 1.0, "every sale spends only the spare liquidity and creates a new channel for the buyer; existing channels stay where they are" (`spec/safety-rule.md` 4.2). Shared leaves (K > 1) come with sales, under "limited coverage", the coverage fixed when the factory is built and shown beside the balance (`docs/DESIGN.md` 7). A member above its coverage keeps a small on-chain coin (`docs/KNOWLEDGE-BASE.md`).
- **The leaf today** (`spec/exit.md` 3.1): output 0 is the channel (key path host + member, payout at E to the member). Output 1 is the spare liquidity: key path everyone in the leaf; payout at E to the leaf's member when it covers fee, anchor and 546 sat; and **the host alone 144 blocks after the leaf transaction confirms**. The leaf transaction has nSequence 1 and no timed layer. `docs/DESIGN.md` 7 calls this a "pseudo-Spilman leaf, one member per leaf"; by the designer's definition a one-member leaf is not a pseudo-Spilman factory (1242/1 line 452).
- **Reserved numbers:** sale messages 320 to 383 and round purpose 2 (`spec/PROTOCOL.md` 10): "`sale.md`; the receiving-room phase of 1.0; Reserved". The withdrawn draft-2 "leaf change" must not be built from (`spec/signing-round.md` 14.1, `spec/safety-rule.md` 4.2).
- **Requirements already written** for whoever specifies sales (`spec/safety-rule.md` 4.2): the second-spend guard on the shared stock; "the stale-chain penalty must not fire on honest exits"; owed and exit value with several channels; the coverage figure and the coin a member above coverage needs.
- **Payments:** no multipath (`spec/payment.md` PM-2, decision S2-D8: "one channel per member per factory, `basic_mpp` not set"). Several channels per member breaks that assumption.
- **The tower** holds penalties only; blob kind 3 is reserved for the poison (`spec/watchtower.md`, WT-7).
- **The path audit of 2026-12-07** (local notes): PS-1 to PS-14 all N; PS-4 and PS-6 CRITICAL, with proposed rows.
- **The independent check of 2026-12-10** (local notes): finding H1 (High) that the stock's host CSV path lets the host race chained sales; sales to be specified for K > 1 only; M7 (a K = 1 leaf's spare is dead host capital when nothing can be sold). All three are built into this document.

## 4. Transactions and who signs each

Notation: leaf signers H (host) and members m₁…m_K of the leaf, K ≥ 2. S_k is the stock after k sales (S₀ is the leaf's stock output). P_k is the k-th sale step. C^m_j is the j-th channel of member m (C^m_0 is the member's channel output in the leaf transaction). R is the factory's exit-fee rate (term 32, default 100 sat/kvB = 0.1 sat/vB). P(R) = ⌈R·125/1000⌉ + 240 is the payout reserve each channel output carries above its capacity (`spec/exit.md` 5.9).

| Transaction | Inputs | Outputs | Signers | Lock time, nSequence | Fee source |
|---|---|---|---|---|---|
| **Sale step P_{k+1}** | S_k, key path | C^b_{j+1} for buyer b (capacity c + P(R)); optional helper channels C^h for other online leaf members (the designer's incentive); S_{k+1}, the change stock, unless below the minimum stock; P2A 240 sat last | Every leaf signer (H and all K members), MuSig2 key path of S_k | Version 3 (TRUC); lock time 0; nSequence 1 | From S_k (the host's stock), at rate ≥ R, exact for its size. **Never 0** |
| **Payout at E of C^b_{j+1}** | C^b_{j+1}, key path | b's `payout_script`: the output less fee and anchor (= c); P2A | H and b (the channel's two keys) | Version 3; lock time E; nSequence 1 | From the channel output's P(R) |
| **Payout at E of S_{k+1}** | S_{k+1}, key path | Each leaf member an equal share (remainder to fee), only if each share ≥ 546 sat after fee and anchor, as #508's spare payout (`spec/exit.md` 3.1); P2A | Every leaf signer | Version 3; lock time E; nSequence 1 | From S_{k+1} |
| **Commitment 0 of C^b_{j+1}** (both sides) | C^b_{j+1} | Host's commitment pays the host everything, buyer 0 (`spec/channel.md` 4.5) | H and b, by the channel engine's own nonce rules (`spec/safety-rule.md` 4.3) | As `spec/channel.md` | As `spec/channel.md` |
| **Helper payouts and commitments** | As the buyer's, for each helper channel | | H and that helper | | |
| **Payout at E of the leaf kickoff's output** (K > 1 leaves; signed at creation, choice C-16; **BLOCKED**: breaks the payout invariant, see C-16) | The output into the leaf transaction, key path (aggregate of H and all K members; it matches no channel key, so `spec/channel.md` CN-3a is untouched) | Each leaf member its payout capacity plus an equal share of the rest, remainder to fee, as `spec/exit.md` 3.1; P2A | Every leaf signer | Version 3; lock time E; nSequence 1 | From the output |

Not present, on purpose:
- **No host sweep of a stock output.** No script path exists on S₀ or any S_k (choice C-1). The host recovers unsold stock only by the next step, a rotation or a cooperative close (each signed by every leaf member), or not at all: at E the stock's payout pays the members.
- **No poison, no burn, no redistribution transaction that spends a chain output before E.** Section 5 (PS-6) and section 10 (C-2, C-3) explain why.

**The stock's script.** Every S_k, S₀ included, is a key-path-only P2TR output: the MuSig2 aggregate of every leaf signer, with no script tree (a BIP 86-style tweak, or an unspendable script root). Its only pre-signed spends are its one step P_{k+1} and its payout at E. A host-alone path, if one were ever added, must be an absolute lock time ≥ E, never a relative one; under the inversion even that only races the members' payout at E, so this design has none [P].

**Per-channel keys.** `spec/channel.md` CN-3a binds one key pair to the channel output and the leaf kickoff's output, and forbids signing any spend of any other outpoint under it. A second channel for the same member needs its own pair: the member derives a fresh hardened **sale-channel key** per new channel (the next index of the seat's key family, `docs/notes/keys.md`), and the host does the same. Reusing the seat's factory key for every channel would put two outputs under one aggregate and break CN-3a [P].

**Size and fee, exact.** A step with one key-path input, k P2TR outputs and a P2A is 68 + 43·k + 13 vB (the formula of `spec/close.md` 3, PR #210): 167 vB with the buyer's channel and the change (17 sat at 0.1 sat/vB), 210 vB with one helper channel too (21 sat).

**The round.** Purpose 2 (`spec/PROTOCOL.md` 10.5) has one tier, holding the step, the payout of every new shared output, and the helper channels' payouts. The channel engine's commitment-0 exchange for every new channel runs inside the round, before the host releases the tier's results (`spec/safety-rule.md` 4.3, as at creation). Every leaf signer signs; nobody outside the leaf takes part (1143/16: "only the leaf's participants").

## 5. States and paths

### 5.1 States of the stock and of a sale

| Object | States |
|---|---|
| Stock output S_k | **Current** (no successor signed) → **Bound** (this member has released a partial signature for one spend of S_k; from now on it signs only that exact txid, recorded in the journal before the partial left) → **Spent off chain** (P_{k+1} fully signed and held; S_k now has exactly one successor) → on chain: **Confirmed** (S_k on chain, successor not) → **Advanced** (P_{k+1} confirmed) or **Paid** (payout at E confirmed) or **Closed** (spent by a rotation or cooperative close signed by every leaf member) |
| Sale attempt | Proposed → Nonces → Partials released → Complete (results held by every signer) → Credited (buyer may receive into the new channel) — or Aborted (before any partial: S_k stays Current), Unfinished (partials out, no result: S_k stays Bound to this attempt's txid), Dead (S_k spent by a different transaction buried B deep, which an honest member never signed) |
| Buyer's new channel | Not usable (results not held) → Usable up to coverage (results held) → Usable above coverage (a second copy of the step acknowledged, and a reserve coin seen, section 6.3) → Paused, closing, ended as any channel (`spec/channel.md`) |
| Chain length L | 0 … `max_chain` (a term, proposed 6); at `max_chain` no further sale in this leaf until rotation |

### 5.2 The 14 pseudo-Spilman paths of the path audit, resolved

Every path of the path audit's section 4.2 (local notes), with this design's answer. "Loss" is the worst case for an honest party that follows this design. "Running" means the wallet, or a tower holding the member's records, runs at least once per watch interval.

| # | Path | Trigger | Who acts | End state | Worst loss: member / host | Resolution |
|---|---|---|---|---|---|---|
| **PS-1** | A sale (one chain step) | Member asks for room; host quotes | Host proposes; every leaf signer signs one tier: step, payouts, helper channels; the channel engine opens commitment 0 | Buyer holds a new channel with room c; stock smaller by c + P(R) + fee + 240 | 0 / 0 | Specified here (4, 6, 9). The buyer pays nothing until it holds the tier's results fully signed (section 6.4) |
| **PS-2** | A sale fails after partial signatures | A signer or the host stops after partials | Every signer that released a partial keeps an exposure record; the host may retry | Unfinished; existing channels untouched (no channel moves) | 0 / 0 (liveness only: sales from this stock are frozen until the same attempt completes, rotation or E) | Existing channels are not paused: the step spends only S_k. **The close's retry rule (`spec/close.md` 6.5) does not apply here**: it lets the host's output and the fee differ between attempts, which is safe for a terminal close but not in a chain, where every later step spends S_{k+1} by txid. A withheld first attempt with a different txid could later be published and void every step and channel built on the second (choice C-15). So once a member's partial signature for any spend of S_k is out, it signs **only that exact transaction again** (canonical output order; fee and change fixed in the attempt; same txid), the same tier's payouts with it, or nothing spending S_k until a rotation or whole-factory close that pays it at least its balances, or E. No credit in the new channel until results are held |
| **PS-3** | A second spend of the same stock output (double sale) | Host asks for a second successor of S_k after a completed sale | Member must refuse | One successor only | 0 for the earlier buyer / 0 | The **second-spend guard**, keyed on the outpoint, not on a completed step: from the moment a member's partial signature for **any** spend of S_k is about to leave, the guard binds S_k to that txid. The record is written to the journal before the partial is sent and survives restore (safety-rule C7; the tower and folder copies carry it). After that the member signs no other spend of S_k except the payout at E of the same tier, or a rotation or whole-factory close that pays it at least its balances. Each member is a signer of S_k, so a sockpuppet majority cannot double-spend without it (1143/16: "refusing to sign for a transaction that spends an already-used liquidity stock UTXO"). **Building on the step:** a member never signs a step spending S_{k+1}, nor credits a channel funded under P_{k+1}, unless it holds P_{k+1} fully signed and its journal shows no partial of its own on any other txid spending S_k |
| **PS-4** | **The host stops the chain at step k** | Host publishes the path down to S_k and never publishes P_{k+1} | Nobody need act before E. A member whose balance is above its coverage publishes P_{k+1} … P_L itself before E − (n + L + 1)·A − M | Advanced (the member published) or Paid (S_k's payout at E pays the leaf's members equal shares) | 0 within coverage; above coverage, the excess, only if the member does not publish its chain before E / the host loses the stock to the members' payout | **CRITICAL in the path audit; resolved by removing the race** (choice C-1). With no host path on S_k, nothing but P_{k+1} can spend S_k before E: the key path needs the buyer's signature, and the buyer's second-spend guard refuses anything else. The audit's deadline "within S_spare of S_k's confirmation" disappears. What remains is S_k's payout at E competing with P_{k+1} at E, which is the coverage rule of PS-11. The member's ordinary watch interval does not change |
| **PS-5** | An old timed-layer state published above a leaf | — | — | — | — | **Not applicable** while trees are advanceless. If timed levels are built (feature 3), the poison spends only outputs of a **replaced** state transaction (3, section 4) |
| **PS-6** | **The poison or redistribution fires on an honest exit's ancestor** | A member publishes S_k honestly, then a pre-signed spend of S_k other than P_{k+1} | — | — | — / — | **CRITICAL, resolved by construction** (choice C-2). The only transactions ever signed that spend a chain output (any S_k or bought channel) before E are the step itself, the channel's commitments, and a rotation or cooperative close of the whole factory. A chained ancestor is never stale (1242/1: "new state requires old state anyway"), so there is nothing to poison. The only pre-signed spends of S_k are P_{k+1} and S_k's payout at E. Invariant I9 of the path audit's model check becomes a test (section 11) |
| **PS-7** | Payments in flight across a sale | A payment is pending in C^b_j when P_{k+1} is signed | Member, host | Payment resolves in its own channel | 0 / 0 | No channel moves, so no HTLC moves (1242/1). Each new step adds A blocks to the buyer's path length n, so the acceptance rule `h ≥ tip + (n + 1)·A + (B − 1) + M` (`spec/exit.md` 4.4) uses the longest path among the buyer's channels; `min_final_cltv_delta` grows by A per step. Local multipath (section 6.5) is a separate change to `spec/payment.md` |
| **PS-8** | Unilateral exit through a long chain | Member leaves alone with L steps | Member publishes d + 3 + L transactions, one per block (TRUC) | Balance less fees | Fees above R for L more transactions / the prepaid R fees | Every step is prepaid at R from the stock. `max_chain` bounds L (proposed 6). The exit-cost display (`spec/exit.md` 5.10) counts the chain. Growth stops at rotation, which carries the member's total into one channel (feature 4) |
| **PS-9** | Restore from a backup older than the last step | Restored wallet holds S_j, j < k | Wallet merges every copy (tower, folder, device) as `spec/exit.md` 6.7 | Every step recovered from a copy, or the channels bought after the backup are paid only their coverage at E | The balance above coverage in channels bought after the backup, only if no copy holds the steps / 0 | Steps are fully signed transactions with no secret, so the tower and folder copies hold them as plain records. A bought channel holds no balance above coverage until a second copy of its step is acknowledged (section 6.3, rule 2). The host's hand-back (R7) is a convenience, never relied on |
| **PS-10** | A sale with a needed signer offline | A leaf partner is offline | — | No sale | 0 / 0 | A sale needs every leaf member (the stock's key path). Fallback: room at the next rotation (feature 4), or an on-chain channel the host opens at its own risk with the quoted price (1143/7, 1242/2), never a sale without every signer |
| **PS-11** | E reached with a chain in progress | Nothing published by E | Anyone holding payouts | Each published output's payout pays its members | 0 if the balance is within coverage; above coverage, the excess, unless the member published its chain before E / unsold stock | Every new output got its payout in its own round (1242/1). Coverage (6.3) tells the member when its balance exceeds what the lowest frontier on its path guarantees. Above coverage the wallet needs the reserve coin and publishes its chain before E − (n + L + 1)·A − M (choice C-5) |
| **PS-12** | Watching chained leaves | — | Watcher and tower | — | As PS-11 | Tower blob kind "forward step" (new kind, number at spec time); trigger: the step's input confirmed and the height past E − (n + L + 1)·A − M − W, or the member's own instruction; action: broadcast the step with an anchor-only child. The watcher bundle carries the same. It serves a member above coverage who is offline near E, and restore (PS-9); it guards no relative deadline |
| **PS-13** | The burn instead of the poison | — | — | — | — | **Not adopted** (choice C-3). The burn of 1143/16 answers a 0-fee step the host refuses to bump, against a host path that opens at the timeout. Here every step carries its fee at R and the stock has no host path; at E the stock's payout pays the members, which already makes withholding the newest state cost the host its stock. Adopt only if steps are ever 0-fee |
| **PS-14** | A timed-layer update | — | — | — | — | **Not applicable** while advanceless; see feature 3 |

### 5.3 Other paths specific to sales

| # | Path | Trigger | Who acts | End state | Worst loss: member / host |
|---|---|---|---|---|---|
| SA-1 | Buyer goes silent after the sale | Buyer never pays (price from first receipts, 6.4) | Host | Host's room in the new channel idle until rotation or E | 0 / the room's opportunity cost; at E the new channel's payout pays the buyer its capacity c unless the host forces it out (the free-seat cost, grown by c) |
| SA-2 | Host goes silent after the sale | — | Buyer | Channels stay; at E payouts pay capacities | 0 within coverage / its stock |
| SA-3 | Host refuses to forward into the new channel | Censorship | Buyer | Buyer pays nothing (price from first receipts) | 0 / — |
| SA-4 | Restart or crash mid-sale | Member restarts after releasing partials | Member answers `round_abort` reason 3 on the next message; keeps its exposure record | Unfinished → retry or Dead | 0 / 0 |
| SA-5 | Reorg drops a confirmed step | A reorg of depth < B | Anyone rebroadcasts | Advanced again | 0 / 0; a reorg past B is undefended as everywhere (`spec/exit.md` X-1) |
| SA-6 | Forced exit of a buyer (host's H6) | Host forces before E | Host publishes the path, every step of the buyer's chain, and its commitment of every buyer channel | Each channel's balance on chain; the last stock S_L stays on chain until a cooperative spend by every leaf member or E | 0 / path fees grow with the chain; **the published stock cannot be swept**: the host recovers it only with every remaining leaf member's signature, else the members' payout takes it at E |
| SA-7 | Fee spike while a member above coverage must publish its chain before E | High fees near E | Member or tower | Steps confirm with children | A coinless member relies on the anchor-only child and package relay (`spec/exit.md` 5.2); above coverage it has its reserve coin (C-5). It has the whole factory life to publish, so a careful wallet publishes early, in a cheap period |
| SA-8 | Two members of one leaf both buy at once | Concurrent requests | Host serialises: one attempt per stock output at a time | Second waits for the first's Complete or Dead | 0 / 0 |
| SA-9 | A helper (online partner) refuses | — | — | No sale | 0 / 0 |
| SA-10 | A leaf member is forced out while others stay | Host's H6 on a non-buyer | Host | The leaf transaction and the chain to the current stock are on chain; the others' channels continue on chain-anchored outputs | 0 / the stock is frozen until a cooperative spend or E (as SA-6) |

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

### 6.2 Worked example: a leaf of two (K = 2), rate 0.1 sat/vB

P(R) = ⌈100·125/1000⌉ + 240 = 13 + 240 = **253 sat**.

The designer's smallest sub-factory, `A&B&L`. Leaf of members A and B at creation: channel outputs C^A_0 = C^B_0 = 100,000 + 253 = **100,253**; shared stock S₀ = **200,000**. The leaf transaction (three P2TR outputs and a P2A, 210 vB, fee 21) needs 100,253 + 100,253 + 200,000 + 240 + 21 = **400,767**. The output into the leaf kickoff carries a further 253 (124 vB, 13 + 240): **401,020**.

**Sale 1: A buys 50,000 sat of room; B signs and takes no reward.** P₁ has two P2TR outputs and a P2A: 68 + 86 + 13 = 167 vB, fee ⌈16.7⌉ = **17**.

| Output of P₁ | Amount |
|---|---|
| C^A_1 (new channel, capacity 50,000) | 50,000 + 253 = 50,253 |
| S₁ (change stock) | 200,000 − 50,253 − 240 − 17 = **149,490** |
| P2A | 240 |
| Fee | 17 |
| **Total** | 50,253 + 149,490 + 240 + 17 = **200,000** ✓ |

Payouts signed with it: C^A_1's payout (124 vB, fee 13) pays A 50,253 − 13 − 240 = **50,000** (its capacity). S₁'s payout (two member outputs, 167 vB, fee 17, anchor 240) pays A and B ⌊(149,490 − 257)/2⌋ = **74,616** each, 1 sat of remainder to the fee. Check: 74,616 · 2 + 1 + 257 = 149,490 ✓.

**Sale 2: B buys 100,000; A, online as helper, gets 5,000 of free room.** P₂ has three P2TR outputs: 210 vB, fee **21**.

| Output of P₂ | Amount |
|---|---|
| C^B_1 (capacity 100,000) | 100,253 |
| C^A_2 (helper, capacity 5,000) | 5,253 |
| S₂ | 149,490 − 100,253 − 5,253 − 240 − 21 = **43,723** |
| P2A | 240 |
| Fee | 21 |
| **Total** | 100,253 + 5,253 + 43,723 + 240 + 21 = **149,490** ✓ |

S₂'s payout pays each ⌊(43,723 − 257)/2⌋ = **21,733**, remainder 0. C^B_1's payout pays B 100,000; C^A_2's pays A 5,000.

Capacities now: A 100,000 + 50,000 + 5,000 = **155,000**; B 100,000 + 100,000 = **200,000**. A's exit path is d + 3 + 2 transactions (through P₂ for C^A_2), B's the same.

### 6.3 Coverage: what the payouts at E guarantee

A tree payout at E pays each member under its output that member's payout capacity (its channel output at creation) plus an equal share of the rest, the remainder to the fee (`spec/exit.md` 3.1, #508). It was signed at creation, so it knows nothing of later sales. Which payout pays at E depends on how much of the tree is on chain then, and a hostile host chooses that. The member's **coverage** is the least it is paid over every frontier its path can be cut at:

```
coverage(m) = min over the frontiers f on m's path, from the funding output down to its newest chain output,
              of the sum of what the payouts at E standing at f pay m
```

The member's wallet computes it from its own held transactions, shows it beside the balance (the designer's "limited deposit insurance"), and recomputes it after every sale.

Continuing the example, at E:

| Frontier (what is on chain at E) | A receives | B receives |
|---|---|---|
| Output into the leaf kickoff (its payout, two member outputs, 17 + 240): 100,253 + ⌊(401,020 − 257 − 200,506)/2⌋ each | 200,381 | 200,381 |
| Leaf kickoff only: its output's payout at E (new for K > 1 leaves, choice C-16), two member outputs, 167 vB, fee 17, anchor 240: 100,253 + ⌊(400,767 − 257 − 200,506)/2⌋ = 100,253 + 100,002 each; check 200,255 · 2 + 257 = 400,767 ✓ | 200,255 | 200,255 |
| Leaf transaction: C^m_0's payout 100,000 + S₀'s payout ⌊(200,000 − 257)/2⌋ = 99,871 | 199,871 | 199,871 |
| P₁: A 100,000 + 50,000 + 74,616; B 100,000 + 74,616 | 224,616 | **174,616** |
| P₂: A 100,000 + 50,000 + 5,000 + 21,733; B 100,000 + 100,000 + 21,733 | **176,733** | 221,733 |

Frontiers above the leaf pay at least as much in a tree of equal leaves [I: to check per shape; the wallet computes every one]. Without the leaf kickoff's payout (C-16 option b), the "leaf kickoff only" row pays **0** to both members: publishing the leaf transaction needs a fee above R in a spike, which a coinless member cannot pay (the independent check's M2), so both coverages would be 0 and every credit would need C-5's reserve coin.

- **A's coverage is 176,733** (with C-16 option a, now blocked: see C-16; under (b) the leaf-kickoff frontier pays 0 and so does every coverage), above its total capacity of 155,000, so above any balance it can hold. A never needs to publish anything.
- **B's coverage is 174,616**, below its capacity of 200,000. The dangerous frontier is P₁: a host that publishes down to S₁ and stops leaves B with its C^B_0 payout and half of S₁. That is PS-4 in its only remaining form. If B's balance is above 174,616, B must publish P₂ before E − (n + L + 1)·A − M, with a reserve coin of its own when R is not enough: the designer's "unlimited deposit insurance". If A is the host's sockpuppet, A's 74,616 share goes back to the host.
- **Rule 1 (choice C-5):** B's wallet allows sale 2 only with a reserve coin, or limits it so that B's capacity stays within coverage: here B could have bought up to 74,616 without a reserve.
- **Rule 2:** no credit above coverage in a bought channel until a second copy of its step (tower or folder) has acknowledged it, so a restore from an old backup (PS-9) cannot lose the step that the excess depends on.

### 6.4 The price

Under the recommended model (C-7: taken from the first receipts in the new channel), flat 500 sat + 1% of the room, so 1,000 sat for A's 50,000. A's first incoming payment of 20,000 into C^A_1: the sender's 20,000 arrives at the host's node, and the host forwards 19,000 into C^A_1. After it, C^A_1's commitments hold A 19,000 and host 31,000 (sum 50,000 = capacity). The host's node is up 1,000. Sender −20,000, A +19,000, host +1,000: 0 created, 0 lost.

### 6.5 What happens to the stock when the host gets nothing

With no host path, unsold stock comes back to the host only through a step, a rotation or a cooperative close. In the example, if the host forces B out after sale 2 (SA-6) and A then goes silent, S₂ = 43,723 stays on chain until E, and its payout pays A and B 21,733 each. That is the inversion as the designer states it ("LSP-unilateral `L` outputs are split among clients", 1242/1 line 615). The host's exposure per leaf is the last stock, which a careful host keeps small by selling down or rotating; the minimum stock term (section 9) bounds the dust.

### 6.6 For comparison only: the same step in a one-member leaf

Not part of the design (choice C-4). The step arithmetic is identical: a 200,000 stock selling 50,000 leaves 149,490 after the 17-sat fee and the anchor. With one member every satoshi of the stock can only become that member's room or its payout at E, so a 150,000 channel at the next rotation (feature 4, RL-C5) gives the same room without a chain step, a longer exit, or a new channel key.

## 7. What must be online when

| Who | When | Why |
|---|---|---|
| Buyer | For the sale round (seconds to minutes) | Signs the step, its payouts and commitment 0 |
| Every other member of the leaf | For the same round | Signs the stock's key path (the designer's online partner) |
| Host | For the round, and to forward payments into the new channel | — |
| Buyer's wallet or its tower | As today: once per watch interval W − B − A − M | Revoked commitments, unchanged. **Sales add no new relative deadline** (C-1) |
| A second copy (tower or folder) | Before credit above coverage in a bought channel | Holds the step for restore (6.3 rule 2) |
| A member above coverage | Before E − (n + L + 1)·A − M | Publishes its own path and chain, with its reserve coin if needed (PS-11) |

## 8. Threat model

| Attacker | Attack | Answer |
|---|---|---|
| Hostile host | Stops the chain and takes back an earlier stock (PS-4) | Impossible before E: the stock has no host path, and its key path needs the buyer. At E the earlier stock's payout pays the members; a member above coverage publishes its chain before E |
| Hostile host | Double sale of one stock output (PS-3) | Second-spend guard; the buyer is always a signer |
| Hostile host | Retries a sale with a different fee, change or output order, withholds the first completed attempt, lets later sales build on the second, then publishes the first (review H1) | The guard binds S_k to the first txid a member partially signed; a second attempt with another txid is refused; nothing is built on S_{k+1} unless no other txid ever got this member's partial (C-15) |
| Hostile host | Publishes the leaf kickoff and stops, leaving a coinless K > 1 leaf frozen in a fee spike | The kickoff output's payout at E pays every leaf member (C-16); without it, coverage counts that frontier as 0 |
| Hostile host | Quotes a price, takes it, gives nothing | The price is taken only from payments received through the new channel (6.4), or, if paid up front, only after the buyer holds the tier's results |
| Hostile host with sockpuppet members | Sockpuppets and host sign a spend of the shared stock without the buyer | Impossible: the stock's key path includes every leaf member. The buyer's protection rests only on its own signature (1143/16) |
| Hostile host with sockpuppets | Publishes down to the frontier that pays the buyer least, then collects the sockpuppets' shares | Coverage is computed over every frontier, sockpuppets assumed (1242/1); credit above it only with a reserve coin and a published chain (C-5) |
| Hostile host with sockpuppets | Sockpuppets buy the whole stock first, so a real member's helper share is small and its own purchases impossible | Liveness only. The member sees its leaf's stock and coverage before joining and can set a minimum coverage in its conditions |
| Hostile host | Publishes a pre-signed "redistribution" of a chain output early | None is ever signed (PS-6) |
| Hostile buyer | Never pays | Price from first receipts: it pays only if it uses the room; the host can stop selling to it |
| Hostile buyer | Signs a sale, then refuses to sign the partner's sales | Liveness; partner's fallback is rotation or an on-chain channel (PS-10) |
| Hostile leaf member | Goes silent so the stock is frozen | Liveness for the host (SA-10); the silent member collects only its 1/K share of the last stock at E |
| Third party | Pins the step's anchor | TRUC bounds the pin (`spec/exit.md` 5.5); with no relative deadline a pin only delays, and the member has until E |
| Tower operator | Withholds the forward step | Only matters for a member above coverage who is offline near E; two towers of different operators recommended (`spec/watchtower.md`), and the wallet publishes its own chain when above coverage |

## 9. Spec changes

| Spec, section | Change |
|---|---|
| New `spec/sale.md` | The sale: purpose 2, kinds in 320 to 383 (`sale_quote_request`, `sale_quote`, `sale_accept`, `sale_cancel`; numbers at spec time), the step's bytes, the payouts, helper channels, `max_chain`, the price models, the member's checks, vectors. K ≥ 2 only |
| `spec/exit.md` 3.1 | For K > 1 leaves, a payout at E on the output into the leaf kickoff (C-16), **blocked**: PR #215 (draft 2) proposes the kickoff payout for one-member leaves only, and states the payout invariant that a creation-time payout under K > 1 leaves with sales breaks. Another fix for M2 is needed here. In a factory with `sales_enabled`, the leaf's stock output has **no script path** (key path of every leaf signer, payout at E only); the 144-block host path stays only for one-member leaves, whose spare the default terms keep at its minimum (C-13) |
| `spec/safety-rule.md` 4.2 | Replace "Not specified yet" with the sale's rules: second-spend guard bound to one txid per stock output from the first partial (C-15; the close's retry rule of `spec/close.md` 6.5 explicitly excluded); no pre-E spend of chain outputs other than the step, commitments and a whole-factory close or rotation; no script path on a stock output; coverage; credit above coverage only with a second copy and a reserve coin |
| `spec/safety-rule.md` 5, 6, 7 | Owed row for a sale (unchanged balances; the new channel at 0); exit value with several channels and a chain; exit time with L more transactions |
| `spec/safety-rule.md` C-rows | New check rows for purpose 2 (rebuild, own outputs, stock bound, stock script has no script path, step fee > 0, chain length, coverage) |
| `spec/signing-round.md` 14.1 | Replace with the sale tier |
| `spec/exit.md` 1.1, 4.4, 7 | Scope in; spend rules for chain outputs; the above-coverage publish deadline; paths SA and PS in section 7; open point 36 closed as "no poison on advanceless trees" |
| `spec/channel.md` | Several channels per member; per-channel key pairs (amend CN-3a); the commitment-0 exchange for a sale |
| `spec/payment.md` PM-2 | First step: one channel per payment; a payment larger than the room of any one of the member's channels is refused (choice C-6). Splitting one payment across a member's channels (local multipath, 1143/16; the lift of S2-D8 in `06-wider-lightning.md`) is a later step, after sales work |
| `spec/watchtower.md` | A blob kind "forward step" with its trigger (PS-12); WT-7's reserved poison kind stays reserved |
| `spec/terms.md` | Sale terms: `sales_enabled`, `leaf_members` (K ≥ 2 when sales are enabled), `max_chain`, price (base and proportional), helper reward, minimum stock. `S_spare` no longer applies to sale stocks |
| `spec/journal.md` | Records: stock bound to a txid (written before the partial leaves), sale attempt, step held, step copied, step credited, coverage snapshot |
| `spec/local-api.md` | "Raise my limit": quote, accept, progress; coverage beside the balance; attention codes `sale_unprotected` (no second copy yet), `above_coverage` |
| `spec/messages.md` | The sale messages |
| `docs/DESIGN.md` 7 | Stop calling the one-member leaf "pseudo-Spilman" |

## 10. Options and recommendation

- `[CRITICAL] C-1 H1: no host-alone path on a stock output — designer: 1143/16 gives the stock or(L&CLTV) at the tree's timeout plus a burn; 1242/1 lines 722-731 draw or(L&CSV), safe there only because a timed layer and its poison sit above (lines 236-237), and line 615 says under the inversion "LSP-unilateral L outputs are split among clients"; path audit PS-4 and the independent check's H1: a relative host path lets the host claw back every channel sold after step k unless the buyer confirms the next step in time — options: (a) keep CSV, with forward-step publishing by wallet and tower inside a sale watch interval (this file's draft before the check); (b) a long CSV ≥ W; (c) CLTV ≥ E; (d) no host path at all, payouts at E only — choice: (d). Gazpacho has no timed layer and no poison, so 1242/1's protection is absent; (a) and (b) leave a coinless buyer racing fees and its own uptime; (c) at E only races the members' payout under the inversion and adds nothing. The cost: the host cannot sweep a stock left on chain by a forced exit (SA-6, SA-10) and loses it to the members at E unless they co-sign; that is the inversion's intended pressure, bounded by the last stock in each leaf — revisit if timed levels with poison are ever built (feature 3).`
- `[CRITICAL] C-2 The poison on chained steps (PS-6) — designer: poison answers replaced Decker-Wattenhofer states (1242/1); superscalar.win: a redistribution per stale leaf state; the import: a poison of the spare behind a revealed secret (exit.md open point 36) — options: (a) no poison, protection by refusal to co-sign a second spend plus the step held by the buyer; (b) a per-step poison; (c) the burn of 1143/16 — choice: (a); a chained ancestor is never stale, so (b) fires on honest exits and pays the change stock to whoever publishes first; the member refuses to sign any pre-E spend of a chain output other than the step, the commitments and a whole-factory close or rotation — revisit when timed levels are built (feature 3), where the poison returns for replaced states only.`
- `[OPTIONS] C-3 The burn transaction — designer 1143/16 lines 248-290: an OP_RETURN burn of the whole stock at the timeout, against a host that will not bump a 0-fee step — options: adopt; adopt only for 0-fee steps; not adopt — choice: not adopt while every step carries its fee at R (a C-row refuses a 0-fee step) and the stock has no host path; the members' payout at E already makes withholding the newest state cost the host its stock, and pays members rather than miners. Adopt the burn if 0-fee steps are ever allowed — revisit then, or with feature 3.`
- `[DEVIATION] C-4 One-member (K = 1) sales dropped from the real 1.0 — designer: a one-client construction is "pointless" (1242/1 line 452); wide leaves of k² clients with k sub-factories of k (lines 713-735); this file's draft before the check put K = 1 first — options: (a) K = 1 first, then K > 1; (b) K > 1 only; (c) both — choice: (b), as the independent check recommends. A K = 1 stock can only ever become that member's room, so a bigger channel at the next rotation (feature 4, RL-C5) gives the same room with no chain, no longer exit and no new key. The deviation from our own earlier plan, not from the designer, is that K = 1's advantages (no online partner, no sockpuppet risk) are given up; members who want them choose a factory without sales and resize at rotation — revisit if hosts report that rotation-day resizing is too slow for members who outgrow a channel mid-month.`
- `[OPTIONS] C-5 A sale that would put the member above coverage — designer: limited coverage by default, unlimited with an on-chain reserve (1242/1, 1242/2) — options: refuse; allow with a warning; allow only with a reserve coin of the member's own — choice: allow only with a reserve coin the wallet sees on chain and sized for the member's path and chain at a stated fee rate, and a second copy of the step; otherwise cap the sale at coverage, or refuse (fail closed) — revisit after the owner's view on coinless members above coverage.`
- `[OPTIONS] C-6 Local multipath across a member's channels — designer: "the LSP and client now have to implement local multipath" (1242/1) — options: (a) host splits an incoming payment across the member's channels; (b) one payment, one channel, refuse larger; (c) rotation merges channels — choice: first step: one channel per payment; a payment larger than the room of any one of the member's channels is refused. Splitting one payment across a member's channels (local multipath, the lift of S2-D8 in `06-wider-lightning.md`) is a later step, after sales work; rotation always merges channels — revisit when members report refused payments.`
- `[OPTIONS] C-7 Pricing — designer: per upgrade, fixed by feerate futures; a monthly maintenance fee waived for high balances (1242/2) — options: (a) per sale, taken from the first receipts in the new channel (LSPS2-like); (b) per sale, paid up front after the buyer holds the results; (c) at rotation only, as a bigger capacity in the next rung; (d) a monthly subscription — choice: (a) by default and (c) always available: neither can make a member pay for room it did not get; (b) allowed when the member opts in, since it then holds the signed step first — revisit with the owner's fee decision (register rows 7, 160).`
- `[OPTIONS] C-8 Atomic pay-and-advance — designer: PTLC pay-for-signature (1242/1), not available on Lightning today — options: PTLC (wait for it); pay after the results are held, route after payment; price from first receipts — choice: price from first receipts (no money moves before the room exists and is used) — revisit when PTLCs reach the host-node adapters.`
- `[OPTIONS] C-9 Purchase limits — designer: "bounded anyway by how much money the LSP can put in the factory" (1242/1) — options: no limit; max_chain per leaf; a per-member cap in the terms — choice: max_chain = 6 per leaf per factory life (each step adds A blocks to every payment deadline and a transaction to the exit), plus the host's own per-member cap — revisit after measuring exit cost at depth 3 + 6.`
- `[OPTIONS] C-10 Helper reward — designer: a fraction of the price, or free room (1242/1) — options: none; a fraction; free room as a helper channel — choice: free room as a helper channel, a term of the factory, at least 546 sat when given — revisit if helper channels make chains too long (each helper channel is another output, not another step).`
- `[DEVIATION] C-11 No cut-through of chains inside a factory — designer: cut-through when the parent node can be replaced (1143/16, 1242/1) — options: a timed level at the leaf for cut-through; cut-through only at rotation — choice: rotation only, since trees are advanceless (owner decision 9) — revisit with feature 3.`
- `[UNCLEAR] C-12 Sale-channel keys — spec/channel.md CN-3a binds one key pair to one channel output — options: a fresh hardened key pair per bought channel; reuse the seat's factory key — choice: fresh pair per channel (one key, one output) — revisit never.`
- `[OPTIONS] C-13 Spare liquidity in one-member leaves (finding M7) — spec/exit.md 3.1: a spare output in every leaf, payout at E to the member, host alone after 144 blocks — options: keep a host-chosen spare; minimise it by default; drop the output — choice: in a factory without sales the default terms set the spare to the minimum the payout rule needs: none (no output) where the leaf builder allows it, otherwise the least amount whose payout clears 546 sat after fee and anchor (546 + 253 = 799 sat at 0.1 sat/vB) [I: to confirm against the builder]. With nothing to sell, a spare is host capital locked for the factory's life whose only effect is a larger member payout at E — revisit if the spare is given another use (for example funding rotation).`
- `[UNCLEAR] C-14 Coverage above the leaf — the independent check and this file compute the leaf's frontiers; upper frontiers pay at least as much in a tree of equal leaves — options: assume; compute every frontier in the wallet — choice: compute every frontier, never assume; the table in 6.3 shows leaf frontiers only — revisit never.`
- `[CRITICAL] C-15 One successor txid per stock output for life (review of draft 1, H1) — designer: "The transaction output can only be spent exactly once … by simply not co-signing a spend" (1242/1); 1143/16: refuse "a transaction that spends an already-used liquidity stock UTXO"; spec/close.md 6.5 lets a retry change the host's output and fee — options: (a) close.md's retry rule (draft 1); (b) bind S_k to the first txid this member partially signed, from the moment the partial leaves; (c) allow retries only before any partial — choice: (b), with (c) as its consequence: a retry is allowed only while no partial is out; after that only the same txid. Under (a) the host withholds attempt 1, completes attempt 2 with another fee or order, lets later sales build on S_{k+1}(v2), then publishes attempt 1 and voids every later step and channel. Cost: a withheld attempt freezes sales from that stock until rotation or E (liveness, never money) — revisit never.`
- `[CRITICAL] C-16 The leaf kickoff's output in K > 1 leaves, a BLOCKER for shared-leaf sales, in the receiving-room phase of 1.0 (2026-12-10; reviews revkicka M2 and revkickb M2 of PR #215; draft 2 of this choice) — a payout with lock time E, once signed, cannot be revoked by re-signing. With sales under it, a creation-time kickoff payout pays creation shares at E: A buys 150,000 of a 200,000 stock, the host stops after the leaf kickoff (or B is its sockpuppet), and at E the kickoff payout pays A 200,255 where the sale state would pay it 274,616 (B 124,616), so B gains 75,639 (`tools/spec-vectors.py` AC6, case 3) — options: (a) sign it anyway, the draft 1 choice, now withdrawn: it breaks `spec/exit.md` 3.1's payout invariant; (b) no payout, count that frontier as 0 in coverage, so every credit above it needs C-5's reserve coin (M2's freeze for the coinless buyer); (c) a revocable or ordered payout on that output (the designer's 1143/13 revocation secret, a poisonable payout, or a Decker-Wattenhofer-ordered construction), re-signed in each sale round — choice: none yet. Sales in K > 1 leaves are blocked until (c) is designed and reviewed, or the owner accepts (b) — revisit before any K > 1 sale is specified for code. The upper tree payouts need the same check once a sale changes any state under them.`

## 11. Tests and signet proofs

**Unit and simulator** (each asserts amounts, txids and who can spend):
- V-SA-1 to V-SA-4: vectors for a K = 2 step, a K = 2 step with a helper, the payouts, and the step at the TRUC size bound; the amounts of section 6.2 exactly.
- Stock script: every S_k's output key is the leaf signers' aggregate with no script path; a builder given a script tree for a stock output is refused; a 0-fee step is refused by the C-row.
- Second-spend guard: a host that offers a second spend of a used S_k is refused; nothing released; the first step's txid unchanged; the guard survives a restore. The bound record is in the journal before the partial is sent (crash between the two: the restart still refuses another txid).
- Coverage: the wallet's coverage for the example equals 176,733 for A and 174,616 for B with C-16 (a), and 0 for both with C-16 (b); sale 2 without a reserve coin is capped at 74,616 under (a) and refused under (b).
- PS-6 invariant: no transaction in any member's held or exposed set spends a chain output before E except the step, a commitment, or a whole-factory close or rotation (model check, path audit section 7, I9).
- Crash at every point of the sale round: exposure record present iff a partial was released; no credit before results.

**Regtest** (needs GZ_BITCOIN_BIN):
- R-SA-1: K = 2, the two sales of 6.2, then E at each frontier of 6.3 in turn (a fresh chain per run): every payout pays exactly the row's amounts.
- R-SA-2 (PS-4 attack): the host publishes down to S₁ and stops. The host's wallet holds no transaction that spends S₁ other than P₂ and S₁'s payout at E (asserted by scanning every record). (i) B's balance within coverage: at E B is paid exactly 174,616. (ii) B above coverage with a reserve coin: B publishes P₂ before E − (n + L + 1)·A − M; at E, with its channels still open, B is paid 221,733 (both capacities plus its S₂ share), at least its balance.
- R-SA-3: forced exit of a buyer with a chain of 6: every channel's balance on chain; the host's fees equal the sum of the steps' prepaid fees and children; the last stock is unspent until E and then paid equally to the leaf's members.
- R-SA-4: restore from a backup before the last step; the tower's copy restores it; balances unchanged.
- R-SA-5 (review H1, retry attack): attempt 1 of P₁ gets every partial and the host withholds it; attempt 2 differs only in fee (18 sat instead of 17), then, in a second run, only in output order. Assert: every member refuses attempt 2 and releases nothing; S₀'s only partially signed spend is attempt 1's txid; when the host later completes and publishes attempt 1, the next step P₂ built on its S₁ confirms with the expected txid, and every channel's balance is unchanged.
- R-SA-6 (C-16, **blocked** until C-16 is decided): K = 2; the host publishes the leaf kickoff and stops; at E the kickoff output's payout pays A and B exactly 200,255 each. To be added with C-16's fix: after A buys 150,000, no transaction that the members hold can pay A less than its capacity at E.

**Signet milestone:** one factory of 4 members in two leaves of K = 2, two sales in each leaf, one PS-4 attempt in which an above-coverage member publishes its chain, all coins recovered and logged in FUNDS.md.

## 12. Dependencies

- **Design 2 in code** (payouts on every shared output, `docs/design-2026-12/DESIGN-2-BUILD.md`) and the **channel engine** (`spec/channel.md`, Slice 2).
- **Shared leaves (K ≥ 2)** in the tree builder, with key-path-only stock outputs.
- **The tower** (`spec/watchtower.md`, PRs #184, #196) with a new blob kind.
- **Feature 4 (rotation):** merges chains, recovers the stock, and is where one-member leaves buy room.
- **Feature 3 (timed levels):** only if poisons or in-factory cut-through are ever wanted.
- **Feature 6 (wider Lightning):** local multipath.
- **Feature 8 (phone wake):** leaf partners must be woken.
- Owner decisions: 5 (sales as new channels), 9 (advanceless), the fee decision (rows 7, 160).

## 13. Effort estimate

SAFE lane throughout (transaction building, the safety rule, the signer, the tower's blob logic).

| Piece | Builder-days |
|---|---|
| `spec/sale.md` and the spec edits of section 9, two reviews | 8 |
| Shared leaves in the tree builder, key-path-only stock, the spare minimum (C-13) | 5 |
| Builder and checks for the step and its payouts (signer side, C-rows), vectors | 8 |
| One-txid guard: journal record before the partial, restore, refusal paths (C-15) | 3 |
| Leaf kickoff payout for K > 1 leaves (C-16; **blocked**, see C-16), in the tree builder and the creation tier | 2 |
| Sale round in the round engine (purpose 2), host, buyer and partners | 7 |
| Channel engine: several channels per member, per-channel keys, commitment 0 inside the round; owed, exit value and exit time summed over several channels and a chain | 9 |
| Coverage over every frontier, the reserve-coin check; local API; screens | 6 |
| Helpers, partner wake, on-chain fallback channel | 5 |
| Tower forward-step blob, watcher bundle | 3 |
| Tests: unit, simulator, regtest R-SA-1 to R-SA-6, signet milestone | 12 |
| **Total** | **about 68** (draft 1 said 58; the review judged that optimistic) |

## 14. PROPOSED (2026-12-10, `docs/design-2026-12/REAL-PAYOUT.md`): coverage, the payout invariant and the leaf kickoff's output

**PROPOSED, not in force, for two reviews and the owner.** Appended rather than edited in place, so that it does not touch text that the open PRs #215 and #222 also change. Where it differs from sections 6.3 and 10 above, this section is the proposal.

**14.1 The payout invariant for shared-leaf sales, in the receiving-room phase of 1.0 (D-realpayout-1, CRITICAL).**
- **Why #215's invariant cannot govern sales.** #215 states it in `spec/exit.md` 3.1 and `safety-rule.md` C8 (`8926cab6`): sign a payout only if it pays each member at least what any later state pays it at E. With sales, it refuses every sale, not only C-16's payout. The creation-time payouts above the leaf (the funding distribution, every upper output) pay the creation split, and a buyer is owed more after a sale. In 6.3, B is owed 221,733 at the P₂ frontier against the 200,381 that the payout of the output into the leaf kickoff pays it. The designer accepts exactly that as limited coverage (1242/2:315-337).
- **For sales it is replaced by two rules:**
  - **I1, coverage.** This file's 6.3 and C-5. A member refuses credit above the least it is paid over every frontier on its path (by E unless the owner adopts 14.2's option), unless it holds its own reserve coin and keeps the deadline E − (n + L + 1)·A − M.
  - **I2, ordering.** A payout may spend an output only if it cannot become valid less than W blocks after the pre-signed transaction it competes with, wherever that transaction can be forced to confirm after E.
    - In this file's fixed leaf nothing above a chain can be forced past E by more than its one-block locks, so I1's deadline covers the race and every payout here keeps nSequence 1.
    - Under a timed leaf (`03-timed-levels.md` section 15), the floor on the leaf kickoff's output needs nSequence d_max + W, and every end-date payout whose output a pre-signed transaction other than a channel's or a poison also spends (each sub-factory output, each stock) needs nSequence W.
    - This is D-inversiondeep-5 of PR #222 at `777d75c6` in substance.
- **Fail closed until the owner accepts I1 + I2.** `KICKOFF-PAYOUT.md`:143 forbids any payout on an output "whose split a later state can change". By 14.1 that includes the upper payouts once a sale exists, so until then **no K ≥ 2 sale is signed**, and no payout stands on a timed leaf's kickoff output.
- **For the first milestone (1.0.0).** #215's invariant stays: with K = 1 and nothing ever replaced, it is equivalent to I1 + I2. It is for that milestone only (its milestone marker belongs on #215's text in `spec/exit.md` 3.1): in the real 1.0, I1 + I2 replace it.

**14.2 Coverage stays by-E; the loss-only reading is an owner option (D-realpayout-2).**
- **The default does not change.** 6.3's reading stands: without C-16's payout, the "leaf kickoff only" row pays 0 by E, so coverage is 0 and every sale needs C-5's coin. This is also PR #222's reading at `777d75c6`. It holds until the owner answers `REAL-PAYOUT.md` section 10, question B (fail closed).
- **The option put to the owner (loss-only).** Nothing but the leaf transaction can spend that output: there is no host path (C-1), and C5 makes it key-path only. Once the leaf transaction confirms, the member is paid by the rows below it, which are already in the minimum. So the frontier is a delay of settled balance, not a loss, and coverage could count loss frontiers only, with the by-E guarantee and the worst-case wait shown apart. Then C-16 option (b) no longer forces a reserve coin on every buyer (B 174,616, sale 2 up to 74,616 in 6.3).
- **Why it is only an option.** It loosens a member-side safety check, and it is safe only while the classification is right. Under a timed leaf it also needs the lock W of 03 section 15 on the payouts below the version; without it, credit held in a sub-factory or its steps races a payout at E after a late version (#222 `777d75c6`; revinva R2-M1, R3-M1, revinvb H2). The frontier counts 0 again whenever the held records contain any other spender of the output: a payout on it below nSequence d_max + W, a host-alone path, or an end-date payout below the version without its lock W. Test RP-11 pins both readings and that list.

**14.3 C-16 for this file's fixed leaf.**
- **Under I1 + I2, option (a) is safe.** That is a payout at E on the leaf kickoff's output (lock time E, nSequence 1) for K > 1 leaves. Its only race is one block (the leaf transaction's nSequence 1), and I1's deadline covers it. INVERSION-PLACEMENT (PR #222) reads it as the designer's timeout-sig-tree rule for a fixed leaf (1242/1:351, :971).
- **What it costs in coverage.** It tightens coverage only by fees: 200,255 against the 200,381 above it in 6.3.
- **So the block in C-16 (as #215 edits it)** comes from #215's invariant, which also blocks every upper payout (14.1). It lifts if the owner accepts I1 + I2.
- **It MUST NOT be carried into a timed leaf.** There it races the leaf's relative lock (REAL-PAYOUT.md 3 (a0); reviews revinva M1, revinvb H1). `03-timed-levels.md` section 15 decides that output.

**14.4 Tests (to write first, `REAL-PAYOUT.md` 8).**
- **RP-2.** Under #215's invariant, the payout of the output into the leaf kickoff is refused after sale 2 (B: 200,381 against 221,733). Under I1 + I2 it is accepted, with B's coverage 174,616 and sale 2 capped at 74,616 without a reserve coin.
- **RP-11.** Coverage classification, 6.3's example after sale 1 carried into a timed leaf: by-E by default (A = B = 0, any sale by a coinless B refused, nothing signed); with the owner's loss-only term, A 199,871 and B 174,616 exactly, sale 2 of 74,616 accepted and 74,617 refused; the frontier counts 0 again when any other spender of the output, a host-alone path, or an unlocked payout below the version is held.
- **R-SA-2 (i) and (ii)** are unchanged.

**14.5 Decisions.** D-realpayout-1 (CRITICAL, the invariant), D-realpayout-2 (OPTIONS, coverage: by-E by default, loss-only put to the owner), D-realpayout-3's 02 part (C-16 (a) kept for the fixed leaf), and D-realpayout-8's 02 part (end-date payouts here keep nSequence 1; the lock W is for a timed leaf only), in `REAL-PAYOUT.md` 9. PR #222 at `777d75c6` agrees with 14.1's I2, with 14.3, and with 14.2's default (its option (b) counts the frontier as 0).
