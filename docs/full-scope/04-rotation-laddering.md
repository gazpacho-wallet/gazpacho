# 4. Rotation and laddering (milestone M4)

Design proposal, draft 2, 2026-12-10. Not in force. For review before any spec or code.

**Status in one paragraph.** Rotation is how a factory's life is extended: before a factory ends, its members move into a new one, and the host recovers the old one's capital in the same step. Laddering is the host running many factories with staggered end dates so that some factory is always forming. Both are core SuperScalar (1143/1, 1242/1). Gazpacho has a detailed design note, `docs/design-2026-12/LADDERING-DESIGN.md` (draft 2, reviewed twice in PR #148 and fixed, not yet accepted), and the cooperative close it builds on, `spec/close.md` (PR #210, draft 3). The owner gave a tentative yes to building the ladder alongside Slice 2 (register row 137). **This document does not repeat LADDERING-DESIGN; it places it in the full product**: it answers the questions the job raised (the designer's 30 + 3 days; on-demand versus a fixed ladder under the inversion; reuse of the close's signing round; members who miss every window; the host's capital), adds what sales (feature 2) and early leave (feature 1) change, and proposes settling `spec/exit.md` open point 11, which LADDERING-DESIGN D17 asks the owner to waive, with the stateless leaf release of feature 1 instead.

---

## 1. What it is and why

- **For the member:** a balance that lives on, month after month, with nothing to sign but one check-in on a renewal day. Missing every renewal costs time, never money: under design 2 the member is paid its capacity at E, or its balance if the host pushes it out first.
- **For the host:** capital comes back from each dying factory in one transaction a day and goes straight into the next one; the move is where the monthly fee is charged.
- **For the product:** without rotation every factory ends on chain, through closes, forced exits or payouts at E. That is acceptable for a demo, not for a wallet people keep.

## 2. The designer's version

All quoted and tabulated in `docs/design-2026-12/LADDERING-DESIGN.md` 2 [V]. The essentials:

- **Cadence and lengths** (1242/1, "Laddering"): "the LSP can run 30 such mechanisms, all expiring on different days … The LSP funds the new mechanism from the mechanism that expires today"; "In actual deployments, I would mildly suggest an active period of 30 days and a dying period of 3 days; an LSP would then need to maintain 33 different factories at any time."
- **One transaction a day** (same): "Ideally, there would be a single 1-input 1-output transaction per day, although if a client never comes online, the LSP would need to publish the path to its output".
- **Specific times** (same): "due to a lack of covenants, clients need to come online on the specific times that the LSP is constructing the new factory. If they miss the exact time, they need to try on the next day of the dying period; if they miss the last day of the dying period they ***MUST*** exit the mechanism".
- **Capital** (same): "The longer the dying period, the more extra funds the LSP has to dedicate to the construction. These funds need to earn".
- **Fees** (same): "a convenient cadence for charging fees for managing liquidity to the client"; and (1242/2, "Onboarding Flow"): "paying the monthly maintenance fee is actually moving from an old, dying SuperScalar in the ladder, to the latest SuperScalar."
- **Two phases** (1242/2, "Monthly Maintenance Fee Flow"): a common phase in which the LSP "repeatedly attempts to create a set of online clients", restarting "without that client" when one is slow; then a per-client phase that "is just a swap from the current SuperScalar to the newly-constructed SuperScalar tree."
- **In-flight payments during the move** (1242/2): with a limit of 10 units, 9 held and 1 being sent from the old factory, an incoming unit "***MUST*** reject it until the pending send of 1 unit (on the old SuperScalar) has resolved".
- **Covenants** (1242/1): `OP_CTV` would let the LSP add the client to the new factory "without the client needing to be online immediately", with the drawback that a client who leaves instead locks the LSP's funds (feature 10).

## 3. Where Gazpacho stands today

| Piece | State |
|---|---|
| `docs/MULTI-FACTORY.md` | Draft 1 (2026-11-12), unreviewed. Many factories, moves, standing rules; placed with renewal in 1.0 (its "1.1.0" superseded, owner 2026-12-09 and 2026-12-17) |
| `docs/design-2026-12/LADDERING-DESIGN.md` | Draft 2 (2026-12-07), two reviews' findings fixed; "Nothing here is in force until reviewed and accepted". Same-host ladder: daily window, check-in, combined close-and-fund transaction, the cut for absent signers, pre-shared nonces, the host as BIP 327's stateless last signer, `move_fee_sat`, 18 decisions D1 to D18, 12 spec amendments X1 to X12, tests R1 to R17 and R2a to R2h, an 11-PR plan |
| `spec/close.md` (PR #210, draft 3) | The all-signed close, purpose 4; section 1.1 (D16): rotation's tier 2 **reuses** sections 3, 5, 6.1, 6.2, 6.5, 6.6, 7 and 8, with one more output (the new funding output) and a check for each moving member; purposes stay separate (4 close, 5 rotation) |
| `spec/exit.md` | E-2 rotation by paying across (G), E-3 rotation by closing into the new factory (G), E-4 left behind; open point 11 "MUST be settled before rotation is built" (E-2 step 4) |
| `docs/DESIGN.md` 16 | M4: "Rotation; advanceless trees in the first milestone (timed levels and layer updates in the receiving-room phase of 1.0)" |
| Owner | Row 137: laddering alongside Slice 2 (tentative yes, 2026-12-07). Q12 (2026-12-08): renewal on by default per host, confirmed once at the first join, only inside the person's conditions and fee cap; no auto-renewal with a host that misbehaved; "renews only while running" |
| Path audit of 2026-12-07 (local notes) | L-1 to L-16, all designed in the note, none in a spec (N\*) |
| Code | None, except the cooperative close (draft PR #214) |

## 4. Transactions and who signs each

As `LADDERING-DESIGN.md` 5.3 and 7.2, summarised; the close's rules are `spec/close.md` 3.

| Transaction | Inputs | Outputs | Signers | Lock time, nSequence | Fee |
|---|---|---|---|---|---|
| **Tier 1: the new rung Y** | (Y's funding output, not yet on chain) | Y's whole tree, its payouts and distribution transaction; each channel's commitment 0 with the carried balance | Every signer of Y | As creation | Host, from Y's funding |
| **Tier 2: combined close-and-fund** (all signers of X came) | X's funding output (key path); optional host coins | Y's funding output; other rungs funded that day; one departing output per member leaving, exactly its balance, to its payout script; host's change; P2A 240 last | Every signer of X (and the host for its coins) | Version 3, lock time 0, nSequence 1, at most 10,000 vB | Host's share, at ≥ R |
| **Tier 2: partial combined** (the cut) | The closable outputs of X below published kickoffs | As above | Signers under each closable output | As above | As above |
| **Kickoffs published by the cut** | Pre-signed tree transactions of X | — | Already signed at X's creation | nSequence 1 | Prepaid at R; host bumps |
| **Release R_m** (proposed, feature 1 (b′)) | The output into member m's leaf kickoff in X | Host | Host and m, m as stateless last signer | Lock time 0, nSequence 1 | From the output |

## 5. States and paths

The member's levels (should migrate, must migrate, left behind) and the rung's days are `LADDERING-DESIGN.md` 4.2 and 4.3. The 16 paths L-1 to L-16 are in the path audit's section 4.3 and LADDERING-DESIGN 5 to 8; they are not repeated. Added here:

| # | Path | Trigger | Who acts | End state | Worst loss: member / host |
|---|---|---|---|---|---|
| RL-1 | Member with several bought channels (feature 2) rotates; **follow-up, lands with 02** | Check-in | Combined transaction kills every channel of X at once; Y opens **one** channel carrying the sum less the move fee | One channel in Y; chain length 0 | 0 / 0 |
| RL-2 | Member asks for more room at rotation | Check-in with a higher capacity | Y's channel has the new capacity; the room price is charged with the move fee | Bigger account limit, no chain step | 0 / 0 |
| RL-3 | **Member above coverage misses every window** (K > 1 sales); **follow-up, lands with 02** | Absent | Its wallet MUST publish its path and chain before E − (n + L + 1)·A − M with its reserve coin, or the host pushes it out (H6) | Balance on chain | Above coverage, the excess if neither happens / — |
| RL-4 | Member moved by the Lightning path, then signs the release of its X leaf | After the move settles | Member signs R_m (feature 1 (b′)) | The host can recover the leaf without the member, but only through a **cut**: every kickoff from the root down to m's leaf kickoff must be on chain before R_m can be spent, so that day's combined transaction becomes a partial close for everyone else (LADDERING-DESIGN 9) | 0 / the cut's kickoffs, at 0.1 sat/vB about 17 sat plus a 240-sat anchor each, d + 1 of them (about 1,028 sat at d = 3), plus R_m (13 + 240); the cut pays off only when m's leaf is worth more than that, or several absent members share the cut |
| RL-5 | Member leaves on a renewal day (departing output) | Check-in with "leave" | Tier 2 | Exactly its balance on chain | 0 / its share of fees |
| RL-6 | Host with too few members for a rung on a rotation day | Below the minimum | No rung; departures and zero-balance closes only | Members try the next day | 0 / capital to E for those left |
| RL-7 | Host stops the ladder for good (planned shutdown) | Host's choice | Notice (feature 9); last closes; the rest paid at E | Every member paid | 0 / its capital in unclosed rungs |
| RL-8 | A phone that was not woken (feature 8) | Missed wake | Next day of the dying period; else left behind | As L-16 | 0 / — |

## 6. Accounting to the satoshi

**Conservation** (LADDERING-DESIGN 5.3, `spec/close.md` 3):

```
V_X + host coins = V_Y (+ other rungs funded) + Σ departing b_m + host change + 240 + fee
carried balance in Y = b_m(X) − move_fee_sat        (exactly; refused otherwise)
departing output     = b_m(X)                        (exactly; no fee, no move fee)
```

**Worked example** (0.1 sat/vB; K = 1 leaves without sales, as in the real 1.0 (`02-liquidity-sales.md`: sales only with K > 1); capacity 100,000; P(R) = 253; the spare set to its minimum, taken here as 0, as the independent review of 2026-12-10 recommends (M7: in K = 1 leaves without sales the spare is dead host capital) [I: the minimum the payout rule needs is to be fixed in `spec/exit.md` 3]). One member's subtree costs 100,253 (channel) + 253 (leaf transaction: 124 vB, fee 13, anchor 240) + 253 (leaf kickoff) = **100,759**. Interior kickoffs for 32 members are taken as 9,000 sat in all [I: depends on the shape; the builder gives the exact figure].

- Rung X: 32 members, V_X = 32 × 100,759 + 9,000 = **3,233,288**.
- On a renewal day all 32 come: 30 are carried, 1 leaves with b = 60,000, 1 has moved by Lightning earlier (balance 0) and co-signs.
- Y has the 30 carried members plus 1 new member: 31 members, V_Y = 31 × 100,759 + 8,700 = **3,132,229** [I: interior].
- The combined transaction has one input and three P2TR outputs (Y's funding, the departing output, the host's change) and a P2A: 68 + 129 + 13 = 210 vB, fee **21**.
- Host's change = 3,233,288 − 3,132,229 − 60,000 − 240 − 21 = **40,798**. Check: 3,132,229 + 60,000 + 40,798 + 240 + 21 = 3,233,288 ✓.
- A carried member with 42,000 in X and `move_fee_sat` = 1,000 opens Y with commitment 0: member **41,000**, host 59,000 (capacity 100,000). The host's 1,000 is earned inside the channel.

With a spare of 100,000 per member, as in the drafts before that review, each subtree costs 200,763 and the rung 6,433,416: the spare doubles the host's capital for no benefit to anyone but an absent member at E.

**The host's capital across the ladder** [I]. With the designer's 30 + 3 days and one rung of 32 members a day, about 33 rungs are alive: 33 × 3,233,288 = **106,698,504 sat** (about 1.07 BTC) at these sizes. Carried members are funded from the dying rung in the same transaction, so the overlap costs extra capital only for members who join new or move by Lightning, and for absent members' leaves held to E: about 3/33 ≈ 9% at 30 + 3 if every rung is full [I]. Each absent member adds its whole subtree (100,759 here) until the host forces it out or E. K > 1 leaves with sales (feature 2) add the sale stock on top.

## 7. What must be online when

| Who | When |
|---|---|
| Member | Once in one window of the dying period (D = 3 chances); its app running ("renews only while running", Q12). On a phone, woken by a push (feature 8). On a desktop, which nobody can wake, the window must be long: a day-long window, or several windows a day (RL-C7). Separately, its watcher or tower runs at least once per watch interval (`spec/exit.md` 4; feature 11 discloses this) |
| Host | Every day: the window, the day's lobby, the rounds, the broadcast and bumping until buried, the cut's kickoffs |
| Tower or watcher | As today (watch interval), plus the stale-tier-2 pause rules (LADDERING-DESIGN 8.6) |

## 8. Threat model

LADDERING-DESIGN 11 lists T-1 to T-19 (censoring one member, stopping the ladder, routing a member's value to change, reusing keys, stale tier 2, oversized transactions, fee spikes, reorgs). Added by the full scope:

| Attacker | Attack | Answer |
|---|---|---|
| Hostile host | Rotates a member above coverage into a factory with less coverage | The carry check 4 ("fits Y") plus a coverage check: the member refuses a carry that leaves it above coverage in Y without a reserve (feature 2, C-5) |
| Hostile host | Uses rotation to charge for room the member did not ask for | `move_fee_sat` and the room price are frozen in Y's terms and capped by the member's conditions |
| Hostile host | Never opens a window for one member (censorship) | Health `refusing`; payouts at E; auto-renew with that host off (Q12 refinement) |
| Push provider (feature 8) | Withholds wakes | D days of chances; the wallet's own reminders; left behind costs time only |

## 9. Spec changes

LADDERING-DESIGN 12 lists every change (X1 to X12, and the new text of 12.2). The full scope adds:

| Spec, section | Change |
|---|---|
| `spec/exit.md` E-2 step 4, open point 11 | **Settle open point 11 with the release of feature 1 (b′)** instead of LADDERING-DESIGN's X1 waiver: a zero-balance member who moved by Lightning signs R_m once its move has settled. The host can then recover m's leaf without m, but only by a cut down to it (RL-4); on a day when every other signer comes, the host may prefer to wait for m's co-signature in a later window or to cut. X1 then becomes unnecessary for K = 1 |
| `spec/close.md` | Section 1.1's rules for purpose 5 written as the shared part of `move.md` |
| New `spec/move.md` | Purpose 5, kinds 448 to 511 (`spec/PROTOCOL.md` 10): windows, check-in, the combined and partial transactions, the cut, the carried balance, the coverage check, the move fee, the room price at rotation |
| `spec/safety-rule.md` 5 | The carried balance is the **sum over all the member's channels** in X (feature 2) |
| `spec/terms.md` | LADDERING-DESIGN's types, plus `rotation_cadence_days` (section 10, RL-C2) and the room price at rotation |
| `docs/DESIGN.md` 16 | M4 renamed and moved under the full 1.0 (README, milestones) |

## 10. Options and recommendation

LADDERING-DESIGN 15's decisions D1 to D18 stand as proposed there. The full scope adds:

- `[OPTIONS] RL-C1 Active and dying periods — designer: "mildly suggest an active period of 30 days and a dying period of 3 days" (1242/1) — options: 30 + 3; shorter on signet; set from data — choice: 30 + 3 as the mainnet default term, 4 + 2 days of 20 blocks on regtest (LADDERING-DESIGN 13), and a few hours a day on signet; final values from signet wake-up data — revisit when mainnet terms are set.`
- `[OPTIONS] RL-C2 On demand or a fixed ladder, under the inversion — designer: a fixed daily ladder; under the original design an absent client cost the LSP nothing at the timeout, under the inversion (1143/26) it costs the LSP a forced exit or the capacity at E — options: (a) a fixed daily window whatever the numbers; (b) on demand: a successor rung only when a rung starts dying; (c) a fixed cadence of every k days, k a term with k ≤ the dying period's days, and no rung on a day below the minimum — choice: (c). Under the inversion every absent member costs the host money, so punctuality matters more than in the original design (the independent review of 2026-12-10 reaches the same conclusion: a fixed cadence gives the host D chances to collect each member before E): a published cadence gives members predictable renewal dates (the "Renewed until" line, LADDERING-DESIGN 4.4) and phones a known wake time; k ≤ D guarantees every dying period contains a rotation day; small hosts choose a larger k and get (b)'s economy, large hosts k = 1 and the designer's ladder — revisit after the signet runs measure attendance.`
- `[OPTIONS] RL-C3 Reuse of the close's round — spec/close.md 1.1 D16: two purposes, shared rules — options: one purpose; two sharing text — choice: two (as close.md); move.md cites close.md's sections rather than copying them — revisit never.`
- `[DEVIATION] RL-C4 Settle open point 11 with a release rather than waive it — exit.md E-2 step 4: settle before building rotation; LADDERING-DESIGN D17: build with it open (X1) — options: waive (X1); key handover (refused, feature 1 EL-C2); stored nonces (refused); the two-party stateless release of feature 1 (b′) — choice: the release, which keeps the MUST intact for K = 1 trees; for K > 1 leaves, where the member is not the last of two signers, X1's waiver remains the fallback, for the owner — revisit if review rejects BIP 327 DeterministicSign for this use.`
- `[OPTIONS] RL-C5 Room bought at rotation — designer: account limit upgrades are sales (1242/2) — options: only mid-life sales; also at rotation — choice: also at rotation, as the cheap default: a larger capacity in Y costs no chain step, merges chains, and is fully covered from creation — revisit never.`
- `[OPTIONS] RL-C6 Members who miss every window — designer: "they MUST exit the mechanism" (1242/1); design 2: paid capacity at E — options: auto-exit; left behind — choice: left behind, no automatic exit (exit.md 4.4: "MUST NOT start an exit merely because E is near"), except a member above coverage, whose wallet publishes its own path before E (RL-3) — revisit never.`
- `[OPTIONS] RL-C7 Window length while members are desktops — designer: clients come "on the specific times that the LSP is constructing the new factory", woken by push on phones (1242/1; 1143/3 "The mobile app is the target use-case"); LADDERING-DESIGN 6: a daily window, the app must be open; independent review of 2026-12-10 (item 4, M8): the desktop window is the weakest point — options: (a) one short daily window; (b) several windows a day; (c) a window as long as a day, the host batching whoever came — choice: (c) for desktops, (a) only for members a push can wake (feature 8); the Lightning path (LADDERING-DESIGN 6.4) stays the fallback for a member who cannot meet any window; this follows the owner's tentative Q16 (a), desktop first with a default watchtower (2026-12-09), which is a departure from the designer's phone target; the owner confirms or revises Q16 before the rotation build starts — revisit when a phone client exists.`
- `[OPTIONS] RL-C8 The spare in K = 1 leaves — spec/exit.md 3: a spare under every leaf, paid to the member at E; review M7: without sales it is dead host capital — options: keep the current spare; set it to the minimum the payout rule needs; remove it from K = 1 leaves — choice: the minimum, as the default host term, so the ladder's capital is about halved (section 6); the member's protection is its capacity payout, not the spare — revisit if a K = 1 spare is ever given a use (it cannot be sold, 02).`

## 11. Tests and signet proofs

LADDERING-DESIGN 13: R1 to R17 and R2a to R2h, regtest, multi-process. Added:

- R-RL-1 (lands with 02, not with the first rotation build): a member with three channels (two sales) is carried into one channel in Y with exactly the sum of its balances less the move fee.
- R-RL-2: a member raises its capacity at rotation; Y's channel output equals the new capacity + P(R); the room price is charged exactly.
- R-RL-3 (lands with 02): a K > 1 member above coverage absent on every day: its wallet publishes its path and chain before E with its reserve coin; its total on chain equals its balance less fees.
- R-RL-4: release instead of co-sign: a member who moved by Lightning signs R_m and goes offline; on the closing day the host spends X's leaf with the release; the host's change equals the arithmetic exactly.
- Signet milestone: a ladder of 3 rungs over 3 signet days with 4 members each, one absent member, one departure, one room increase; all coins recovered and logged in FUNDS.md.

## 12. Dependencies

- Design 2 in code, the channel engine (opening states with a carried balance), Slice 2 payments (the Lightning path).
- `spec/close.md` (PR #210) and its code (PR #214).
- Feature 1 (b′) for open point 11; feature 2 for chains and coverage; feature 8 for phones; feature 9 for the window notices.
- Owner: row 137's final answer; RL-C2's cadence; RL-C4's release versus waiver; Q16 (a) desktop first, tentative, confirmed or revised before the rotation build (RL-C7, feature 8).

## 13. Effort estimate

SAFE lane (transaction building, the safety rule, the signer, the journal).

| Piece | Builder-days |
|---|---|
| LADDERING-DESIGN acceptance (its PR 1) and spec PRs 2 to 4, `move.md`, two reviews each | 14 |
| Host scheduler and zero-balance combined transaction (PR 5) | 6 |
| Pre-shared nonces and host deterministic signer (PR 6) | 6 |
| Member migration engine, dates, attention, screens (PR 7) | 6 |
| Lightning path (PR 8) | 5 |
| Close-into-next with balances (PR 9) | 6 |
| Partial close, censorship, stopped ladder (PR 10) | 8 |
| Full-scope additions (multi-channel carry, room at rotation, coverage check, release, day-long windows, minimum spare) | 8 |
| Tests R1 to R17, R2a to R2h, R-RL-1 to R-RL-4, signet milestone (PR 11) | 12 |
| **Total** | **about 71** |
