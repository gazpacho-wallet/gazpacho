# 3. Timed (Decker-Wattenhofer) levels and layer updates

Design proposal, draft 2, 2026-12-10. Not in force. For review before any spec or code.

**Status in one paragraph.** Gazpacho's trees are advanceless (owner decision 9, 2026-11-12): every interior level is fixed, nothing in the tree is ever replaced, and so no old tree state, no race between states and no poison exist. The designer's construction has timed (Decker-Wattenhofer, "DW") levels: state transactions with decrementing relative locks that can be replaced off chain. The question for the full product is whether the designer's **pseudo-Spilman** version still needs them once sales (feature 2) and the ladder (feature 4) exist. This document says what timed levels would add (moving stock between leaves, cutting long sale chains short, changing a factory without a rotation), what they cost (days added to every exit and to every incoming payment's timelock, old states that must be poisoned, a member above its coverage left with under a day of safe absence, every channel signed on every live state), Draft 1 recommended none at all. After the independent check of the full scope (2026-12-10), this version recommends **at most one timed layer, in the designer's own shape**: the leaf state transaction that hosts K > 1 pseudo-Spilman sub-factories (1242/1, "Pseudo-Spilman Factories At Leaves"), built **only together with K > 1 sales** (feature 2), never alone, and in the real 1.0 after K > 1 sales work. Every level above it stays fixed, as the designer allows ("Beyond a few layers away from the leaves, we could entirely remove state transactions"). The layer's cost in payment timelocks is shown on the join screen as part of the account-limit terms. The monthly rotation still does every refresh above the leaf. **Draft 2** (after the review of PR #217) makes the poison safe against the host: one single-input poison per poisoned output, every output under a replaced version poisoned (chain steps included), and the commitments on a replaced anchor revoked at the update, as the designer has them; section 14 maps each finding. This is a refinement of the owner's tentative Q21 (a) ("at most one timed layer" in the real 1.0), for the owner to confirm: the layer is built after K > 1 sales work, and only if signet shows sub-factories running out of stock between rotations.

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

- **Owner decision 9 (2026-11-12):** "1.0.0 trees are advanceless … Timed levels and layer updates arrive with 1.1.0, together with liquidity sales. Extending a factory's life always means rotation to a new funding output; refresh in place is never used" (`docs/DESIGN.md` 7). Register row 116 records this as a deviation from the designer and from superscalar.win's production shape. (The release names in this quote are history: there is no 1.1; 1.0 is the whole SuperScalar, 1.0.0 its first milestone, and DESIGN.md 7 now places timed levels in the receiving-room phase of 1.0; owner 2026-12-09 and 2026-12-17.)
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
| **Poison of output o of version v** (signed when v is replaced; **one transaction per output, one input each**, 1242/1 "Old State Poisoning" and "Pseudo-Spilman Factories At Leaves") | Exactly one output o whose ancestry includes version v's state transaction: a sub-factory output, every channel output and change stock created under v by the sub-factory's first transaction or by any chain step signed while v was current | If o is a channel output: all of it to its member's `payout_script`. If o is a sub-factory output or a stock: the stock part split equally among the sub-factory's members (remainder to the fee, as #508), each channel part entirely to its member; P2A 240 last | The signers of o (for a channel output: host and member; for a stock or sub-factory output: the host and its members) | Version 3, lock time 0, nSequence 1; valid as soon as o exists | From o, at ≥ R, exact for its size |
| **Commitments on a replaced anchor** | Each channel output of version v | As `spec/channel.md` | — | — | **Revoked at the update** (choice TLV-8): the host's commitments on v's channel outputs become penalisable, the member's own are never published again |
| **Commitments on the current anchor** | Each channel output of the newest version | As `spec/channel.md` | Host and member, by the channel engine | — | — |

**Why one poison per output.** A single poison spending several outputs (draft 1) is invalidated as soon as any one of its inputs is spent first. The host, after publishing an old version, could broadcast its own commitment on one old channel output (best a sockpuppet's, where it holds both keys) and so kill the poison of every other channel and of the stock. With one single-input poison per output, front-running one output saves the host only that output, and with the commitments on the replaced anchor revoked (TLV-8) even that front-run is penalised.

**Why every output under a replaced version.** The designer: "the sub-factory and the new channel needs to be poisoned as well" (1242/1, "Pseudo-Spilman Factories At Leaves"). If only the leaf state's direct outputs were poisoned, the host could publish the replaced version and then the old chain steps signed under it; each step spends a poisoned output first and leaves its own outputs (a bought channel, a change stock) unpoisoned. So at every update the members sign a poison for **every output in the replaced version's subtree**: the sub-factory outputs, the outputs of each sub-factory's first transaction, and the channel and change-stock outputs of every chain step signed while v was current. Whichever of these the host publishes, the outputs it creates are poisonable at once.

**The key property, which keeps the poison from ever firing on an honest exit** (the path audit's PS-6): every poison's input has **a replaced state transaction among its ancestors**, and a replaced state transaction conflicts with its successor (both spend the same kickoff output). So a poison can only become valid if a replaced state is the one that confirmed. The member's check, structural: walk the poison input's ancestry up to the leaf state transaction; refuse unless that state's version is older than the current one of the same level. The check is "an ancestor is a replaced version", not "the parent is".

**Reconciling with feature 2.** `02-liquidity-sales.md` C-2 ("no poison on chained steps") holds for chain steps **under the current version**: those replace nothing and must never be poisoned. Once a layer update replaces version v, the steps signed under v are part of a replaced state and are poisoned like every other output of v. Text that 02 needs (for its editor): in C-2, after "no poison on chain steps", add "under the current leaf state; outputs of steps signed under a replaced leaf state are poisoned (03, TLV-3)".

**02's C-1 holds here too.** No stock output under the timed layer, in any version, has a host-alone path: not the designer's `or(L&CSV)` (1242/1, "Pseudo-Spilman Factories At Leaves"), not a CLTV path. A stock is spent only by all its signers, by its payout at E, or by its poison. So a dodged poison can never hand the stock to the host after a delay.

The round: purpose 3; every member under the level signs the new state, every payout below it, the poisons of every output under the old version, and the channel engine re-signs every channel below on the new anchor and **revokes** the commitments on the old one. The update needs every channel under the leaf quiescent: no HTLC in flight [I: a carried HTLC would need its own poison and is not offered].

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
| TL-11 | Host front-runs a poison with its commitment on a replaced anchor | Host publishes version v, then its revoked commitment on one channel output of v | Member or tower publishes the penalty (the commitment is revoked, TLV-8); every other output is poisoned by its own single-input poison | That channel's whole output to the member by the penalty; the rest by poisons | 0 / that channel's host side and fees, plus every other poisoned output |
| TL-12 | Host publishes old chain steps under a replaced version | Host publishes version v, then a sale step signed under v | Poisons of the step's outputs (channel, change stock), signed at the update | Every output under v poisoned | Within coverage 0 / the stock |

## 6. Accounting to the satoshi

**The poison, the designer's example in sats** (0.1 sat/vB; sizes from `68 + 43·k + 13` vB for one key-path input and k P2TR outputs plus a P2A). One leaf, members A and B, channels 100,000 each, stock 200,000. Version 0 is replaced by version 1, in which A bought 150,000 of room from the stock (by updating the leaf, not by a chain step), so version 1 has C_A = 250,000 capacity, C_B = 100,000, stock 50,000. The outputs' own payout reserves are left out for clarity.

If the host publishes version 0 and it confirms, three single-input poisons fire:

| Poison | Input | Size | Fee | Anchor | Pays |
|---|---|---|---|---|---|
| of C_A | 100,000 | 124 vB | 13 | 240 | A 99,747 |
| of C_B | 100,000 | 124 vB | 13 | 240 | B 99,747 |
| of the stock | 200,000 | 167 vB | 17 + 1 remainder = 18 | 240 | A 99,871, B 99,871 (199,743 halved; the odd sat to the fee, as #508) |
| **Total** | **400,000** | | **44** | **720** | **A 199,618, B 199,618** |

Check: 199,618 + 199,618 + 720 + 44 = 400,000 ✓.

- If A's balance in version 1 was at most 199,618, A loses nothing; the host loses its sides of both channels and the whole stock: the deterrent. A's **coverage** in version 0 is 199,618 (the designer's "limited deposit insurance").
- If A's balance was 240,000, A loses 40,382. If B is the host's sockpuppet, the host's net is B's 199,618 less what B's side and half the stock were worth to it anyway, less the fees.
- Draft 1's single three-input poison (282 vB [I], fee 29) paid each member 199,865 with the odd sat to the fee (fee 30, as the review's N1 corrected). The single-input form costs each member 247 sat more in fees and anchors, the price of not being dodgeable.

**The front-run of TL-11, in sats.** Suppose the host publishes version 0, then its own commitment on C_A (revoked at the update to version 1) instead of letting A's poison confirm. A's penalty transaction takes the commitment's outputs; A receives C_A less the commitment's fee and anchors and the penalty's fee [I: exact figures from the channel engine's vectors; at 0.1 sat/vB they are a few hundred sat, comparable with the poison's 253]. B's poison and the stock's poison are unaffected: A still receives 99,871 from the stock and B 99,747 + 99,871. Without revocation (draft 1's rule 3, commitments kept current on every live anchor), the host's commitment would be valid: A would receive only its balance in that channel, and in draft 1's single poison B and the stock split would also have been voided.

**Exit time.** With one timed level of 4 states at 144 blocks, a member's exit waits up to 432 more blocks (about 3 days on mainnet) and every incoming payment's `min_final_cltv_delta` grows by the current delay (up to 432) on top of `spec/exit.md` 4.4's (n + 1)·A + (B − 1) + M. At two levels it would be 864 blocks, which is why only one is proposed.

**The join screen.** The account-limit terms state the added delay in plain words, for example: "This host's leaves can be updated up to 3 times. Payments to you need up to 432 more blocks (about 3 days) of timelock, and a lone exit can take up to 3 days longer." The number shown is step × (states − 1) from the frozen terms; it falls as the layer's state advances, and the wallet shows the current value.

**Host capital.** The placement of E (`spec/exit.md` 4.4) must grow by the slowest live delay on any path, so each rung's capital is locked about 3 more days per timed level [I].

## 7. What must be online when

| Who | When |
|---|---|
| Every member under a level | For each update of that level |
| Host | At least once per step (144 blocks), to answer an old version with the newest (TL-4); designer: "if the LSP has a high-enough uptime" |
| Member above coverage, or its tower | At least once per step, with a fee coin (TL-3, TL-5). This is the harshest online duty in the full scope and contradicts the owner's tentative Q16 (a) (desktop first): it is acceptable only behind `02-liquidity-sales.md` C-5's reserve coin, that is, no credit above coverage unless the member holds a fee coin and a tower acknowledges the poisons |
| Member within coverage, or its tower | Once per watch interval, as today (the poison is a deterrent only) |
| Tower | Holds the newest version of the leaf state, **every single-input poison** of every replaced version (blob kind 3, one per poisoned output), and the **penalty data for every revoked commitment on a replaced anchor**; it publishes the newest version, then each poison and penalty, with an anchor-only child |

## 8. Threat model

| Attacker | Attack | Answer |
|---|---|---|
| Hostile host | Publishes an old version and bumps it in a fee spike (1143/13) | Newest version by the member or tower; poison; members above coverage need a coin |
| Hostile host with sockpuppets | Sockpuppets share the poison and dilute a real member's share | Coverage shown; above it a reserve coin (1242/1) |
| Hostile host | Front-runs a poison by publishing its commitment on a replaced anchor (TL-11) | Commitments on a replaced anchor are revoked at the update (TLV-8): the front-run is penalised; the other poisons are separate transactions and stay valid |
| Hostile host | Publishes old chain steps under a replaced version to escape the poison (TL-12) | Every output under a replaced version has its own poison (TLV-3) |
| Hostile host | Keeps an HTLC in flight through an update | The update needs quiescent channels; refused otherwise |
| Hostile member | Publishes an old version to fire the poison and take the host's sides | Host's uptime within one step; this is the host's risk |
| Restored member | Publishes an old version by mistake | `spec/safety-rule.md` 9: a restored wallet publishes no state of its own; copies merge |
| Third party | Pins the newest version | TRUC bounds; the poison remains |

## 9. Spec changes (with K > 1 sales)

| Spec, section | Change |
|---|---|
| New `spec/layer-update.md` | Purpose 3, kinds 384 to 447, the update, the poison, vectors |
| `spec/safety-rule.md` 4.1, 7, 8 | Rule 3 replaced for timed layers: at an update the commitments on the replaced anchor are revoked (TLV-8), not kept current; the poison check walks the ancestry (TLV-3); exit time with delays; section 8 checked against the posts and a simulator before it governs anything |
| `spec/signing-round.md` 14.3 | The identifier with per-member digests |
| `spec/exit.md` 3, 4, 7 | State transactions, poison, delays in every formula, paths TL-1 to TL-10 |
| `spec/channel.md` | Commitments on every live anchor; `min_final_cltv_delta` with the delay |
| `spec/watchtower.md` | Kind 3 (one blob per single-input poison), the penalty data of revoked commitments on replaced anchors, and the newest version of the leaf state |
| `spec/terms.md` | `leaf_states` (2 to 4) and `step_blocks`; no `timed_levels` count, since only the leaf may be timed; the join screen's wording of the added delay |
| `spec/exit.md` open point 36 | Poison outputs pay each member's `payout_script`, not its factory key |
| `02-liquidity-sales.md` C-2 (text change for its editor) | "No poison on chain steps under the current leaf state; outputs of steps signed under a replaced leaf state are poisoned (03, TLV-3)" |

## 10. Options and recommendation

- `[DEVIATION] TLV-1 (refines the owner's tentative Q21 (a); for the owner to confirm) At most one timed layer — designer: alternating kickoff and state levels, the leaf a state transaction hosting pseudo-Spilman sub-factories so chains can be cut through (1242/1); state transactions removable "beyond a few layers away from the leaves" (1242/1) — options: (a) none, rotation does every refresh (draft 1's choice and owner decision 9 for the current scope); (b) one timed layer, the leaf state transaction over K > 1 sub-factories; (c) the full alternating shape — choice: (b), following the independent check of 2026-12-10: it is exactly the designer's 1242/1 leaf shape, lets the host move stock between a leaf's sub-factories without waking the whole factory, and costs one added delay of at most 432 blocks; every level above stays fixed (the deviation from (c)). Draft 1's objection still holds in part and is recorded: with a 30 + 3 ladder rotation already cuts chains monthly, so the layer earns its cost only if sub-factories run out of stock between rotations — revisit if signet data show stock never runs out before rotation (then drop the layer), or that one layer is not enough (then the owner decides on a second).`
- `[OPTIONS] TLV-2 When — independent check: one layer, only with K > 1 sales, never alone — options: with K = 1 trees; with K > 1 sales; alone — choice: only with K > 1 sales and introduced in the same release, after K > 1 sales work on fixed leaves; with K = 1 the layer has nothing to re-split ("all the money the LSP has in the construction can only go to that client", 1242/1) — revisit never.`
- `[OPTIONS] TLV-7 Showing the cost — designer: hosted HTLCs need "the current Decker-Wattenhofer nSequence state delay, plus any safety margin" (1143/21) — options: hide it in the timelock; show it — choice: show the added delay on the join screen as part of the account-limit terms, and the current value in the wallet — revisit never.`
- `[CRITICAL] TLV-3 What is poisoned, and how — designer: only replaced states, with "the sub-factory and the new channel needs to be poisoned as well" and a poisoning transaction per output (1242/1); path audit PS-6; review of PR #217 H2 — options: (a) one multi-input poison of the leaf state's outputs (draft 1); (b) per-step poison of current chains (superscalar.win); (c) one single-input poison for every output whose ancestry includes a replaced version, chain steps under it included — choice: (c): (a) is dodged by spending any one input first, (b) poisons current state and can fire on an honest exit; the member's check is structural (an ancestor of the input is a replaced version of the same leaf); a chain step under the current version is never poisoned — revisit never.`
- `[DEVIATION] TLV-8 Commitments on a replaced anchor — designer: "all commitment transactions on the old Decker-Wattenhofer state have been revoked" (1242/1); our spec/safety-rule.md 4.1 rule 3: commitments on every live anchor kept current for the factory's life — options: (a) keep them current (rule 3) and compute coverage assuming the host's commitment wins every channel output of the replaced version; (b) revoke them at the update, as the designer — choice: (b): a host commitment on a replaced anchor becomes penalisable, so the front-run of TL-11 costs the host that channel; the member never needs its own old-anchor commitment, because a replaced version that confirms is met by the poison, which pays the member the whole channel output; (a) would cut every member's coverage to its balance and give the poison nothing to deter. This departs from our own rule 3, not from the designer; it needs quiescent channels at an update and the tower to hold the penalty data — revisit if a case is found where a member needs a commitment on a replaced anchor.`
- `[OPTIONS] TLV-4 The poison's destination — import: each member's factory key (exit.md open point 36) — options: factory key; payout script — choice: payout script (R3 makes old factory keys unreachable after a restore) — revisit never.`
- `[OPTIONS] TLV-5 Burn versus redistribution — designer 1143/16 burn (OP_RETURN), 1242/1 redistribution to clients — options: burn; redistribute — choice: redistribute (1242/1, the later post), which gives members an incentive to bump it — revisit never.`
- `[UNCLEAR] TLV-6 spec/safety-rule.md section 8 is reasoning from the imported code only — options: trust it; verify against the posts and a simulator first — choice: verify first; nothing builds on it until a simulator test reproduces each claim — revisit when the layer is specified.`

## 11. Tests and signet proofs

- Simulator: TL-3 with the host publishing every older version in turn: the newest confirms first when published within one step; otherwise the three poisons pay exactly A 199,618 and B 199,618, fees 44, anchors 720.
- Simulator: an update revokes every commitment on the replaced anchor; a channel update not signed on the current anchor is refused.
- Regtest, **front-run** (TL-11): the host publishes version 0, then its revoked commitment on C_A before A's poison. Assert: A's penalty confirms and pays A all of C_A less the exact fees in the vectors; the poisons of C_B and of the stock confirm and pay B exactly 99,747 and 99,871, A exactly 99,871; the host receives 0 from version 0's outputs.
- Regtest, **old chain steps** (TL-12): the host publishes version 0, then a sale step signed under it. Assert: the step's channel output's poison pays its buyer exactly that output less 13 + 240; the change stock's poison splits exactly as #508; the host receives 0.
- Unit: a poison whose input's ancestry contains no replaced version is refused; one whose grandparent is the replaced state is accepted.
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
| Leaf state transaction, cut-through into sub-factories, single-input poison per output under a replaced version, ancestry check, vectors | 13 |
| Layer-update round (purpose 3) for the k² members of one leaf, privacy-preserving identifier | 6 |
| Channel engine: revoke commitments on the replaced anchor at the update; quiescence before an update | 6 |
| Exit engine and watch: delays, poison firing, penalties on replaced anchors, tower kind 3 per poison; join-screen delay | 11 |
| Tests (simulator, model check, regtest incl. front-run and old chain steps, signet) | 13 |
| **Total** | **about 64** (draft 2; draft 1's one layer: about 58; the full alternating shape: about 67) |

## 14. Changes after review (PR #217, review of 2026-12-10)

| Finding | Change in this draft |
|---|---|
| H2.1: one multi-input poison is dodged by spending one input first | One single-input poison per poisoned output (section 4, TLV-3); accounting redone (section 6) |
| H2.2: outputs of chain steps under a replaced version not poisoned, contrary to 1242/1 | Every output whose ancestry includes a replaced version is poisoned; the check walks the ancestry; 02 C-2's text change stated (sections 4, 9) |
| H2, commitments: the host's unrevoked commitment on an old anchor front-runs the poison | Commitments on a replaced anchor revoked at the update, as the designer (TLV-8, a departure from our rule 3); tower holds the penalty data; front-run test (TL-11, section 11) |
| H2.3: the stock's script under the timed layer unstated | 02's C-1 holds: no host-alone path on any stock in any version (section 4) |
| H2, consequence: coverage of section 6 not guaranteed | Coverage recomputed with single-input poisons: 199,618 each |
| N1: remainder under #508 | Draft 1's figure corrected to 199,865 each, fee 30; draft 2 applies the rule (odd sat to the fee) |
| Online duty: TL-6 contradicts Q16 (a) | Stated; acceptable only behind 02's C-5 reserve coin (section 7) |
| Owner Q21 (a) | TLV-1 marked as a refinement of Q21 for the owner to confirm |


## 15. PROPOSED (2026-12-10, `docs/design-2026-12/REAL-PAYOUT.md`): the leaf kickoff's output, and the coinless member

**PROPOSED, not in force, for two reviews and the owner.** Appended rather than edited in place, because the open PR #222 lists changes to this file. Section 4 has no row for the leaf kickoff's output (INVERSION-PLACEMENT 5.1). The examples use step 144 and 4 states, so the versions carry nSequence 432, 288, 144 and 0, and d_max = 432. W is a factory term, at least one step (default 144), with d_max + W ≤ 65,535 (BIP 68), as in PR #222 at `777d75c6`.
- **The last version.** #222 proposes step × (states − 1 − v) + 1 (revinvb L3), so that it is not nSequence 0. Then d_max = 433, and every d_max + W below moves with it.
- **Agreed.** It also keeps the kickoff's child slot free for a member's keyed bump while the kickoff is unconfirmed; once the kickoff confirms, the slot concern is gone.

**15.1 Rows for section 4's table.**

| Transaction or output | Input | Outputs | Signers | Lock time, nSequence | Fee | Status |
|---|---|---|---|---|---|---|
| **The leaf kickoff's output** (into the versions) | — | — | — | — | — | **Spent only by a version.** No payout and no host path (1242/1:692; this file's :84). A stall here is a delay, never a loss of settled balance within coverage; payments in flight as `spec/exit.md` P-1 (`UNPROTECTED_MAX`), and a member keeps no incoming payment in flight across a stall. Coverage still counts this frontier as 0 by E unless the owner adopts the loss-only reading (02 section 14.2) |
| **Member-keyed output** on every version, one per member (D-realpayout-4) | — | P2TR to the key of the member's `payout_script`, derived from its seed (BIP 86, no script tree; never a factory or channel key, so a wallet restored from its seed can spend it, as TLV-4 decides for the poison), V_key each, before the P2A | — | — | V_key from the stock, sized pin-proof at the term `key_bump_rate` (proposed 10 sat/vB, the owner's to set): ⌈r × (V_ver + 1,000)⌉ − fee_ver − 1 + ⌈inc × 111⌉ + 330, with inc the incremental relay fee (a term variable). At inc = 0.1 sat/vB that is 13,271 sat for a K = 2 leaf of 296 vB, and 15,399 for a wide leaf of 4 (511 vB); at inc = 1 sat/vB, add 99. A member refuses a version whose keyed outputs are missing, short or to another key (RP-12) | PROPOSED, build target |
| **The version's fee** | — | — | — | — | Each newer version carries a strictly higher pre-signed fee than the version it replaces, from the stock (1143/13:13); a member refuses an equal or lower fee (RP-12) | PROPOSED, build target |
| **Payout at E of every output that a pre-signed transaction other than a channel's or a poison also spends** under the timed leaf (D-realpayout-8): each sub-factory output (spent by the first transaction, :72), each stock (S₀ created by the first transaction, each S_k by a chain step), any intermediate output. Replaces section 4's "Payout at E of each new output of version v" (:71) for these outputs | That output, key path | As :71 and 02:109 | As :71 and 02:109 | Version 3; lock time E; **nSequence W** (an exception to C8's nSequence 1; 02's fixed leaf keeps 1) | From the output | **PROPOSED, build target**, required with or without the floor. The competing transaction (nSequence 1) has W − 1 blocks after the output confirms, wherever that is. Channel outputs and the version's host stock keep nSequence 1 |
| **Floor payout** on the leaf kickoff's output (option (a′), D-realpayout-3) | That output, key path | As a tree payout: each member its payout capacity plus an equal share of the rest (the creation split); P2A | Every leaf signer, at creation, never re-signed | Version 3; lock time E; **nSequence d_max + W** (576 by default; an exception to `safety-rule.md` C8's nSequence 1) | From the output | **OWNER OPTION only.** It is PR #222's recommendation at `e5138b99` and `777d75c6`. Until accepted: none. Never with nSequence below d_max + W (REAL-PAYOUT 3 (a0)) |

**The sub-factory's first transaction (REAL-PAYOUT D-realpayout-10).** Section 4 names it only inside the poison row (:72). The editor of this file is asked to add a row of its own (input: the sub-factory output; outputs: the channels and S₀; nSequence 1), so that the lock W above has a specified transaction to give its window to. That layer is this file's own: the designer puts the channels and the stock directly on the leaf state (1242/1:716-732; 1143/16:46-61), although :21 says "as 1242/1 draws it". **[UNCLEAR] for this file's review:** keep the layer (it needs the lock W on each sub-factory output and adds one W to the host-paced bound, d_max + (L_max + 3)·W), or flatten it (the channels and S₀ directly on the version: no sub-factory lock, bound d_max + (L_max + 2)·W, a larger version, keyed output and poison set). Until decided, the layer and its lock stay.

**Fail closed until the owner decides** (`KICKOFF-PAYOUT.md`:143 read in full: no payout on an output "whose split a later state can change"). Until the owner accepts I1 + I2 (02 section 14.1), no K ≥ 2 sale is signed and no payout stands on this output; until the owner answers 02 14.2, coverage is by-E; until the owner accepts the floor, none.

**15.2 The poison (TLV-3) has an exception.** The lock W on the payouts below the version does not change the poison: the poison spends outputs of a replaced version, and its rule of nSequence 1 stays as section 4 states it. A replaced version's member-keyed outputs pay one member alone. Nothing is poisoned for them, and a proposal that includes such a poison is refused.

**15.3 Coverage and deadlines.**
- **Coverage.** It is the minimum over every frontier: the upper payouts at E, the poison split of every older version, the payouts of every chain step, and the floor if adopted. Without a floor, the leaf kickoff's output counts 0 by E (fail closed); only if the owner adopts the loss-only reading (02 section 14.2) is it a delay frontier, shown as the by-E guarantee, and then only behind RP-11's classification. The poison splits bound what a member loses when another member (with its keyed output, at no cost) bumps an old version.
- **The host's deadline.** `host_force_by` includes d_max (1143/21:9). The host publishes every un-exited leaf kickoff, then the newest version, before E − d_max − (path)·A − M.
- **A member above coverage** keeps 02's deadline (the kickoff confirmed before E) and section 7's once-per-step duty with a coin. Then, wherever the kickoff confirms:
  - its sub-factory's first transaction, and each step of its own chain, must be buried M deep within W − 1 − M blocks of its parent confirming;
  - with the floor adopted, the newest version also within d_max + W − d_v − M blocks;
  - M is at least the reorg depth the wallet assumes.
- **The coin.** C-5's coin is sized to meet these windows at C-5's stated rate. A spike above that rate for longer than a window costs the excess, which is the protection's stated limit (#222 `e5138b99` rule 2).

**15.4 Paths.**

| # | Path | Trigger | Who acts | End state | Worst loss: member / host |
|---|---|---|---|---|---|
| TL-13 | Host confirms the leaf kickoff and stops; coinless member; fee spike | Host stalls | Member bumps the newest version from its keyed output, up to `key_bump_rate`; above it, waits | Newest version confirms. If after E, the payouts on its channel outputs and its host stock pay at once; each payout under the lock W waits W after its output confirms, so the first transaction and each step can confirm first | 0 of settled balance within coverage; payments in flight as `spec/exit.md` P-1 (a delay above `key_bump_rate`; with the floor, the creation split at max(E, h_k + 576) if no version confirms, and within about d_max + (L_max + 3)·W of the kickoff if the host paces the version and the chain below it) / its fees |
| TL-14 | Host confirms the leaf kickoff late (E − 100, or after E) | Host | A member above coverage confirms the newest version, then its sub-factory's first transaction and each of its chain steps, with its coin | Newest and its chain confirm | 0 if it does. Each locked payout waits W after its output confirms, so neither the first transaction nor a step races it. With the floor, the newest version must also land before h_k + d_max + W − M. Otherwise the excess / — |
| TL-15 | A member publishes the leaf kickoff late | Member | The host confirms the newest version (its duty under 1143/21:9) | Newest confirms | 0 / its fees; with the floor, its sides only if it leaves every version unconfirmed for d_max + W blocks |

**15.5 Tests (to write first; `REAL-PAYOUT.md` 8).**
- **RP-1:** a payout on this output with nSequence below d_max + W is refused.
- **RP-9:** the stock-payout lock without a floor (#222's RIP-4 case). A stock payout with nSequence 1 under a timed leaf is refused.
- **RP-10:** the same lock at the sub-factory level (#222's RIP-5 case). A sub-factory output's payout with nSequence 1 under a timed leaf is refused; a channel output's payout keeps nSequence 1.
- **RP-7b:** the coinless bound under a host-paced chain (#222's RIP-3b).
- **RP-3, RP-4:** the keyed bump, at 10 sat/vB and against a pin; RP-3's restore variant spends the keyed output from a wallet restored from its seed alone.
- **RP-11:** coverage classification: by-E by default; the loss-only reading only under the owner's term; any other spender of the output, a host-alone path or an unlocked payout below the version makes the frontier count 0 again.
- **RP-12:** a version without a keyed output for each member, with one short by 1 sat or paying another key, or with a fee not above its predecessor's, is refused and nothing is signed; the well-formed one (13,271 each) is accepted.
- **RP-5:** above `key_bump_rate` the money waits and is paid in full.
- **RP-6 (i) and (ii), RP-7:** the floor, if adopted: (i) a member credited 274,616 that misses its window is paid exactly 200,255 by the floor; (ii) a wallet past its window refuses new credit above the floor.
- **RP-8:** no poison for a keyed output.

**15.6 Decision.** `[DEVIATION] TLV-9 (D-realpayout-3, D-realpayout-4, D-realpayout-8) The leaf kickoff's output, the payouts below the version and the coinless member — designer: no payout on a kickoff output (1242/1:692 for the `L & CLTV` branch; for the inverted payout our inference, through 1143/26:11), payouts below a state plain nLockTime; remedies the poison, a higher fee per newer state, pressure from above and a reserve coin above coverage — options: payout at E (unsafe); floor at E + d_max + margin; floor with nSequence d_max + W; member-keyed outputs; fee ladder; a coin for all; baseline only; and for the payouts below the version nSequence W or a longer member deadline — choice: baseline + member-keyed outputs + a higher fee per newer version + nSequence W on every end-date payout under the timed leaf whose output a pre-signed transaction other than a channel's or a poison also spends (each sub-factory output, each stock), coverage by-E unless the owner adopts the loss-only reading, with the floor (nSequence d_max + W, PR #222's choice at 777d75c6; its shape follows the designer's own stall answer, 1143/16:274-291) only if the owner accepts the deviation from 692's sentence; until then no payout on that output and no K ≥ 2 sale before I1 + I2 is accepted — revisit if signet shows stalls above key_bump_rate, or if pinval P2 finds the stock lock pins.`
