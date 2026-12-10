# 3. Timed (Decker-Wattenhofer) levels and layer updates

Design proposal, draft 1, 2026-12-10. Not in force. For review before any spec or code.

**Status in one paragraph.** Gazpacho's trees are advanceless (owner decision 9, 2026-11-12): every interior level is fixed, nothing in the tree is ever replaced, and so no old tree state, no race between states and no poison exist. The designer's construction has timed (Decker-Wattenhofer, "DW") levels: state transactions with decrementing relative locks that can be replaced off chain. The question for the full product is whether the designer's **pseudo-Spilman** version still needs them once sales (feature 2) and the ladder (feature 4) exist. This document says what timed levels would add (moving stock between leaves, cutting long sale chains short, changing a factory without a rotation), what they cost (days added to every exit and to every incoming payment's timelock, old states that must be poisoned, a member above its coverage left with under a day of safe absence, every channel signed on every live state), Draft 1 recommended none at all. After the independent check of the full scope (2026-12-10), this version recommends **at most one timed layer, in the designer's own shape**: the leaf state transaction that hosts K > 1 pseudo-Spilman sub-factories (1242/1, "Pseudo-Spilman Factories At Leaves"), built **only together with K > 1 sales** (feature 2), never alone, and in the real 1.0 after K > 1 sales work. Every level above it stays fixed, as the designer allows ("Beyond a few layers away from the leaves, we could entirely remove state transactions"). The layer's cost in payment timelocks is shown on the join screen as part of the account-limit terms. The monthly rotation still does every refresh above the leaf.

---

## 1. What it is and why

A timed level is a tree level whose transaction can be replaced off chain by a newer version with a shorter relative lock time (nSequence). If an old version is published, the newer one, being able to confirm sooner, wins, provided someone publishes it in time. Chaining several such levels multiplies the number of updates ("4 x 4 x 4 = 64 state changes", 1242/1).

What a timed level lets a factory do that an advanceless one cannot:

1. **Move the host's stock between leaves.** When a leaf's stock runs out, the host can re-split the stock of several leaves by updating the level above them, waking only the members under it.
2. **Cut through a sale chain.** A leaf that has had many sales (feature 2) can be replaced by one fresh leaf with the bought channels folded into fewer outputs, so exits stay short.
3. **Change a factory without a rotation.** Capacities, stocks and even membership under a level can change in place.

Who gains: the host (capital efficiency between rotations) and heavy buyers of room (shorter exits). Who pays: every member under the level, in exit time, in payment timelocks and, for members above coverage, in safety margin.

**The shape proposed for the real 1.0.** One leaf state transaction of k² members (k = 2: four members) whose outputs are k pseudo-Spilman sub-factories of k members each plus the host's stock, as 1242/1 draws it. A sale is a chain step inside a sub-factory (feature 2); when a sub-factory's stock runs low, or its chain gets long, the host updates the leaf state: it re-splits the stock among the sub-factories and cuts the chains through, waking only the k² members under that leaf. Point 3 above (changing a factory without a rotation) is **not** offered: membership changes only at rotation.

## 2. The designer's version

**The mechanism** (1242/1, "Decker-Wattenhofer") [V]:
> "For the initial state, the "state" transaction has an `nSequence` that is the maximum designed relative locktime. For instance, for a 4-state design, it would be reasonable to start with 432 blocks of relative delay."
>
> "The difference in `nSequence` relative locktimes should be large enough that it is reasonable to assume that, even in congestion situations, the latest state can confirm before the previous state could potentially be confirmed. Thus, the example above uses a step of 144 blocks between states."

**Alternating kickoff and state levels** (1242/1, "Tank, `A` Needs An Exit!") [V]:
> "The layers of "kickoff" transactions serve as a backstop, ensuring that a single participant doing unilateral exit only publishes O(log N) transactions, and not the entire O(N) tree."

**Old-state poisoning** (1242/1, "Old State Poisoning") [V]: the old state's channels go "entirely" to their clients and the stock is split among clients by a poisoning transaction that is "valid before the `CSV` condition is met", and "because each client has unilateral control of an output, any client can trivially CPFP the "poisoning" transaction." "Of note is that with nested Decker-Wattenhofer layers, only the rightmost state transaction (the one furthest from the funding outpoint) needs to have its output poisoned." "Another note is that because the poisoning is fixed, the protection it provides is limited."

