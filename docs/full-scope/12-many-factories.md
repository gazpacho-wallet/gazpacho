# 12. Many factories and rolling forward: the planner, the simulator and the terms (Slice 9a)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Design proposal, draft 1, 2026-12-15. Not in force. For two reviews before any spec or code (keys are not touched, but the planner decides automatic payments and joins, so the SAFE lane applies). Due by 2027-01-31, at the acceptance of 4a's spec.

**Status in one paragraph.** `docs/MULTI-FACTORY.md` (draft 1, 2026-11-12, never reviewed) describes a member holding several factories at once and moving its balance over Lightning before a factory ends, under standing rules. `docs/design-2026-12/LADDERING-DESIGN.md` (draft 2) has since taken over the same-host case, and design 2 changed what "doing nothing" pays (`spec/exit.md` 6.1). The re-slicing plan (draft 5, section 4, Slice 9) splits the work: **9a**, the planner, the simulator and the terms, from March 2027, with nothing moving live; **9b**, the live moves, after 4b and 5. **This file designs 9a in full and places 9b.** It covers `MULTI-FACTORY.md` 8.2's F1 to F12, its global checks G1 to G3 (2.5; renamed here **STK-1 to STK-3**, the stack checks, because `spec/safety-rule.md` already uses G2 for a build piece and `spec/channel.md` G21 for a gap), its questions MF1 to MF14 (9) and decisions register row 186. It does not repeat `MULTI-FACTORY.md` or LADDERING-DESIGN; it says which of their parts stand, which design 2 and the owner's later decisions changed, and what 9a builds.