**Why the leaves became pseudo-Spilman** (1242/1, "Pseudo-Spilman Factories At Leaves") [V]:
> "The advantage of using pseudo-Spilman at the leaves is that the pseudo-Spilman factory does not require an additional decrementing-`nSequence` layer. This lets us reduce the additional delay added by the Decker-Wattenhofer layers."
>
> "Keeping the total number of Decker-Wattenhofer layers is thus an important advantage, as a larger number of such layers impacts the public network, and reduces the ability of clients to receive from users that are distant (in terms of `cltv_delta`) from it."

In the same post the leaf itself is still drawn as a state transaction ("nSequence 432"), so that "if the leaf node needs to be updated anyway … the LSP can cut-through the state of the pseudo-Spilman factory".

**Fewer layers near the root** (1242/1, "Arity and Tree Structuring Decisions") [V]:
> "Beyond a few layers away from the leaves, we could entirely remove state transactions (i.e. those with decrementing `nSequence`s)."
>
> "Transactions that are not state transactions do not have a relative timelock, thus would not cause additional time delays in exit."

**The cost in payment timelocks** (1143/21) [V]: hosted HTLCs "have a minimum CLTV-delta that is equal to the current Decker-Wattenhofer `nSequence` state delay, plus any safety margin", and "for actual implementations, the timelock of the timeout trees would be active period + dying period … + maximum Decker-Wattenhofer delay." "I am currently wondering if the Decker-Wattenhofer delay can be mashed with the dying period, just as the Decker-Wattenhofer layers were mashed with the timeout-tree layers in SuperScalar."

**The fee attack on older states** (1143/13) [V]: with P2A on state transactions, an LSP can wait for "a high-fee period", let the client fail to bump the latest leaf, then "attaches a higher feerate to [the previous leaf node] via the P2A output". His answers: each newer state also gets a higher fee rate, and the `<secret> | L` stock script whose secret is revealed on update so clients can burn the old stock.

**Where the designer is silent:** how many states per layer to use; how a client checks that the host keeps its commitment current on every live state; what a client restored from an old backup does with layer states it never saw.

## 3. Where Gazpacho stands today

- **Owner decision 9 (2026-11-12):** "1.0.0 trees are advanceless … Timed levels and layer updates arrive with 1.1.0, together with liquidity sales. Extending a factory's life always means rotation to a new funding output; refresh in place is never used" (`docs/DESIGN.md` 7). Register row 116 records this as a deviation from the designer and from superscalar.win's production shape.
- **`docs/DESIGN.md` 7:** "each timed level adds 3 days to an exit, so in 1.0.0 every level is fixed"; "two-way trees are not used at size (27 days to exit at 512 members)".
- **`spec/safety-rule.md` 8:** the reasoning from the imported code (state i's delay is step × (states − 1 − i); a layer advance rewrites only the stock's script and the sequence numbers); without sales every old state is harmless (C4(a)); with sales a member above its capacity in an old state has R = one step, "about a day". **Not checked against the design posts or a simulator.**
- **`spec/safety-rule.md` 4.1 rule 3:** "An anchor under an old state of a timed layer cannot be retired … Its commitments are kept current for the factory's whole life." Safety-critical with timed levels.
- **`spec/signing-round.md` 14.3:** the layer-update identifier must not let a member learn another member's channel state.
- **Reserved:** layer update kinds 384 to 447, purpose 3, "`layer-update.md`; M4; Reserved" (`spec/PROTOCOL.md` 10); tower blob kind 3 for the poison (`spec/watchtower.md` WT-7).
- **The import** has the DW machinery (`dw_state.c`) and a poison of the stock behind a revealed secret that pays each member's factory key (`spec/exit.md` open point 36), which a restored wallet could not spend (R3).
- **Path audit of 2026-12-07** (local notes): PS-5 and PS-14 are the timed-layer paths, both N.

## 4. Transactions and who signs each

The one timed layer (the leaf state transaction) adds:

| Transaction | Input | Outputs | Signers | Lock time, nSequence | Fee |
|---|---|---|---|---|---|
| **State transaction, version v** of level ℓ | The output of the kickoff above it | Its children's outputs (as a fixed level's), and under the leaf the channels and stock | Every member under the level, and the host | Lock time 0; **nSequence = step × (states − 1 − v)** (e.g. 432, 288, 144, 0) | At R from the funding; designer 1143/13: newer states may carry a higher rate |
| **Payout at E** of each new output of version v | That output | As `spec/exit.md` 3.1 | Everyone under it | Lock time E | From the output |
| **Poison of version v** (signed when v is replaced) | Every channel output and the stock output **of version v's leaf transactions** (1242/1: "only the rightmost state transaction … needs to have its output poisoned") | Each channel output entirely to its member's `payout_script`; the stock split equally among the leaf's members; P2A | Everyone under the replaced version | Lock time 0, nSequence 1; valid as soon as its input exists, before the stock's CSV | From the poisoned outputs |
| **Commitments on every live anchor** | Each channel output of every version not yet impossible | As `spec/channel.md` | Host and member, by the channel engine | — | — |

The key property, which keeps the poison from ever firing on an honest exit (the path audit's PS-6): **every poison input is an output of a replaced state transaction**, and a replaced state transaction conflicts with its successor (both spend the same kickoff output). So a poison can only become valid if a replaced state is the one that confirmed. The member's check: refuse any poison whose input's transaction is not a state transaction of a version older than the current one of the same level.

The round: purpose 3; every member under the level signs the new state, every payout below it, the poison of the old version, and the channel engine re-signs every channel below on the new anchor (rule 1 of `spec/safety-rule.md` 4.1).

## 5. States and paths

| # | Path | Trigger | Who acts | End state | Worst loss: member / host |
|---|---|---|---|---|---|
| TL-1 | Layer update | Host wants to move stock or cut a chain | Everyone under the level signs | New version current; old version poisoned | 0 / 0 |
| TL-2 | Update fails after partials | A member stops | Members keep commitments on both anchors; paused until resolved (`spec/safety-rule.md` 4.1 rule 5) | Unfinished → retry or exit | 0 / 0 |
| TL-3 | Host publishes an old version | Host cheats | Anyone publishes the newest version within one step; or, if the old one confirms, fires the poison | Newest confirms, or the old one plus poison | Within coverage 0; above coverage, the excess / its stock and channel sides in that version |
| TL-4 | A member publishes an old version | Member cheats or a stale restore | The host publishes the newest within one step | Newest confirms | 0 / its fees; if the host misses the step, the poison pays the member the host's sides (the host's risk) |
| TL-5 | Fee attack on an old version (1143/13) | High fees; host bumps the old version through its P2A | Member bumps the newest, or fires the poison after | As TL-3 | A coinless member above coverage: the excess |
| TL-6 | Member away for more than one step while above coverage | — | — | Old version may win | The excess (`spec/safety-rule.md` 8: R = one step) |
| TL-7 | Restore from before a layer update | Restored wallet holds an old version | Merge copies (tower holds every poison and the newest version) | As TL-3 if copies are complete | Up to the excess above the old version's coverage if no copy |
| TL-8 | Exit through timed levels | Member leaves alone | Publishes the path; each timed level waits its current delay | Balance less fees | Time: up to step × (states − 1) per level |
| TL-9 | Payment arriving close to a timed level's delay | Incoming HTLC | Host must go on chain early | Payment claimed on chain or failed | As `spec/exit.md` P-1, with the larger delta |
| TL-10 | Last state reached (nSequence 0) | No more updates in this level | Only rotation or a higher level's update | — | 0 / 0 |

## 6. Accounting to the satoshi

**The poison, the designer's example in sats** (0.1 sat/vB). One leaf, members A and B, channels 100,000 each, stock 200,000. Version 0 is replaced by version 1, in which A bought 150,000 of room from the stock (by updating the leaf, not by a chain step), so version 1 has C_A = 250,000 capacity, C_B = 100,000, stock 50,000.

If the host publishes version 0 and it confirms, the poison of version 0 spends version 0's three outputs: inputs 100,000 + 100,000 + 200,000 = 400,000 (ignoring the outputs' payout reserves for clarity). Its outputs: A 100,000 (all of C_A in version 0) + 100,000 (half the stock) less A's share of the fee; B the same. With two key-path inputs more than a payout, a poison of 3 inputs and 2 P2TR outputs plus a P2A is about 68 + 2·57.5 + 86 + 13 ≈ 282 vB [I], fee 29 sat at 0.1 sat/vB. So 400,000 − 29 − 240 = 399,731 is shared: A ≈ 199,865, B ≈ 199,866 (remainder rules as #508), 240 to the anchor, 29 to the fee.