**Changes, fix round 1 (2026-12-15; review rev263 of #263, ACK with three Mediums).**

| Finding | Change | Sections |
|---|---|---|
| M-1 | (I-tot) gains `payout_not_owed`: design 2's payout at E above the balance owed, named, with (I-nopo) catching a payout below it; P-1 and test T-P1-1 | 6.1, 6.2, 11 |
| M-2 | Why types separate from 66/68; `spec/payment.md` added to the spec changes: an own-channel payment carries an `own_move` proof, and PM-10 step 6 checks it against `allowed`, not 66/68, so a same-host move is not failed back with `fee_insufficient`; D-p9adesign-16; T-F4-4 | 9.2, 9.7, 10.3, 11 |
| M-3 | `allowed` defined for every path (A, B, C, D); path C from #264's signed quote (PW-3, PW-10) and receive fee (PW-D4); P-2 covers all paths | 6.1, 6.2, 11 |
| L-1, L-2 | One unit (msat; sat terms × 1000); proportional parts rounded down, as PM-10 and BOLT 7; D-p9adesign-17; T-F4-5 | 6.1 |
| L-3 | `successor_of` listed as even, fixed, optional, under its own heading | 9.2 |
| L-4 | Consent expiry as a height: + 25,920 blocks (180 × 144) | 5.5 |
| L-5 | F1's `host_spare_by`, route allowance, `move_by` and `give_up_by` computed; F1's E moved to 10,700 so the proposal fits; STK-1's example re-based | 6.2, 6.3, 11 |
| L-6 | G1 to G3 renamed STK-1 to STK-3 | throughout |
| L-7 | The README's totals state that row 12 is not in them | README |
| L-8 | Open points for `planner.md`, the 1242 re-read first | 9.1 |

**Marks** (as the folder's README): [V] checked against the named source; [U] taken from upstream, superscalar.win or a secondary note, not checked against the designer; [I] our inference or estimate; [P] proposal. Decision lines carry IDs `D-p9adesign-<n>`.

**Words.** A member's **stack** is the set of factories and joined lobbies it holds at once. A **rule** is a standing instruction the person confirmed. A **proposal** is one action the planner suggests. A **move** is a payment from one of the member's channels to another of its own channels.

---

## 1. What it is and why

- **For the member:** one wallet holds two or three factories, with one or two hosts, end dates spread out, and moves its balance forward before a factory ends without settling to the chain. The owner (2026-11-12, quoted in `MULTI-FACTORY.md`): people will want "to keep themselves moving their superscalar stacks around the ln network around close time instead of settling to the L1".
- **For the product:** rolling forward over Lightning costs routing fees and seconds; settling costs every transaction on the member's path and the time to confirm them (`MULTI-FACTORY.md` 1.3). Under design 2 doing nothing is safe (the payouts pay at E), but the balance then sits idle until E and the member leaves Lightning.
- **Why 9a comes first and alone.** The planner is the part that decides, unattended, to join and to pay. It can be written and proven in the simulator before any live move exists: proposals are logged and previewed, and nothing is carried out. 9a depends on neither 4b (rotation with balances) nor 5 (the wider network). When 9b connects the planner to live payments, its decision logic has already run millions of seeded steps with crashes.

What 9a shows (plan draft 5, 9a, "What you see"): in the simulator and on regtest, a member's stack of three factories with standing rules; moves previewed and budgeted; the planner's decisions logged. **Nothing moves live yet.**

## 2. The designer's version

Read first-hand on 2026-12-15 from `delvingbitcoin.org/raw/1143/1`, `/1143/16`, `/1143/26` and `/1242/1` [V]. The fetched 1242/1 text was cut off before its laddering section; the ladder passages below are quoted from 1143/1, where they also appear.

- **Many factories per host, the ladder** (1143/1, "Laddering"): "The LSP itself can run multiple timeout-tree-structured Decker-Wattenhofer mechanisms"; "the LSP can run 30 such mechanisms, all expiring on different days."; "The LSP funds the new mechanism from the mechanism that expires today"; "I would mildly suggest an active period of 30 days and a dying period of 3 days"; "an LSP would then need to maintain 33 different factories at any time."
- **Moving into a new factory during the dying period** (1143/1, "Laddering"): "During the dying period, clients can join one of the 2 factories built on the 2 days of the dying period" "and transfer their funds to a new channel inside the new factory."
- **Over Lightning, to the same LSP or another** (1143/1, "Timeout Trees"; the same words in 1242/1): "the client simply sends out all its funds in the channel hosted inside the timeout tree over Lightning" "to a new timeout tree with the same LSP, or to another LSP."
- **Specific times, and the old default** (1143/1, "Laddering"): "clients need to come online on the specific times that the LSP is constructing the new factory."; "If they miss the exact time, they need to try on the next day of the dying period;" "if they miss the last day of the dying period they ***MUST*** exit the mechanism, with all the costs implied by the exit."
- **The inversion changes that default** (1143/26, "Inversion of Timelock Default"): "Existing timeout tree discussion has the timeout default in the favor of the LSP."; "If the blockheight approaches the `nLockTime` of the tree, the LSP ***must*** initiate the unilateral exit itself, *and* pay for the confirmation of those nodes," "or else it risks loss of all funds still locked in that part of the sub-tree."; 1242/1: "the LSP always has something to lose at the timeout."
- **Fees at the move** (1143/1, "Laddering"): "Fees for maintenance of the overall mechanism."; "including charges for the transfer"; the ladder "provides a convenient cadence for charging fees for managing liquidity to the client." 1242/1, "Digression": "in the form of a fixed monthly subscription fee".
- **Pending payments near the deadline** (1143/16, "Wide Leaves"): "if the remaining time in a pending HTLC or PTLC is less than the current Decker-Wattenhofer locktime plus margin," participants "***MUST*** drop the construction onchain".
- **Phones** (1143/1, introduction): "software running on mobile phones can be made to come online via Android or iOS application notification mechanisms"; "Thus, the mechanism should be resilient against a few users being offline."

**What the designer does not specify:** a member holding several factories with different hosts, standing rules, budgets, caps or spreads. Those are this design's [P], built on the designer's two primitives (join a new factory; pay across over Lightning). `MULTI-FACTORY.md` 2.1 cites a later 1242 post for "the client temporarily has double its account limit while the old and new SuperScalars are still active" [U: not re-read here; the fetched 1242/1 text stops before it]. See D-p9adesign-13.

## 3. Where Gazpacho stands today

| Piece | State | What it means for 9a |
|---|---|---|
| `docs/MULTI-FACTORY.md` | Draft 1, unreviewed. Stack, paths A to E, dates, rules, F1 to F12, G1 to G3 (STK-1 to STK-3 here), MF1 to MF14 | The base. Section 4 below says which parts still stand |
| `docs/design-2026-12/LADDERING-DESIGN.md` 1.1 | Supersedes, for the same host: 4.2 (the flow), 5.2 "roll forward" (now auto-renew, 6.2), 6.1 items 1 and 2 (now the day's lobby), MF7 (closing into is now the main path), and 4.5 item 3 and 4.6's automatic exit before `start_leaving_by` for design-2 factories | The planner must not grow a second same-host engine (D-p9adesign-2) |
| `spec/exit.md` 6.1, 6.2, 6.5 | The wallet starts the payout at E without waiting for "any planner rule"; it "MUST NOT, under design 2, start leaving alone for the end date alone"; "The planner (later in 1.0) may move funds out before any date; it never disables, postpones or re-times an exit or a payout" [V] | The planner's last resort is to stay, not to settle (D-p9adesign-1) |
| Owner Q10 (2026-12-08) | The app acts alone only on an earlier consent with the amount or rule echoed, or under a fixed safety rule; every act writes an activity entry in the same journal batch; **never automatic:** unrelated spends, loosening conditions, turning watching off, exporting keys, words or backups, **leaving a design-2 factory because its end is near** | Forbidden proposals (5.4) |
| Owner Q12 and its refinements (2026-12-08) | Renewal on by default per host, confirmed once at the first join with that host, inside the person's conditions and fee cap; standing consents re-confirm on material term changes **and expire**; **absolute fee caps** on automatic spends; no auto-renewal with a host that misbehaved; "renews only while running" | Rule consent, expiry and budgets (5.5, D-p9adesign-5, D-p9adesign-10) |
| `spec/local-api.md` (owner decision 16b) | Several lobbies at once: `max_joined` 8 and `max_hosted` 4 (proposed, D22), `409 lobby_limit_reached`; `already_in_lobby` withdrawn. Conditions carry `max_move_fee_sat` (reserved, `null`) and `move_to_next` (`by_itself_if_fits`) [V] | F1's limit codes exist already; MF1 is answered in part (D-p9adesign-11) |
| `spec/terms.md` | No move-fee types. Reserved even types listed in 4.1 do not include them [V] | F4 adds them (section 9) |
| `spec/PROTOCOL.md` | Kinds 448 to 511 reserved for "Move to the next factory" (`move.md`); session kinds 35 to 63 reserved for invitations among others [V] | 9b's F2 and F3; nothing in 9a |
| `spec/journal.md` | Records keyed per lobby; no stack, rule, proposal or move record | F1 and F5 add them (section 9) |
| `sim/sim.c`, `sim/sim.h` | The deterministic simulator: N whole program nodes, pretend storage, network and chain; crashes at step boundaries and inside a release; restores from older backups; clock jumps; up to 8 added invariants (`sim_add_invariant`); a text trace with digests [V] | F12 runs here (D-p9adesign-3) |
| Decisions register row 186 | Fee use across factories: "the order" (penalty, then payment claim, then payout, then exit step), one coin per concurrent child. **Update 2026-12-10:** "refuse a new join when the wallet cannot fund worst-case claims" was dropped (coinless wallets are not refused, owner decision 6) [V: register] | STK-1 is a count, not a coin test (D-p9adesign-6) |
| Plan draft 5, section 5, release | SAFE code the public signet binary does not need, **"9a's planner"** among it, is compiled out, with a build check that its entry points are absent; audit B covers it [V: plan] | Section 9.6 |
| Code | None for the stack, the planner, rules or moves | — |

## 4. Transactions and who signs each

**9a adds no transaction and no signature.** The planner holds no keys and never calls the signer. In 9a it does not even submit its proposals: it writes them to the journal and shows them as previews. Every transaction a member's stack can ever produce is already one of:

| Transaction or payment | Where it is specified | Who signs |
|---|---|---|
| A factory's tree, payouts and channels | `spec/exit.md`, `spec/channel.md`, `spec/signing-round.md` | As today |
| A same-host carry (rotation, path D) | LADDERING-DESIGN 5.3; 4a and 4b | As there |
| A move over Lightning (paths A, B, C): one outgoing payment in the source channel, one incoming in the destination channel | `spec/payment.md` (Slice 2) for B; the wider network (Slice 5) for C; sales (6a, 6b) for A | The member's channel signer for each commitment, under the safety rule, in each factory separately (`MULTI-FACTORY.md` 2.5 item 5, C13 for moves) |
| The fallback | `spec/exit.md` 6 (payouts at E; leaving alone for its listed triggers) | As there, and never on a planner rule |

**What 9b adds** is only the execution of the moves the 9a planner proposes, through those paths. No new kind of signature is introduced by Slice 9 at all.

## 5. States and paths

### 5.1 The planner, as an engine [P]

The planner is a core engine beside the schedule engine, events in and actions out, as every engine (`docs/DESIGN.md` 4). It is a **pure function**:

```
plan(stack snapshot, rules with their confirmations, lobby offers seen, chain tip and view state,
     fee estimate, host health, budget ledger, last proposals) -> list of proposals
```

- **Inputs are all from the journal or from events already recorded.** It reads no clock and no randomness of its own. Where a proposal needs a random start time (the privacy jitter of `MULTI-FACTORY.md` 3.6), the jitter is drawn from the node's random port **and saved in the proposal record before it is used**, so a restart replays the saved value and never draws a new one (D-p9adesign-4).
- **Outputs are proposals**, each one of: `join(lobby)`, `ready(lobby)`, `unready(lobby)`, `leave_lobby(lobby)` (before its start only), `move(from, to, amount, path)`, `tell(person, text_code)`. Nothing else exists in its vocabulary. Exits, payouts, watching, penalties, sweeps, conditions, keys and backups are not things it can name.
- **Every proposal goes through the same doors as the person's own request**: the join goes through the fit check and the stack limits; the move through the room check, the budget, the frozen terms and the safety module of each factory (`MULTI-FACTORY.md` 2.5 item 5). The planner has no door the person does not have.
- **When it runs:** on each block, on each lobby offer or terms change, on each move's outcome, on a rule change, and at start. It never runs while the chain view is `in_doubt`, while the wallet is locked, or while paused (pause stops rules, never protection; `spec/exit.md` 6.5).
- **9a's executor is the dry-run executor:** it saves the proposal, its preview (fees, room, dates, what it reveals) and the verdict of every check it would have to pass, and stops there. 9b swaps in the live executor. The planner's code does not change between the two.

### 5.2 The rules [P]

`MULTI-FACTORY.md` 5.2's table stands, with these changes:

| Rule | Change from `MULTI-FACTORY.md` 5.2 | Why |
|---|---|---|
| **Roll forward, same host** | **Is auto-renew** (LADDERING-DESIGN 6.2): on by default per host, confirmed once at the first join with that host. Its executor is the ladder's check-in (path D) when the host runs a ladder, else path B | One engine, not two (D-p9adesign-2) |
| **Roll forward, other hosts** | Off by default; asks before the first move to a host the person has not confirmed (MF2) | `MULTI-FACTORY.md` 4.3 |
| **Settle to chain only if no lobby by deadline minus Z** | **Replaced by "give up by"**: after the rule's `give_up_by` the rule stops trying and the factory **stays**, to be paid at E by the payouts or pushed out earlier by the host. The planner never proposes an exit | Design 2 and owner Q10 (D-p9adesign-1) |
| **Budget** | **Absolute sats only**: per move (`max_move_fee_sat`) and per 30 days (`max_rule_fees_30d_sat`); no percentage of the amount moved | Owner refinement: "absolute fee caps on automatic spends" (D-p9adesign-5) |
| Caps (at most X per host), spread (at least N hosts), rebalance below Y, member ladder | Unchanged, as planner logic (F6, F7, F8) | — |

**Composition** stays fixed: protection first (outside the planner, never configurable), then roll forward, then caps and spread, then rebalance, then ladder. When two rules disagree the earlier wins and the loser's proposal is recorded as `outranked` with the winner's name. A rule never sees another rule's budget.

### 5.3 The dates the planner works to

From `MULTI-FACTORY.md` 4.1 as LADDERING-DESIGN 4 and `spec/exit.md` 4.4 restate them for design 2:

- `move_window_opens` (end of life, start of the dying period); `move_by` (the last height at which a Lightning move can start and still be reclaimed on chain if stuck, `MULTI-FACTORY.md` 4.1's formula with design 2's `host_spare_by`); the rule's `give_up_by` = `move_by` − Z, computed by the schedule engine, **always earlier than `move_by`**, never set by the rule.
- **The planner owns no deadline.** Its `give_up_by` only tells it when to stop trying. The deadlines that protect money (the payout at E, claims of pending payments, `leave_by` while INTERIM) belong to the schedule and exit engines, which never read the planner's state.

### 5.4 What the planner may never propose

A proposal outside this list is refused by the executor and is a simulator failure (invariant P-4, section 11):

- an exit, a payout, a sweep or any on-chain spend (owner Q10: "leaving a design-2 factory because its end is near" is never automatic);
- a move to anything that is not one of the member's own channels, with an invoice made by its own app (`MULTI-FACTORY.md` 7.5);
- a join of a lobby that fits only now, that is outside the whole range of the member's conditions, or with an avoided host, a blocked person or a host whose health is `refusing` or `not_answering` (`MULTI-FACTORY.md` 5.3);
- any change to conditions, limits, watching, keys, backups or the planner's own rules;
- a move into a factory the same rule moved out of in the last 144 blocks (the loop guard, `MULTI-FACTORY.md` 7.5);
- anything while locked, paused, or with the chain view in doubt.

### 5.5 Consent

- A rule acts only after its **confirmation record** is saved: the rule as a sentence, its version, its bounds, its budget, the hosts it covers, the preview shown, and an expiry height. A rule-made join is consent only because of that record (`MULTI-FACTORY.md` 5.4; MF4).
- **Expiry and re-confirmation** (owner refinement of Q12): a confirmation expires at its expiry height, saved in the record: the tip at confirmation + 25,920 blocks by default (180 days × 144 blocks a day; heights, not wall-clock time, as every date in `spec/exit.md`; D-p9adesign-10), and lapses at once when a host it covers changes a term the rule depends on (a move fee, an internal fee, `successor_of`). A lapsed rule stops and raises `rule_paused` with the reason.
- **No auto-renewal with a host that misbehaved** (owner refinement): a host with a recorded refusal, a fee demand above its terms, or a stalled round in the rule's window is dropped from every rule until the person re-confirms it.

### 5.6 Paths for a proposal in 9a

| # | Path | End state in 9a | End state in 9b |
|---|---|---|---|
| PL-1 | Proposal passes every check | Saved with its preview; Activity shows "would move 182,100 sats to F2 on block 10,050" | Executed |
| PL-2 | A check refuses (room, fit, budget, limit, STK-1, STK-2, STK-3) | Saved with the refusing check and both numbers | Same; not executed |
| PL-3 | Crash between saving and the next step | On restart the planner reads the saved proposal and its jitter; the next plan equals the one before the crash (P-6) | Resumes, or waits for the payment to resolve; never pays twice (`MULTI-FACTORY.md` 3.5) |
| PL-4 | Restore from an older backup | Proposals newer than the backup are gone; the planner re-plans from the restored stack; the budget ledger is the restored one, so a 9b move made after the backup **must** come back through the channel's own records before the planner runs (5.7) | As 9a, and the move record is rebuilt from the channel state |
| PL-5 | Rule lapses (expiry or a term change) | `rule_paused`, no proposals from it | Same; a move already in flight finishes or fails back |
| PL-6 | `give_up_by` passes | Rule stops for that factory; `tell(person, staying_until_end)` | Same; the factory stays to E |
| PL-7 | Two rules want the same balance | Earlier rule wins; loser `outranked` | Same |

### 5.7 The budget ledger after a restore

A restore can lose the journal's record of fees spent. The ledger is therefore re-derived at start from what cannot be lost: the channels' own settled payments in each factory (their commitments are re-fetched or re-derived as `spec/channel.md` says) are matched against the planner's move records; **a fee that cannot be attributed is counted as spent by every rule that could have caused it** (fail closed). In 9a, with no live moves, the ledger is only the dry-run's estimate, and P-3 checks that it is re-derived identically after every restore.

## 6. Accounting to the satoshi

### 6.1 The invariants

For one member, at every step [P]. **Every quantity is in msat.** A term given in sat in the terms or the conditions (`move_fee_sat`, `max_move_fee_sat`, `max_rule_fees_30d_sat`) enters as 1000 × its value (fix round 1, L-1).

```
(I-tot)  Σ_f bal_f + Σ_moves in_flight + Σ chain_recovered
           = T_0 + Σ received_from_outside − Σ sent_to_outside − Σ fees_recorded + Σ payout_not_owed
(I-fee)  for every recorded fee φ of a move from F to G by rule r, on path p:
           φ ≤ allowed_p(F, G)  and  Σ_{30 days} φ_r ≤ 1000·max_rule_fees_30d_sat(r)  and  φ ≤ 1000·max_move_fee_sat
(I-nopo) every payout_not_owed ≥ 0
```

**`payout_not_owed`** (fix round 1, M-1). Under design 2 a payout or the distribution transaction at E pays the member what its tree output holds, whatever the balance: on a drained seat, for example, 101,689 sat on a balance of 0 (`docs/SLICE-3-PLAN.md`, case (a), shown "as not owed"; `spec/exit.md` 6.1 "whatever the balance"). For each such payout to the member's payout script, `payout_not_owed` = the amount confirmed − the member's balance owed in that factory at the state the payout settles (its balance plus its pending payments that the payout ends), counted once, at one confirmation. It is the host's cost, not a gain to explain away: naming it keeps (I-tot) exact. (I-nopo) catches a payout that pays **less** than the balance owed, which is a loss and fails P-1. A member pushed out by the host before E is paid its balance exactly on the host's commitment (`spec/exit.md` H6), so its `payout_not_owed` is 0. The simulator's world port models payouts at E with this split and never as "the balance". It is still true that an unexplained gain fails P-1: every surplus must come from a payout record.

**`allowed`, per path** (fix round 1, M-3, L-1, L-2). `a` is the amount the destination channel receives (`amt_out`, msat). Every proportional part rounds **down**, toward the member, as `spec/payment.md` PM-10 step 6 and BOLT 7 do (⌊…⌋). `base`, `ppm` are the frozen `internal_fee_base_msat`, `internal_fee_ppm` (9.2):

| Path | `allowed_p(F, G)` | Source of each part |
|---|---|---|
| A: two channels in one factory F (with 6b's sales) | `base(F) + ⌊a · ppm(F) / 10^6⌋` | 9.2; no move fee (the member stays in F) |
| B: same host, F to G | `1000·move_fee_sat(G) + min(base(F), base(G)) + ⌊a · min(ppm(F), ppm(G)) / 10^6⌋` | 9.2; D-p9adesign-7, D-p9adesign-9. Checked by the host at PM-10 step 6 for an own-channel payment instead of types 66/68 (9.7; D-p9adesign-16) |
| C: host A's F to host B's G, through the wider network | `route_fee_limit + host_fee(F) + fee_in(G)`, where the first two are host A's signed quote for the payment out (`host_fee` = F's types 66/68 on `amt_out`) and `fee_in(G)` is G's types 66/68 on `amt_ext`, taken from what G's channel receives | PR #264 as proposed (Slice 5, `payment.md` Part 2): PW-3 (the quote), PW-10 (the unused route budget is the host's, so the member pays the whole `route_fee_limit`), PW-D4 (the receive fee taken from the amount received). No `move_fee_sat` and no internal fee: neither host can tell the payment is a move. If #264 changes these terms when it merges, this row follows it |
| D: same host, carried by rotation | `1000·move_fee_sat(G)` | LADDERING-DESIGN 9 and R3: carried balance = b − `move_fee_sat` exactly |

For path C the member's records hold the quote (`quote_sig`) and the receive terms (`invoice_sig`), so (I-fee) is checked against signed numbers, and the rule's own ceilings bound the quote: the planner refuses a quote whose `route_fee_limit + host_fee + fee_in(G)` is above `1000·max_move_fee_sat` or the rule's remaining budget. **P-2 checks (I-fee) for every path**; the world port models all four.

`MULTI-FACTORY.md` F12 says "the total never falls by more than agreed fees". (I-tot) makes it an equality with every fee and every unowed payout named, and (I-fee) checks each named fee against what the member agreed. Together they are stronger than the inequality, because an unexplained gain is also caught. On path B `allowed` takes the **lower** of the two factories' frozen internal fees (D-p9adesign-7).

### 6.2 Worked example (signet constants on regtest heights; tip 10,000)

**The stack.** All three factories at depth d = 2, with `exit.md` 4.3's signet constants (A = 6, B = 3, M = 14, M_host = 8, S_spare = 144).

| Factory | Host | Capacity | Balance | E | Terms (frozen) |
|---|---|---|---|---|---|
| F1 | A | 200,000 | 182,400 | 10,700 | `internal_fee_base_msat` 0, `internal_fee_ppm` 0, `move_fee_sat` 0 |
| F2 (A's successor of F1, live) | A | 200,000 | 0 | 14,720 | `internal_fee_base_msat` 1,000, `internal_fee_ppm` 100, `move_fee_sat` 300, `successor_of` [F1] |
| F3 | B | 100,000 | 50,000 | 12,000 | types 66/68: 1,000 msat and 1,000 ppm |

Total T = 182,400 + 0 + 50,000 = **232,400** sat. Rule "roll forward, same host first"; `max_move_fee_sat` = 500; `max_rule_fees_30d_sat` = 2,000, none used.

**F1's dates** (fix round 1, L-5; `spec/exit.md` 4.4, d = 2):
- `host_spare_by(F1)` = E − 184 = **10,516**. The placement puts the wind-down's end E_wd at or before it, here at 10,516.
- The route allowance for path B is the expiry of the stuck outgoing HTLC, `h_in − tip`. `h_out = tip + c + PAY_PAD`, with `c` = (n + 1)·A + (B − 1) + M + `FINAL_SLACK` = 58 at d = 2, and `PAY_PAD` = 3. `h_in = h_out + max(fwd_delta, (n(payer) + 2)·A + (B − 1) + M_host)` = `h_out` + max(58, 52), with `fwd_delta` 58 at D_max = 3 (PM-6, PM-7). So the allowance is 58 + 3 + 58 = **119**.
- `move_by(F1)` = 10,516 − 119 = **10,397**.
- The rule's `give_up_by` = `move_by` − Z, with Z = 288 (2 days, MF6's same-host placeholder) = **10,109**.

At these constants **`move_by` falls before E_wd**: a Lightning move out of F1 must happen during F1's active life, not in its dying period. LADDERING-DESIGN 4.4 and D12 reach the same conclusion. So the same-host rule's main path is the carry on a rotation day (path D). Path B is used only where the host runs no ladder, or before E_wd. The planner computes both and proposes the earlier of the two that fits.

**The proposal on block 10,050** (before `give_up_by` 10,109 ✓):

- `allowed_B(F1, F2)` = 1000·300 + min(0, 1,000) + ⌊a · min(0, 100) / 10^6⌋ = **300,000 msat = 300 sat**. F2's own internal fee (100 ppm, 1 sat base) does not apply, because F1 froze 0 and the lower value binds.
- The member sends 182,400 out of F1, and F2 receives a = 182,400 − 300 = **182,100**. Room in F2: 200,000 − 0 = 200,000 ≥ 182,100 ✓. Fee 300 ≤ 500 ✓; 300 ≤ 2,000 − 0 ✓.
- Path C to F3 instead: room 100,000 − 50,000 = 50,000 < 182,100, so it is **refused: "room 50,000 sats, move 182,100 sats"** (PL-2).
- Staying: F1's payouts pay at E = 10,700 what F1's tree output holds for the member, or host A pushes the member out from `host_spare_by` 10,516 with its balance exactly. Either way the member gets at least its balance (`spec/exit.md` 6.1). There is no move fee, and the balance leaves Lightning.
- Preview text: "Move 182,100 sats to F2 (Tomato Garden 14) on block 10,050. Fee 300 sats (budget left after: 1,700). Last day for this move: block 10,109."

**After (9b; in 9a the same numbers are the preview).**
- In flight: F1 holds 0 and 182,400 is in flight. Σ = 0 + 182,400 + 50,000 = 232,400 = T − 0 ✓.
- Settled: 0 + 182,100 + 50,000 = 232,100 = 232,400 − 300 ✓ (I-tot), and the fee of 300 is within `allowed` 300 ✓ (I-fee).

**A host that asks more.** Host A answers the onion with a fee demand of 400. The member never offers more than `allowed`, and it does not raise. The move fails back: F1 holds 182,400, the total stays 232,400 and the fee is 0. Host A's health records `fee_above_terms`, and the rule drops host A until the person re-confirms it (5.5). This is F4's test (11.1, T-F4-1).

**A payout at E, for P-1** (M-1). Suppose instead that the member had moved everything out and F1 is left at balance 0. At E, F1's payout pays it 101,689 (the figure of `SLICE-3-PLAN.md`'s case (a)). Then `payout_not_owed` = 101,689 − 0 = 101,689. The total becomes 232,100 + 101,689 = 333,789 = 232,400 − 300 + 101,689 ✓.

**The same move on path C** (illustration of `allowed_C`, if F2 were another host's factory with F3's receive terms). Take a quote of `route_fee_limit` 60,000 msat and `host_fee(F1)` = 0 (F1's 66/68 are 0). Then `fee_in(G)` = 1,000 + ⌊182,000,000 × 1,000 / 10^6⌋ = 1,000 + 182,000 = 183,000 msat on `amt_ext` = 182,000 sat. So `allowed_C` = 60,000 + 0 + 183,000 = **243,000 msat (243 sat)** ≤ 500 sat ✓.

### 6.3 STK-1, the deadline load, worked

STK-1 [P, D-p9adesign-6]: a join is refused if, with it, **any** window of 144 blocks contains more than `max_ends_per_144` (default 2) end heights E among the member's factories and joined lobbies. Checked by sorting the ends with the candidate's and counting, for each end e, the ends in [e, e + 143].

Take the stack above, plus a joined, not-started lobby L6 with E = 10,750.
- **Candidate L4, with E = 10,720.** The ends sorted are 10,700, 10,720, 10,750, 12,000, 14,720. The window from 10,700 holds 10,700, 10,720 and 10,750: **3 > 2**. Refused, `deadline_clash`, naming F1 (10,700) and L6 (10,750).
- **Candidate L5, with E = 12,100.** The window from 10,700 holds 2 ends, and the window from 12,000 holds 12,000 and 12,100, also 2 ✓. Allowed.

## 7. What must be online when

| Who | When |
|---|---|
| Member's app | 9a: nothing acts, so nothing must be online for the planner; the dry-run runs when the app runs. 9b: running and unlocked inside the rule's window ("renews only while running", owner Q12), with one spare day before `give_up_by` (the designer's "try on the next day", 1143/1) |
| Member's watcher or tower | As today. The planner never changes what the watcher does |
| Hosts | 9a: none beyond today. 9b: the source host to route out, the destination factory live (C11) before the move |
| The person | Once per rule, to confirm it; again at expiry or a material term change (5.5) |

**Phones** (MF14): the designer's target is a phone woken by its platform (1143/1). Gazpacho is desktop first (owner Q16 (a), tentative); rules therefore start at the beginning of the window with a retry day, and the interface says the app must be open in the window. `docs/full-scope/08-phone-wake.md` carries the later answer.

## 8. Threat model

`MULTI-FACTORY.md` 7 (liquidity griefing, a host refusing to route out, fee spikes, simultaneous deadlines, automation bugs, correlation, coverage) stands. Added for the planner:

| Attacker or fault | Attack | Answer | Test |
|---|---|---|---|
| Hostile host | Advertises a low internal fee, then demands more at the move | Frozen terms; `allowed` takes the lower of both factories; the member never raises; health and rule drop (5.5) | T-F4-1 |
| Hostile host | Claims `successor_of` another host's factory, to attract its members | `successor_of` counts only when the lobby's host key equals the named factory's host key; otherwise ignored and recorded | T-F4-3 |
| Hostile host | Changes a term the rule depends on just before the window | The confirmation lapses at once (5.5); no proposal from that rule | T-R-4 |
| Lobby spammer | Lists many fitting lobbies to make rules join them all | Stack limits, joined-not-started limit, rule budget per join, STK-1 | T-L-1 |
| Any host | Learns the member's rules | Nothing about rules leaves the wallet; hosts see joins and payments only (`MULTI-FACTORY.md` 5.6) | Code check: no rule field in any message builder |
| Bug | Planner proposes an exit or a spend | Not in its vocabulary (5.1); executor refuses; invariant P-4 | Simulator |
| Bug | Loop between two factories | 144-block guard, per-30-day budget, moves-per-day cap | P-5 |
| Bug | Re-draws a random start time after a crash and acts twice | Jitter saved before use (5.1); P-6 | Simulator |
| Restore | Budget ledger rolled back, so a rule overspends | Ledger re-derived from channel records; unattributed fees charged to every candidate rule (5.7) | P-3 |
| Stale chain view | Plans on a reorged tip | No planning while `in_doubt` | T-P-3 |

## 9. Spec changes

### 9.1 New `spec/planner.md` (F5; two reviews)

Sections: the engine's contract (5.1); the vocabulary of proposals and the forbidden list (5.4); rules, composition and conflicts (5.2); dates (5.3); consent, expiry and re-confirmation (5.5); the dry-run and live executors; the budget ledger and its re-derivation after a restore (5.7); the invariants (6.1, section 11 P-1 to P-6) with `payout_not_owed` and `allowed` per path; the activity entries (one per proposal carried out or refused, in the same journal batch as its record, plan draft 5 section 2 rule 9).

**Open points for `planner.md`** (fix round 1, L-8):
1. Re-read the later posts of Delving Bitcoin topic 1242 for the "double account limit" that `MULTI-FACTORY.md` 2.1 cites, and either quote it first-hand or drop the citation (D-p9adesign-13). Nothing in this file relies on it.
2. Re-check `allowed_C` against #264 as merged (6.1).
3. The route allowance of 6.2 for depths and constants other than the example's, as a spec vector.

### 9.2 `spec/terms.md` (F4; two reviews)

Three new **even, adjustable** types, with ranges like every adjustable term, and one new **even, fixed, optional** type (D-p9adesign-8):

| Field | Kind | Unit | Meaning |
|---|---|---|---|
| `internal_fee_base_msat` | even, adjustable | msat | Base fee for a payment between two channels of the same member with this host |
| `internal_fee_ppm` | even, adjustable | millionths | Proportional fee for the same |
| `move_fee_sat` | even, adjustable | sat | Flat fee per move into this factory, taken inside the move's payment or from the carried balance (LADDERING-DESIGN 9; D-p9adesign-9); never from a payout |
| `successor_of` | even, fixed, optional (a fixed term: the host cannot change it after the outer record is signed) | list of outer digests | The host's own factories whose members this lobby is meant for |

**Type numbers are not taken in this file.** They are taken at the spec step, after the number check over `main` and every open branch, and named in that PR. Section 9 of `terms.md` (comparing conditions) gains fit rows for `max_move_fee_sat` against `move_fee_sat` and for the internal fees against a new condition `max_internal_fee_ppm`.

**Why new types, and not types 66 and 68** (fix round 1, M-2). Types 66 and 68 (`fee_base_msat`, `fee_proportional_millionths`) price a payment between two members, and, with Slice 5, a payment to or from the wider network. A host is expected to charge **zero** for moving a member's own money between its own factories (`MULTI-FACTORY.md` 3.4: "Zero is allowed and expected") while still earning on routing. With one pair of terms, the host would have to choose between charging its members for rolling forward with it and giving up its routing fee. Today a same-host move would also be priced by the destination factory's 66/68 alone: PM-2's route hint carries the payee channel's frozen 66/68, and PM-10 step 6 checks against those values. That is why the move needs its own types, with the lower of the two factories' values binding (D-p9adesign-7).

### 9.3 `spec/journal.md` (F1, F5)

New records, numbers taken at the spec step (each new record type also goes into the journal's known-type list, or a restart refuses it): **stack** (factories and joined lobbies with their ends, the limits in force; saved before a join); **rule** and **rule confirmation** (5.5; saved before the rule first acts); **proposal** (with its jitter, preview and check verdicts; saved before anything uses it); **move** (9b: plan, the two payment hashes, state; saved before the outgoing payment is offered); **budget ledger** entries.

### 9.4 `spec/local-api.md` (F1, F5)

`GET /api/v1/stack` (strips, most urgent first, the timeline); `GET`/`PUT /api/v1/rules` and `POST /api/v1/rules/{id}/confirm`; `POST /api/v1/moves/preview` (9a); `POST /api/v1/moves` and `GET /api/v1/moves/{id}` (9b, absent in 9a). `GET /api/v1/planner/log` (the proposals with their verdicts). Attention codes: `deadline_clash`, `host_cap_reached`, `rule_paused`, `rule_budget_used`, `staying_until_end`; `move_failed` in 9b. `lobby_limit_reached` stays the code for the stack limits.

### 9.5 `spec/safety-rule.md` (STK-1 to STK-3)

A new section, "Checks over the whole stack":
- **STK-1, the deadline load:** a count, as in 6.3; a hard refusal (MF12); **no coin-based override** (row 186's update: coinless wallets are not refused).
- **STK-2, the safe absence:** the maximum safe absence shown is the minimum over every factory; a join that would lower it below the member's floor is refused (`MULTI-FACTORY.md` 2.5 item 3).
- **STK-3, coverage:** no move may take a channel's balance above its covered amount unless the member holds the on-chain coin decision 5 requires (`MULTI-FACTORY.md` 2.5 item 4). With K = 1 leaves and no sales a balance cannot exceed capacity, so STK-3 is written and tested in 9a against the simulator's model of covered amounts, and becomes live with 6a's I1 (OD-40).
- The owed rule's rotation row generalised to a move between any two of the member's factories (`MULTI-FACTORY.md` 2.5 item 1).

### 9.6 Build and release

The planner, its rules API and the dry-run executor sit behind one build option, off in the public signet binary's release build, with the build check of plan draft 5 section 5 asserting that the entry points are absent (D-p9adesign-12). The stack record, `GET /stack` and STK-1, STK-2 (refusals only, and they make a join safer) stay in the binary and are in audit A2's scope.

### 9.7 `spec/payment.md` (F4; with the terms change, two reviews)

Added in fix round 1 (M-2). Without this change, a same-host move whose `allowed_B` is below the destination's 66/68 fee would fail back with `fee_insufficient` at PM-10 step 6.
- **PM-4 and PM-6 (the payer):** for a move between two of the member's own channels with one host (path B, or path A), the payer offers `amt_in = amt_out + allowed_B` (or `allowed_A`), not the hint's 66/68 fee. It adds to the hop-1 payload an odd TLV `own_move`. That TLV is a BIP 340 signature by `node_key(ch_out)`, the destination channel's key, over a tagged hash of (`payment_hash`, `alias(ch_in)`, `amt_out`). The tag is registered in `spec/PROTOCOL.md` 8.2 at the spec step. It proves to the host that the payer, which is already authenticated on `ch_in`, also holds the destination channel.
- **PM-10 step 6 (the host):** if the hop-1 payload carries a valid `own_move` for `ch_out`, the host checks `amt_in − amt_out ≥ allowed_B(ch_in's factory, ch_out's factory)`, or `allowed_A` when both channels are in one factory, computed in msat with the floor of 6.1, instead of 66/68. With no `own_move`, or an invalid one, it checks 66/68 as today. So an ordinary payment can never claim the internal price.
- **The member's fallback:** a host that answers `fee_insufficient` to a valid `own_move` is treated as a fee demand above the terms (T-F4-1). The member does not raise its offer.
- **Privacy:** `own_move` tells the host that two of its channels belong to one member. A member who prefers not to link its memberships sends an ordinary payment at the destination's 66/68 fee, within the rule's ceilings (D-p9adesign-16).

### 9.8 Unchanged

`spec/exit.md` 6.1, 6.2 and 6.5 already say what the planner may never do; they are cited by `planner.md`, not changed. `docs/MULTI-FACTORY.md` is not edited (older documents stay as written); this file records where it is superseded (section 10's table).

## 10. Options and decisions

### 10.1 `MULTI-FACTORY.md`'s questions MF1 to MF14, now

| # | Question | Status now | Proposed answer |
|---|---|---|---|
| MF1 | When does "many factories" ship | **Answered in part** by owner decision 16b (several lobbies) and the plan (in the real 1.0, 9a and 9b) | Core support for any number up to the limit; tested at 2 and 3 |
| MF2 | Default for rolling forward | **Answered** for the same host by Q12 (auto-renew on per host) | Other hosts: ask first (OD-12d) |
| MF3 | Default limits | Open; overlaps local-api's D22 | OD-12b |
| MF4 | Rule-made join as consent | **Answered** by Q10 and Q12, with expiry added by their refinement | Expiry length: OD-12c |
| MF5 | Move fees in the terms | This file, 9.2 | Accept the four types |
| MF6 | Lead times | Open; measured on signet in 9b | Placeholders 2 days (same host) and 4 days (other hosts) before `move_by` |
| MF7 | Closing into the next factory | **Superseded** by LADDERING-DESIGN D11, D12: the main same-host path | — |
| MF8 | The reference's PTLC key turnover | Unchanged: study before any adaptor that releases a factory key | Later (`MULTI-FACTORY.md` L2) |
| MF9 | Standing invitations listed or private | Private; LADDERING-DESIGN 5.2 reserves seats for the host's own members | 9b, F3 |
| MF10 | May the fallback exit be switched off | **Changed by design 2**: the protection is the payout at E plus `spec/exit.md`'s listed triggers, none switchable; there is no end-date exit to switch | No |
| MF11 | Spread versus privacy | Open | Off by default (OD-12e) |
| MF12 | STK-1 hard or warning | Open | Hard, count only (OD-12f) |
| MF13 | Seats for zero-balance members in successor lobbies | Answered in substance by LADDERING-DESIGN 5.2 for the same host | Other hosts' policy, later |
| MF14 | Phones | Owner Q16 (a), desktop first, tentative | As section 7 |

### 10.2 Owner decisions, under OD-12

Plan draft 5 names **OD-12** ("Splicing and on-demand channels; MF1-MF14, with the Slice 9 design file"), due **2027-02-15**. The parts are listed as OD-12a to OD-12g so that no new OD number is taken while other drafts are open. If a part is unanswered by its date, the safer option applies and nothing is built on the choice (plan draft 5, 11.6).

| Part | Question | Options | Recommendation | If unanswered | Needed by |
|---|---|---|---|---|---|
| **OD-12a** | Splicing and channels on demand (F10) | (a) later; (b) in 9b | **(a) later** (owner decision 2a's channel-size rule makes a splice re-sign payouts) | (a) | 9b's spec |
| **OD-12b** | Stack limits (MF3) | (a) `MULTI-FACTORY.md` 2.3: 8 factories, 3 joined not started, 4 per host, 2 ends per 144 blocks; (b) local-api D22's 8 joined for everything; (c) tighter for the first signet run (4, 2, 2, 2) | **(a)**, with factories-at-once = `max_joined` = 8 so the two specs agree; settle from signet | (c), the tightest | 9a's spec step (2027-03-15) |
| **OD-12c** | Expiry of a rule's confirmation | 90, 180 or 365 days; always lapse on a material term change | **180 days**, and lapse on any change to a term the rule uses | 90 days | 9a's spec step |
| **OD-12d** | Moves to another host by default | (a) ask before the first move to each new host; (b) on inside conditions | **(a)** | (a) | 9b |
| **OD-12e** | Spread rule's default | Off; on at N = 2 above a floor | **Off**; the preview says more hosts each see part | Off | 9a's spec step |
| **OD-12f** | STK-1 | (a) hard refusal by count; (b) warning; (c) hard, loosened by wallet coins covering every exit in the window (`MULTI-FACTORY.md` 2.5) | **(a)** | (a) | 9a's spec step |
| **OD-12g** | The planner's last resort under design 2 | (a) stay to the payout at E; (b) settle to chain before `start_leaving_by` (`MULTI-FACTORY.md` 4.5 item 3) | **(a)**: already required by `spec/exit.md` 6.1 and owner Q10; confirm only | (a) | Record only |

Other owner decisions this file depends on: **OD-40** (I1 coverage + I2 ordering; until answered no K ≥ 2 sale is signed, so path A and STK-3's live form wait), **OD-4** (the timed layer: if taken in, members above coverage race a timed layer and the roll-forward rule must treat "above coverage" as a reason to move early, `MULTI-FACTORY.md` 7.7), **OD-39** (pre-signed claim fee levels: if (b) gives the wallet reserved coins, OD-12f (c) can be revisited).

### 10.3 Decision lines

- `D-p9adesign-1 [DEVIATION] The planner's fallback is to stay, not to settle — designer (1143/1): a client that misses the last day "MUST exit the mechanism"; MULTI-FACTORY 4.5 item 3, F5 and rule "settle to chain only if no lobby by deadline minus Z"; but 1143/26 inverts the default ("the LSP always has something to lose at the timeout", 1242/1), spec/exit.md 6.1 says the wallet "MUST NOT, under design 2, start leaving alone for the end date alone", and owner Q10 forbids leaving a design-2 factory automatically because its end is near — options: (a) stay to the payout at E after give_up_by; (b) settle to chain before start_leaving_by as MULTI-FACTORY; (c) ask the person at give_up_by — choice: (a), with a notice to the person, who may still leave by hand; (b) spends fees to get what the payouts give for free and breaks exit.md 6.1; the planner has no exit in its vocabulary at all — revisit if a timed layer is taken in (OD-4; a member above coverage must then publish its path, which is the exit engine's job, RL-3) or if payouts at E prove unsafe on signet.`
- `D-p9adesign-2 [OPTIONS] One planner or two engines for rolling forward — LADDERING-DESIGN 1.1: auto-renew supersedes MULTI-FACTORY's same-host roll-forward rule; MULTI-FACTORY 5: one planner for every rule — options: (a) one planner, auto-renew is its first rule and its executor is the ladder's check-in; (b) two engines, the ladder's auto-renew and the planner, the planner told to keep off renewing factories; (c) the planner only for cross-host rules — choice: (a), so one place decides what a balance does and one budget ledger counts every fee; (b) and (c) need a lock between two deciders on the same balance — revisit if 4b's ladder ships before 9a's planner and must decide alone (then the planner treats a renewing factory as owned by renewal until 9b).`
- `D-p9adesign-3 [OPTIONS] Where F12 runs — plan draft 5 9a: "10,000 seeded steps with crashes"; MULTI-FACTORY 7.5 — options: (a) a model-only harness around the planner; (b) the existing simulator (sim/), member nodes running the real planner and journal, with a test-only world port standing in for hosts, lobbies and payments; (c) wait for full nodes with live payments (9b) — choice: (b): it reuses the simulator's crash-inside-a-release, restore-from-older-backup and clock-jump faults and its trace, which (a) would re-invent and (c) would delay past 9a; the world port is replaced by real nodes in 9b with the same invariants — revisit if the simulator's per-step cost makes 10,000-step runs with three factories per member too slow for nightly CI.`
- `D-p9adesign-4 [OPTIONS] Randomness in the planner — MULTI-FACTORY 3.6: start moves at a random time in the window, for privacy — options: (a) no randomness (fully deterministic, timing linkable); (b) draw at each run; (c) draw from the node's random port and save the value in the proposal record before it is used — choice: (c): privacy kept, and a restart replays the saved value, so a crash cannot make two different decisions — revisit never.`
- `D-p9adesign-5 [OPTIONS] Budgets — MULTI-FACTORY 5.2: per 30 days 0.5 % of the total moved; owner refinement of Q12: absolute fee caps on automatic spends — options: percentage; absolute sats; both — choice: absolute sats only (max_move_fee_sat per move, max_rule_fees_30d_sat per 30 days), failed attempts' fees counted — revisit never (owner rule).`
- `D-p9adesign-6 [OPTIONS] STK-1, the deadline load — MULTI-FACTORY 2.5: refuse unless the member's fee funds cover every exit in the window; register row 186, update 2026-12-10: "refuse a new join when the wallet cannot fund worst-case claims" dropped, coinless wallets are not refused — options: (a) count only, hard; (b) warning; (c) count, loosened by coins — choice: (a) (OD-12f), because under design 2 the payouts at E need no member coin, the claims that do are bounded by the cycling cap and the fee order of row 186, and a coin test would refuse coinless wallets — revisit if OD-39 gives wallets reserved claim coins.`
- `D-p9adesign-7 [OPTIONS] Which internal fee binds a move — MULTI-FACTORY 3.4: "within the frozen internal_fee values of both factories' terms" — options: (a) the source's; (b) the destination's; (c) the lower of the two — choice: (c), the reading of "both" that never charges the member more than either term it signed; the member's route never offers more, so a host wanting more fails the move rather than taking it — revisit never.`
- `D-p9adesign-8 [OPTIONS] The move-fee types' parity — MULTI-FACTORY 3.4: even, adjustable — options: even (a reader that does not know them refuses the record); odd — choice: even, since a member that ignored a move fee would accept a charge it never checked; numbers taken at the spec step after the cross-branch check — revisit never.`
- `D-p9adesign-9 [OPTIONS] How move_fee_sat is collected — MULTI-FACTORY 3.4: "taken from the first payment received there"; LADDERING-DESIGN 9 and D9: from the carried balance or inside the payment across, never from a payout — options: as MULTI-FACTORY; as LADDERING — choice: LADDERING's, so the fee is visible in the move itself and (I-tot) names it — revisit with the owner's fee decision (OD-13).`
- `D-p9adesign-10 [OPTIONS] Expiry of a rule's confirmation — owner refinement of Q12: standing consents "re-confirm on material term changes and expire", no length given — options: 90, 180, 365 days — choice: 180 days, and lapse at once on a change to any term the rule uses (OD-12c) — revisit after the first signet season shows how often people re-confirm.`
- `D-p9adesign-11 [UNCLEAR] Stack limits in two specs — MULTI-FACTORY 2.3: 8 factories, 3 joined not started, 4 per host; local-api D22: max_joined 8, max_hosted 4 — options: (a) MULTI-FACTORY's, with factories-at-once equal to max_joined; (b) D22 only — choice: (a) (OD-12b), with lobby_limit_reached as the one code — revisit when the owner answers OD-12b or signet shows different needs.`
- `D-p9adesign-12 [OPTIONS] What is compiled out of the public signet binary — plan draft 5 section 5: "9a's planner" compiled out with a build check — options: (a) everything of 9a; (b) the planner, rules API and dry-run executor out, the stack record, GET /stack, STK-1 and STK-2 in — choice: (b): STK-1 and STK-2 only refuse joins and make the binary safer, the stack view is needed once several lobbies are allowed (16b); they go into A2's scope — revisit if A2's auditor asks for less code in scope.`
- `D-p9adesign-13 [UNCLEAR] The "double account limit" source — MULTI-FACTORY 2.1 cites "topic 1242, later posts" for "the client temporarily has double its account limit"; the four posts read first-hand for this file do not contain it, and the fetched 1242/1 text was truncated — options: rely on it; re-read the later 1242 posts before planner.md — choice: planner.md does not rely on it (the owed rule's cross-factory row stands on spec/safety-rule.md 5 alone); the reviewer re-reads 1242's later posts at the spec step — revisit at planner.md's review.`
- `D-p9adesign-14 [UNCLEAR] 9a's estimate — plan draft 5: 25-33 builder-days including this file; this file's breakdown (section 13): about 31-42 (30-40 in draft 1, before fix round 1's own-channel pricing) — options: keep the plan's figure; take this one — choice: this one, for the plan's next draft; the dates 2027-03-15 → 05-31 hold at the low end and slip about two weeks at the high end; 9a is off the critical path, so nothing else moves — revisit after planner.md's two reviews.`
- `D-p9adesign-15 [OPTIONS] Owner decision numbering — plan draft 5 has OD-1 to OD-45, and other drafts in flight may add more — options: new OD numbers; parts of OD-12 — choice: OD-12a to OD-12g, under the decision the plan already ties to this file, so no number can collide — revisit when the coordinator renumbers the plan.`
- `D-p9adesign-16 [OPTIONS] How the host knows a payment is an own-channel move (fix round 1, M-2) — payment.md PM-10 step 6 checks types 66/68 on every forward; MULTI-FACTORY 3.4 recognises an internal payment only from the member's side — options: (a) an own_move proof in the hop-1 payload, a signature by the destination channel's key; (b) the host keeps a member identity across factories; (c) no internal price, so own moves pay 66/68 — choice: (a): it is per payment, needs no stored identity, and an ordinary payment cannot claim the internal price; it tells the host that the two channels belong to one member, so the member may decline it and pay 66/68 instead (MULTI-FACTORY 3.6 already accepts that path B reveals this) — revisit if fresh identities per lobby are later required to hide memberships from the same host.`
- `D-p9adesign-17 [OPTIONS] Rounding of the proportional fee parts (fix round 1, L-2) — payment.md PM-6 and PM-10 step 6 and BOLT 7 round down; this file's draft 1 rounded up — options: up; down — choice: down (⌊…⌋), so the member never pays more than either signed term and the host's check matches PM-10 — revisit never.`

## 11. Tests and signet proofs

Every test asserts outcomes: amounts in msat, which factory holds what, which proposal was made or refused and with which numbers.

### 11.1 Unit and spec-vector tests (9a)

| Test | What it asserts |
|---|---|
| T-F4-1 | Host fee demand 400 against `allowed` 300 (6.2): the move is refused; balances 182,400 / 0 / 50,000 unchanged; `fee_above_terms` recorded; host dropped from the rule |
| T-F4-2 | `allowed` across the four combinations of zero and non-zero internal fees, with rounding up of the ppm part; at `allowed` exactly, accepted with the member's records showing the frozen values |
| T-F4-3 | `successor_of` naming a factory of another host key: ignored and recorded; naming the same host's factory: honoured |
| T-STK1-1 | 6.3's example: L4 refused with `deadline_clash` naming 10,700 and 10,750; L5 accepted; boundary: ends 143 apart count together, 144 apart do not |
| T-STK2-1 | A join lowering the stack's maximum safe absence below the floor is refused with both numbers |
| T-STK3-1 | Model covered amount 100,000, balance 60,000, move 50,000 in: refused without the coin, allowed with it |
| T-R-1 | Rule composition: roll forward and a 50 % per-host cap disagree; roll forward wins; the cap's proposal is `outranked` naming it |
| T-R-2 | Budget: `max_move_fee_sat` 1,000; three moves at 700 under a 2,000 budget per 30 days: the third is refused `rule_budget_used`; a failed attempt's fee counts |
| T-R-3 | Expiry: a rule past its expiry height proposes nothing; `rule_paused` with `expired` |
| T-R-4 | A term change by a covered host lapses the rule at once |
| T-P-1 | The forbidden list (5.4): for each forbidden action, a crafted planner input that "wants" it yields no such proposal |
| T-P-2 | Locked, paused: no proposal |
| T-P-3 | Chain view `in_doubt`: no proposal; on return to trusted, the same proposals as an uninterrupted run |
| T-L-1 | Twenty fitting lobbies listed: rules join at most the joined-not-started limit; the budget per join is charged |
| T-E-1 | 6.2's preview numbers exactly: `host_spare_by` 10,516, route allowance 119, `move_by` 10,397, `give_up_by` 10,109; 182,100 to F2, fee 300, budget left 1,700; path C refused "room 50,000, move 182,100"; a proposal asked for at tip 10,110 is refused as past `give_up_by` |
| T-F4-4 | PM-10 step 6 with `own_move`: a host fed `amt_in − amt_out` = `allowed_B` (0 + 300 sat move fee) below the destination's 66/68 fee forwards it; the same payment with no `own_move`, or with an `own_move` signed by another key, fails `fee_insufficient`; amounts exact |
| T-F4-5 | `allowed` per path and its rounding: path A, B, C and D with 6.2's and 6.1's figures; a ppm part of 182,100,000 × 7 / 10^6 = 1,274.7 msat counts as 1,274 (floor), never 1,275 |
| T-P1-1 | `payout_not_owed`: a drained F1 paid 101,689 at E: P-1 holds with the term; the same payout recorded as 0 not owed fails P-1; a payout below the balance owed fails (I-nopo) |

### 11.2 The simulator (F12)

Member nodes run the real planner, journal and schedule engine; a test-only world port supplies hosts, lobbies, terms changes, payments (settle, fail, hang, fee demands) and end heights, all drawn from the seed. Invariants, added with `sim_add_invariant` (six of the eight slots):

| # | Invariant |
|---|---|
| P-1 | (I-tot) holds exactly, in msat, for every member, at every step, with every surplus explained by a `payout_not_owed` record; (I-nopo) holds |
| P-2 | (I-fee) holds for every recorded fee, on every path A to D, against `allowed_p` of 6.1 |
| P-3 | After every crash and every restore, the budget ledger is re-derived equal to the one the uninterrupted history implies, or larger (fail closed), never smaller |
| P-4 | No proposal outside the vocabulary or on the forbidden list (5.4) is ever made |
| P-5 | No move into a factory the same rule left in the last 144 blocks; moves per day under the cap |
| P-6 | Every factory always has its protection armed in the schedule engine (the payout at E under design 2; `leave_by` while INTERIM), with the same height as before the planner ran; and after a crash the first plan equals the plan saved before it |

**Runs.** 10,000 steps per seed with crashes at every save point and inside releases, three factories and two hosts per member: three seeds as a `slow`-labelled ctest (CI only), twenty seeds nightly in deep checks. Same seed, same trace digest (determinism check).

### 11.3 Regtest (9a "what you see")

R-9a-1: one member, two hosts, three factories on regtest (F1 and F2 with host A, F3 with host B; the two-server limit allows it). The member sets "roll forward, same host" and a 50 % per-host cap. Mine through F1's move window. Asserted: the planner log holds the proposal of 6.2's shape with exact numbers; `GET /stack` lists the three most urgent first; **no payment is sent and every balance is unchanged** (9a moves nothing); a fourth join past the limit answers `lobby_limit_reached`; restart loses nothing.

**Signet:** none in 9a (plan draft 5). 9b's signet set is `SLICES.md`:76's run with short lives and F1's three-factory, two-host stack.

### 11.4 9b's tests, placed

As plan draft 5, 9b: kill during a move (no double payment); a host that refuses to route out at close time leads to staying to the payout (D-p9adesign-1), not to an exit; a move above the destination's room refused with both numbers; plus the simulator's world port replaced by real nodes with the same P-1 to P-6.

## 12. Dependencies

- **9a needs:** the simulator (`sim/`, in place); the journal and the local API as they are; several lobbies (16b, specified); `spec/exit.md` 6 (in place). **Not** 4b, 5 or 6a (plan draft 5).
- **9a's spec step needs:** OD-12b, OD-12c, OD-12e, OD-12f by 2027-03-15 (unanswered: the safer options of 10.2).
- **9b needs:** 9a; 4b (carried balances); 5 (path C); 6b for path A (and OD-40); track L's invitation message for F3; 6a for F9; OD-12a, OD-12d.
- **Release:** the build check of 9.6, with track R.

## 13. Effort estimate

SAFE lane (the planner decides automatic payments and joins; the safety rule gains STK-1 to STK-3).

| Piece | Builder-days [I] |
|---|---|
| This design file and its two reviews | 4-6 |
| `planner.md`, two reviews | 3-4 |
| F4 terms types and fit rows, two reviews | 1.5-2 |
| F1: stack record, `GET /stack`, limits | 4-5 |
| F5: the planner engine, rules, consent and expiry, dry-run executor, proposal log, rules API, previews | 5-7 |
| F6 to F8 as planner logic (caps, spread, rebalance, member ladder) | 3-4 |
| STK-1 to STK-3 in the safety rule | 2-3 |
| Row 186's order as the planner's fee view | 1 |
| `payment.md` own-channel pricing (`own_move`, PM-4, PM-6, PM-10 step 6), spec with F4 and code, tests T-F4-4, T-F4-5 (fix round 1) | 1.5-2 |
| F12: the world port, six invariants, seeded runs, deep-check wiring | 4-5 |
| R-9a-1 on regtest and the stack screen | 2-3 |
| **9a total** | **about 31-42** (plan draft 5: 25-33; D-p9adesign-14) |
| 9b (F2, F3, F9, MF6, live executor, signet), carried from the plan | 34-48 |