- If A's balance in version 1 was at most 199,865, A loses nothing; the host loses its sides of both channels and the whole stock: the deterrent.
- If A's balance was 240,000, A loses about 40,135. If B is the host's sockpuppet, the host's net is +B's 199,866 − (B's channel side and half stock it had anyway) − the fees. This is the designer's "limited deposit insurance": A's **coverage** in version 0 is about 199,865.

**Exit time.** With one timed level of 4 states at 144 blocks, a member's exit waits up to 432 more blocks (about 3 days on mainnet) and every incoming payment's `min_final_cltv_delta` grows by the current delay (up to 432) on top of `spec/exit.md` 4.4's (n + 1)·A + (B − 1) + M. At two levels it would be 864 blocks, which is why only one is proposed.

**The join screen.** The account-limit terms state the added delay in plain words, for example: "This host's leaves can be updated up to 3 times. Payments to you need up to 432 more blocks (about 3 days) of timelock, and a lone exit can take up to 3 days longer." The number shown is step × (states − 1) from the frozen terms; it falls as the layer's state advances, and the wallet shows the current value.

**Host capital.** The placement of E (`spec/exit.md` 4.4) must grow by the slowest live delay on any path, so each rung's capital is locked about 3 more days per timed level [I].

## 7. What must be online when

| Who | When |
|---|---|
| Every member under a level | For each update of that level |
| Host | At least once per step (144 blocks), to answer an old version with the newest (TL-4); designer: "if the LSP has a high-enough uptime" |
| Member above coverage, or its tower | At least once per step, with a fee coin (TL-3, TL-5) |
| Member within coverage, or its tower | Once per watch interval, as today (the poison is a deterrent only) |
| Tower | Holds the newest version of every level and every poison (blob kind 3) |

## 8. Threat model

| Attacker | Attack | Answer |
|---|---|---|
| Hostile host | Publishes an old version and bumps it in a fee spike (1143/13) | Newest version by the member or tower; poison; members above coverage need a coin |
| Hostile host with sockpuppets | Sockpuppets share the poison and dilute a real member's share | Coverage shown; above it a reserve coin (1242/1) |
| Hostile host | Stops keeping a member's commitment current on an old anchor | Rule 3 of `spec/safety-rule.md` 4.1: the member refuses any channel update not signed on every live anchor |
| Hostile member | Publishes an old version to fire the poison and take the host's sides | Host's uptime within one step; this is the host's risk |
| Restored member | Publishes an old version by mistake | `spec/safety-rule.md` 9: a restored wallet publishes no state of its own; copies merge |
| Third party | Pins the newest version | TRUC bounds; the poison remains |

## 9. Spec changes (with K > 1 sales)

| Spec, section | Change |
|---|---|
| New `spec/layer-update.md` | Purpose 3, kinds 384 to 447, the update, the poison, vectors |
| `spec/safety-rule.md` 4.1, 7, 8 | Rule 3 with a bound on live anchors; exit time with delays; section 8 checked against the posts and a simulator before it governs anything |
| `spec/signing-round.md` 14.3 | The identifier with per-member digests |
| `spec/exit.md` 3, 4, 7 | State transactions, poison, delays in every formula, paths TL-1 to TL-10 |
| `spec/channel.md` | Commitments on every live anchor; `min_final_cltv_delta` with the delay |
| `spec/watchtower.md` | Kind 3 (poison) and the newest version of each level |
| `spec/terms.md` | `leaf_states` (2 to 4) and `step_blocks`; no `timed_levels` count, since only the leaf may be timed; the join screen's wording of the added delay |
| `spec/exit.md` open point 36 | Poison outputs pay each member's `payout_script`, not its factory key |

## 10. Options and recommendation

- `[DEVIATION] TLV-1 At most one timed layer — designer: alternating kickoff and state levels, the leaf a state transaction hosting pseudo-Spilman sub-factories so chains can be cut through (1242/1); state transactions removable "beyond a few layers away from the leaves" (1242/1) — options: (a) none, rotation does every refresh (draft 1's choice and owner decision 9 for the current scope); (b) one timed layer, the leaf state transaction over K > 1 sub-factories; (c) the full alternating shape — choice: (b), following the independent check of 2026-12-10: it is exactly the designer's 1242/1 leaf shape, lets the host move stock between a leaf's sub-factories without waking the whole factory, and costs one added delay of at most 432 blocks; every level above stays fixed (the deviation from (c)). Draft 1's objection still holds in part and is recorded: with a 30 + 3 ladder rotation already cuts chains monthly, so the layer earns its cost only if sub-factories run out of stock between rotations — revisit if signet data show stock never runs out before rotation (then drop the layer), or that one layer is not enough (then the owner decides on a second).`
- `[OPTIONS] TLV-2 When — independent check: one layer, only with K > 1 sales, never alone — options: with K = 1 trees; with K > 1 sales; alone — choice: only with K > 1 sales and introduced in the same release, after K > 1 sales work on fixed leaves; with K = 1 the layer has nothing to re-split ("all the money the LSP has in the construction can only go to that client", 1242/1) — revisit never.`
- `[OPTIONS] TLV-7 Showing the cost — designer: hosted HTLCs need "the current Decker-Wattenhofer nSequence state delay, plus any safety margin" (1143/21) — options: hide it in the timelock; show it — choice: show the added delay on the join screen as part of the account-limit terms, and the current value in the wallet — revisit never.`
- `[CRITICAL] TLV-3 The poison must never spend a current output — path audit PS-6; designer: only replaced states are poisoned (1242/1) — options: per-step poison (superscalar.win); poison only of replaced state transactions — choice: only of replaced state transactions, checked structurally by the member (its input's transaction must be an older version of the same level); never a poison on a pseudo-Spilman chain step — revisit never.`
- `[OPTIONS] TLV-4 The poison's destination — import: each member's factory key (exit.md open point 36) — options: factory key; payout script — choice: payout script (R3 makes old factory keys unreachable after a restore) — revisit never.`
- `[OPTIONS] TLV-5 Burn versus redistribution — designer 1143/16 burn (OP_RETURN), 1242/1 redistribution to clients — options: burn; redistribute — choice: redistribute (1242/1, the later post), which gives members an incentive to bump it — revisit never.`
- `[UNCLEAR] TLV-6 spec/safety-rule.md section 8 is reasoning from the imported code only — options: trust it; verify against the posts and a simulator first — choice: verify first; nothing builds on it until a simulator test reproduces each claim — revisit when the layer is specified.`

## 11. Tests and signet proofs

- Simulator: TL-3 with the host publishing every older version in turn: the newest confirms first when published within one step; otherwise the poison pays exactly the amounts of section 6.
- Simulator: rule 3: a channel update not signed on every live anchor is refused.
- Model check (path audit section 7, I9): no poison is valid against a chain where every published level is its newest version.
- Regtest: TL-5, the fee attack, with a coinless member within coverage (loses nothing) and above coverage (loses exactly the excess unless it holds a coin).
- Regtest: exit through one timed level: the delay equals the current version's nSequence exactly.
- Regtest: a leaf update re-splits the stock between two K = 2 sub-factories and cuts a chain of 3 sale steps into one channel each; every balance is carried exactly.
- Signet: one factory with K = 2 sub-factories under a timed leaf, two updates, an old version published and answered.

## 12. Dependencies

- Feature 2, K > 1 sales on fixed leaves, working first: the layer is built after it and ships with it.
- Feature 4 (rotation): does every refresh above the leaf.
- The tower (blob kind 3).
- Feature 6: the added `min_final_cltv_delta` affects receiving from the wider network.

## 13. Effort estimate (one leaf layer)

SAFE lane: transaction building, the safety rule, the exit engine, the tower's blobs.

| Piece | Builder-days |
|---|---|
| Verify `spec/safety-rule.md` 8 against the posts and a simulator | 5 |
| `spec/layer-update.md`, spec edits, two reviews | 10 |
| Leaf state transaction, cut-through into sub-factories, poison builder and checks, vectors | 10 |
| Layer-update round (purpose 3) for the k² members of one leaf, privacy-preserving identifier | 6 |
| Channel engine: commitments on every live anchor (at most 4 per channel) | 8 |
| Exit engine and watch: delays, poison firing, tower kind 3; join-screen delay | 9 |
| Tests (simulator, model check, regtest, signet) | 10 |
| **Total** | **about 58** (draft 1's full alternating shape: about 67) |
