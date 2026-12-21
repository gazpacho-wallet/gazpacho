# The full scope: designs for every feature not yet built

Design proposal, draft 2, 2026-12-10. Not in force. For review before any spec or code.

The owner (2026-12-09): "get it all documented in depth to supplement what we have now … the real 1.0 is all the features honestly". This folder holds one in-depth design for each feature of SuperScalar that the current build does not have, plus the release requirements. It adds to the specs (`spec/`), the design notes (`docs/design-2026-12/`), `docs/MULTI-FACTORY.md` and `docs/LIFECYCLE.md`. It replaces none of them. Where a file here disagrees with a spec in force, the spec wins until the change is reviewed and merged.

**Sources, in order of authority:** the designer's posts (Delving Bitcoin threads 1143 and 1242, cited as `1143/n` and `1242/n`, n being the post number), then our own specs and design notes, then superscalar.win and upstream, for comparison only. Where they differ, the designer wins unless a file records a `[DEVIATION]` with its reasons.

**Marks used in every file:** [V] checked against the source; [U] taken from upstream or superscalar.win, not checked against the designer; [I] our own inference, to be confirmed; [P] proposal. Decisions use the project's form: `[DEVIATION|UNCLEAR|OPTIONS|CRITICAL] title — designer/spec position — options — choice and reasoning — what would make us revisit it`.

**What these designs replace.** Every measure of the specs and design notes that exists only for the first milestone is marked `[MILESTONE-ONLY]` there, naming the file and section here that replaces it. The list of all of them, with the slice or gate where each is removed, is [`../MILESTONE-TEMPORARY.md`](../MILESTONE-TEMPORARY.md).

**Every file has the same 13 sections** (03 adds a 14th, its own change list): 1 what and why; 2 the designer's version, quoted; 3 where Gazpacho stands; 4 transactions and signers; 5 states and paths (failures, restarts, a silent party, old states); 6 accounting to the satoshi with a worked example; 7 who must be online when; 8 threat model; 9 spec changes; 10 options and decisions; 11 tests and signet proofs; 12 dependencies; 13 effort.

## 1. The files

An independent verification of this feature list (2026-12-10, "the verification") was built into draft 1. Draft 2 builds in the independent review of draft 1 (PR #217, 2026-12-10, "the review") and the review of the owner's decisions of 2026-12-09 (register rows 246 to 270); section 8 maps every finding to its change.

| # | File | Feature | Recommendation in one line | In the real 1.0? | Lane | Builder-days |
|---|---|---|---|---|---|---|
| 1 | [01-early-leave.md](01-early-leave.md) | Cooperative early leave | (a) pay out over Lightning and walk away; (b) keep key handover excluded (owner Q4), with its rationale corrected (verification M1: a handed-over key lets the host spend a node before E), and revisit with rotation (owner Q17 (a)); add the stateless leaf release (b′), the designer's cooperative-signing option; (c) `close_request` and a departing output at the next rotation | Yes | SAFE | about 25 |
| 2 | [02-liquidity-sales.md](02-liquidity-sales.md) | Liquidity sales | Sales only with K > 1 (K = 1 is "pointless", 1242/1); chained pseudo-Spilman steps, no poison under the current state; **no host-alone path on any stock output** (verification H1); **one successor txid per stock output for life** (review H1); a payout at E on the K > 1 leaf kickoff's output (review M1, owner to confirm); one channel per payment first | Yes | SAFE | about 68 |
| 3 | [03-timed-levels.md](03-timed-levels.md) | Timed Decker-Wattenhofer levels | At most **one** timed layer, the leaf state transaction over K > 1 sub-factories, after K > 1 sales and only if signet shows stock running out; a single-input poison for every output descended from a replaced state; commitments on a replaced anchor revoked at the update (review H2); the timelock cost on the join screen | Conditional, after 2 | SAFE | about 64 |
| 4 | [04-rotation-laddering.md](04-rotation-laddering.md) | Rotation and laddering (M4) | Build `LADDERING-DESIGN.md`; a fixed cadence of k ≤ D days as a host term; day-long windows for desktops; settle exit open point 11 with the release of 1 (b′); spare at its minimum in K = 1 leaves (review M7) | Yes | SAFE | about 71 |
| 5 | [05-member-cap.md](05-member-cap.md) | Lifting the member cap | First count payouts in the size check (with design 2's payouts signed the real cap is about 10, not 23); then **64 members** for the real 1.0; 127 (superscalar.win's figure, not the designer's) only after signet measurements; one stated maximum, 230 while the distribution is TRUC | 64: yes; 127: later | SAFE | about 21 (+5.5 for 127) |
| 6 | [06-wider-lightning.md](06-wider-lightning.md) | Payments to the wider Lightning network via the host's node | Host node pays and receives with hold invoices on the member's hash; signed fee quote per payment; Δ_ext margin toward the public network | Yes | SAFE | about 37 |
| 7 | [07-discovery.md](07-discovery.md) | Finding hosts | Direct query plus Nostr (reading on while the lobby browser is open); the beacon overlay and store nodes deferred until there are enough hosts | Direct + Nostr | FAST | about 17.5 |
| 8 | [08-phone-wake.md](08-phone-wake.md) | Waking phones (LSPS5-style) | Desktop first, as the owner's tentative Q16 (a), a [DEVIATION] from the designer's phone target (1143/3); the host's side of waking and the relay protocol in the real 1.0, so a phone can follow; the phone client or companion after it (the companion needs its own two-device design, review M3) | Host side only | FAST/SAFE | about 10 (27 with a phone) |
| 9 | [09-host-notices.md](09-host-notices.md) | Host life-cycle notices (kinds 256 to 319) and notice before forcing | Odd, never-refused notices; `force_warning` supplies the message PR #205's H6 requires; the wallet's own warning as a back-stop; the UI says a notice may never come; **the lead never delays forcing a failed channel** (decision row 250) | Yes | SAFE/FAST | about 16 |
| 10 | [10-covenant-ready.md](10-covenant-ready.md) | Covenant-ready interfaces | **Not in the real 1.0** (the designer: "covenants will not achieve consensus in practice", 1143/1); kept as a reference; the only seam kept is one builder per kind of transaction | No | — | 0 (about 15 later) |
| 11 | [11-release.md](11-release.md) | Release requirements | Two-phase audit; pinned image then Guix; OpenPGP quorum (PR #40); close SC-1 before any public binary; disclose the watch interval and offer a default tower run by no host (verification M4, row 265), with the penalty fee levels of Q18; the R floor of Q19 (G20); a capped first main-network release after the full gate | Yes (the gate) | SAFE/FAST | about 92 to 102 |
| 12 | [12-many-factories.md](12-many-factories.md) | Many factories and rolling forward (Slice 9; 9a in full: the planner, the simulator, the terms) | Draft 1, 2026-12-15, added after draft 2 of this folder. One planner, pure and keyless, whose first rule is auto-renew; in 9a it only proposes and previews; under design 2 its last resort is to stay to the payout, never to exit; absolute budgets; move-fee terms with the lower of two factories' internal fees binding; STK-1 (MULTI-FACTORY G1) as a count; F12 in the existing simulator with six invariants; owner questions as OD-12a to OD-12g | Yes (9a, 9b) | SAFE | about 31-42 (9a) + 34-48 (9b) |
| 13 | [13-receiving-room.md](13-receiving-room.md) | Receiving room, every way (bigger at join, spend or swap, bigger at renewal and several factories, on-chain JIT channel, shared-leaf stock, up a level, splicing) | Draft 2, 2026-12-17, a comparison rather than a feature design (it does not follow the 13 sections). Owner, 2026-12-17: after renewal, JIT first (a rare fallback every wallet and host supports and shows), then shared leaves as the normal way; solo leaves are their first stage. Chain space per member and a proposed JIT ceiling of 5% of members in 30 days; the break-even between the stages from about 0.05 to 93 sat/vB with its drivers; a JIT channel is drained and closed alone, never folded into a shared transaction; its end-date payout pays the member; no splicing inside a factory | Yes (decided order) | SAFE | JIT about 30-45 [I]; not in the totals below |

**Total for the real 1.0** as recommended (desktop first): about **365 builder-days** without the timed layer, about **425** with it (25 + 68 + 71 + 21 + 37 + 17.5 + 10 + 16 + 97, plus 64), before the auditor's own time and fixes beyond the estimates. Later: a phone client or companion (its own project, not estimated), the 127-member stage (+5.5), the discovery overlay (+21), covenant backends. **Row 12 (Slice 9, added 2026-12-15) is not in these totals:** they were summed over files 1 to 11 before it existed, and Slice 9 was then only listed in `docs/MULTI-FACTORY.md`. With it, add about 65-90 (9a about 31-42, 9b about 34-48).

### 1.1 The real 1.0: in, out, later

The owner's tentative Q21 (a) (2026-12-09) names shared-leaf sales with at most one timed layer, rotation and laddering, and waking; the owner's 2026-12-09 list also named early leave, the member cap, wider Lightning, discovery, notices and covenant-ready interfaces. Every item, so that nobody infers the scope:

| Item | Real 1.0 | Condition |
|---|---|---|
| Early leave (a), (c1), (c2) and the release (b′) | **In** | Key handover (b): out until revisited with rotation (Q17) |
| Liquidity sales, K > 1 | **In** | Only with no host-alone path on the stock (02 C-1) and one successor txid per stock output (C-15); one-member sales out |
| One timed layer | **Conditional** | After K > 1 sales, if signet shows stock running out between rotations (03 TLV-1, refining Q21 for the owner to confirm) |
| Rotation and laddering | **In** | |
| Member cap | **In at 64** | 127 later, after measurements |
| Wider Lightning | **In** | Multipath across a member's channels later |
| Discovery | **In: direct query and Nostr** | Beacon overlay and store nodes later |
| Waking | **In: host side and relay protocol** | Phone client or companion later (Q16 (a)) |
| Host notices | **In** | |
| Release gate (11) | **In** | |
| Covenant-ready interfaces | **Out** | Only the one-builder-per-transaction seam |

## 2. Dependency graph

Arrows read "needs". Items in brackets are outside this folder.

```
[design 2 in code] ──┬─> 2 sales (K>1, no host path on stock) ──> 3 one timed layer
[channel engine]   ──┤
[Slice 2 payments] ──┼─> 6 wider Lightning
                     │
[close.md, PR #210] ─┼─> 1 early leave (a, c1) ──> 1 (b') release
  and its code #214  │                              │
                     └─> 4 rotation <───────────────┘ (settles exit open point 11)
                               ^   ^
                               │   └── owner: confirm Q16 (a) desktop first, before the build
                               └── 9 notices (window and shutdown notices)
2 sales ──> 4's follow-ups RL-1, RL-3, R-RL-1, R-RL-3 (they land with 2, not with rotation)
[PR #205 H6] ──────────────────> 9 force_warning

5 member cap: payout counting (first, alone) ──> 64 members ──> (later) 127
8 host-side wake ──> (later) a phone client: rotation, leaf partners and receiving on phones
7 discovery (direct + Nostr) ──> [public signet binary]
1 .. 9 ──> 11 release gate (G1, watch-interval disclosure, default tower) ──> [main-network switch]
10 covenants: not in 1.0
```

## 3. Proposed order of work

1. **5, step 1 only: count payouts in the tree-size check** ([CRITICAL] in 05). Small, and it must land before payouts are signed in the creation tier: under design 2 a factory above about 10 members would otherwise pass the open and fail at signing.
2. **The owner confirms or revises Q16 (a)** (question 1): it shapes rotation windows, sales and waking.
3. **9, `force_warning`**: completes PR #205's H6, which already says the host MUST warn before forcing; and the lead must not delay forcing a failed channel (row 250) before #205 merges.
4. **1 (a) and (c1)**: pay out and `close_request` on top of the cooperative close; correct exit.md 1.1's handover rationale (M1).
5. **4 rotation**, with **1 (b′)** inside it (it settles open point 11), **1 (c2)** departing outputs and the minimum spare; laddering alongside Slice 2 as the owner tentatively agreed (row 137). Revisit key handover here (EL-C2).
6. **2 sales, K > 1**, spec first with the verification's H1 and the review's H1 built in, and the leaf kickoff's output decided (C-16, PR #215), then code; then **3, one timed layer**, if stock runs out between rotations in signet use.
7. **6 wider Lightning**, which also makes a demo wallet worth releasing.
8. **5, 64 members**; **7 direct query and Nostr** before a public signet binary; **8, host side**.
9. **11** runs alongside from now (SC-1, PR #40, the default tower, Q18's penalty levels, Q19's R floor, audit booking) and gates the switch.

## 4. Questions for the owner

Short; each with options and a recommendation. Details are in the file named.

1. **Platform** (08): confirm or revise Q16 (a), desktop first with a default watchtower, for the real 1.0? *Recommend: confirm*, with the host's side of waking built so a phone can follow. It is a [DEVIATION] from the designer's phone target: rotation needs day-long windows and K > 1 sales will often lack online leaf partners. Draft 1 recommended a phone companion; that needs a two-device key and state design first (review M3).
2. **Key handover** (01): keep excluded until the rotation build, as Q17 (a), with the corrected rationale? *Recommend: yes; add the stateless release now.*
3. **Liquidity sales** (02): K > 1 only, with no host-alone path on the stock (the host's unsold stock is frozen until E or the next rotation) and one successor txid per stock output (a withheld attempt freezes that stock's sales until rotation)? *Recommend: yes.* And the K > 1 leaf kickoff's output: a payout at E, or count it as 0 in coverage? *Recommend: the payout* (with PR #215).
4. **Timed levels** (03): Q21 (a) allows one timed layer; build it after sales only if signet shows stock running out between rotations? *Recommend: yes*, with commitments on a replaced anchor revoked at the update (a [DEVIATION] from our safety rule 4.1 rule 3, not from the designer).
5. **Rotation cadence** (04): the designer's fixed daily ladder; on demand; or a cadence of k ≤ D days as a host term, with day-long windows on desktops? *Recommend: the cadence term.*
6. **Exit open point 11** (04): waive it (LADDERING X1) or settle it with the release of 1 (b′)? *Recommend: settle with the release; X1 only for K > 1 leaves.*
7. **Spare in K = 1 leaves** (02, 04, review M7): keep, or set to the minimum? *Recommend: the minimum.*
8. **Member cap** (05): 64 for the real 1.0 and 127 after measurements? *Recommend: yes.* A 64-member signet proof at `channel_sat` 10,000 (about 1.36 M sat, all recovered)? *Recommend: yes.*
9. **Sale price** (02): 1,000 sat per sale from the first receipts, or set later? *Recommend: 1,000 to start.*
10. **Paying the wider network** (06): who pays the routing fee? *Recommend: a signed quote per payment, the member pays.*
11. **Demo wallet release** (07): now, or after the wider-Lightning slice? *Recommend: after.*
12. **Tor flood answer** (07): proof of work, a larger budget, or accept? *Recommend: a small proof of work.*
13. **Locked phones** (08, only when a phone client comes): may a woken locked phone sign channel updates within standing consents? *Recommend: yes, never new destinations.*
14. **Notice leads** (09): keep `FORCE_NOTICE_LEAD` 144 (Q14 (a)) and `WARN_LEAD` 432 for the main network, or set from measurements? *Recommend: measurements, never below these*, and the lead applies to end-of-life forcing only (row 250).
15. **Online duty** (11, verification M4): the member runs at least once per watch interval, not once per factory life as the designer promises; ship a default tower, run by no host of the member's factories, and say so before joining (Q16 (a))? *Recommend: yes*, with Q18's penalty levels as a scoped exception to decision 3 and Q19's R floor as gate G20.
16. **Audit** (11): one engagement or two phases? *Recommend: two.* Guix before the switch? *Recommend: yes.* Bug bounty? *Recommend: an owner-funded pool live before the switch.*
17. **Release keys** (11): who are the release manager and the independent builders? *Blocks PR #40.*
18. **First main-network release** (11): only after the full gate; a capped beta earlier; or the full gate and then a capped first release? *Recommend: the last.*
19. **Milestone names**: see section 5.

## 5. Proposed milestone renaming

When this was written (2026-12-10), `PLAN.md` called the current scope 1.0.0 and put much of this folder in 1.1.0 and "Later". The owner's view is that the real 1.0 is the full set.

**Decided (owner, 2026-12-09 and again 2026-12-17):** 1.0 is the whole of SuperScalar; today's build is its **first milestone**; nothing is called 1.1. The owner's build order: payments, safe exits, renewal, then the receiving-room phase (JIT channels first, as a rare fallback every wallet and host supports, then shared leaves and sales); solo leaves are the first stage of 1.0, not a separate mode. `PLAN.md` ("What 1.0 is, and the build order"), `SLICES.md` and `DESIGN.md` now say so. The options below are kept as history. The owner has since chosen option (a)'s name for the first milestone, 0.9 "Timeout tree"; the feature list, its status and its order are carried forward in `docs/ROADMAP-1.0.md`.

| Option | Current scope | Full set |
|---|---|---|
| (a) 0.x | 0.1 Slice 1; 0.2 Slice 1.5 (cooperative close); 0.3 Slice 2; 0.4 Slice 3; 0.5 M4 renewal; 0.9 signet release candidate (M6). [2026-12-21: as decided, 0.9 "Timeout tree" has no renewal; renewal (M4) comes after 0.9, in 1.0. 0.9's done-when is `docs/ROADMAP-1.0.md` 1.1 (D-planfix-3)] | **1.0 "Full SuperScalar"**: PLAN.md's then "1.1.0" items + this folder's "in the real 1.0" column + audit, reproducible and signed builds |
| (b) Two names | 1.0-core | 1.0-full |
| (c) Codename | A codename for the current scope (for example "Core") | 1.0 |

*Recommend (a):* version numbers then mean what users expect, 1.0 is the first release fit for real money, and 11's gate maps onto it. The current scope becomes a milestone, proposed name **"0.9 Timeout tree"**: honestly, the designer's first, timeout-tree version ("The initial SuperScalar was lousy --- it was just laddered timeout trees", 1143/29), sound and safe, with the inversion and laddering, but without in-factory liquidity. It is not called SuperScalar-complete. Changing `PLAN.md`, `ROADMAP.md` and `docs/DESIGN.md` 16 is left for a separate PR after the owner chooses.

## 6. Decisions that need attention first

Every file lists its decisions in section 10. The `[CRITICAL]` ones:

- 02 C-1 (verification H1): no host-alone path on a stock output; payouts at E only. C-2 (PS-6): no poison on chained steps under the current state. C-15 (review H1): one successor txid per stock output for life.
- 03 TLV-3 (review H2): a single-input poison for every output descended from a replaced state, never a current output.
- 05: the tree-size check must count payouts under design 2.
- 06: the host's margin Δ_ext toward the public network.
- 07: the Tor budget before the main network.
- 08: what a locked phone may sign (when a phone client comes).
- 09 N-10 (decision row 250): the forcing lead never delays a failed channel.
- 11: SC-1, one account controls the repository, upstream and the build server.

Verification findings outside this folder's features, for the record: M3 (a tower key signed outside `signer/`), M5 (`fee_ceiling` mapping) and M6 (CI reds) belong to the existing specs and code. Its M2 (the leaf kickoff's output has no payout at E) is answered here for K > 1 leaves (02 C-16) and by the R floor (11 G20); for K = 1 leaves it stays with PR #215 and the owner's Q1.

## 7. The owner's tentative answers of 2026-12-09 (Q13 to Q21)

The owner accepted the recommendations on Q13 to Q21 as tentative yeses still to be reviewed. Where each touches this folder:

| Answer | What it says | Files | How this draft uses it |
|---|---|---|---|
| Q13 (a) | Our own BOLT 4 onion | 06 | Wider payments use it; the decision review asks for a differential test against an established implementation before Slice 2 graduates. [2026-12-21: balance-gate item B0-9 (`docs/SLICE-2-PLAN.md` 0.1). The nightly differential is merged (#242); the live regtest cross-check is placed at `docs/ROADMAP-1.0.md` 4.6] |
| Q14 (a) | A 144-block notice before forcing | 09 | `force_warning` carries it; end-of-life forcing only (row 250, N-10) |
| Q15 (a) | The cooperative close in Slice 1.5 | 01, 04 | (c1), (c2) and rotation build on it |
| Q16 (a) | Desktop first with a default watchtower | 04, 08, 11 | Followed, tagged [DEVIATION]; the tower is never run by a host of the member's factories; question 1 asks the owner to confirm |
| Q17 (a) | Key handover revisited with rotation | 01, 04 | EL-C2: excluded until the rotation build, with the corrected rationale |
| Q18 (a) | Pre-signed penalty fee levels | 11 | G19 depends on them; a scoped exception to owner decision 3 (member-alone penalties only, top level within the member's fee cap) |
| Q19 (a) | An R floor before the main network | 11 | New gate G20 |
| Q20 (b) | Leave main's history as is | — | Not touched here |
| Q21 (a) | The real 1.0 = shared-leaf sales with at most one timed layer, rotation and laddering, waking; today's build is a milestone | all | Section 1.1 lists every item in, out or later; sales only under 02 C-1 and C-15; the timed layer conditional (refinement for the owner to confirm); waking read as the host side under Q16 (a) |

## 8. Changes after review (draft 2)

**Review of draft 1 (PR #217, 2026-12-10):**

| Finding | Grade | Change | Where |
|---|---|---|---|
| H1 A sale retry gives one stock output two successors | High | One successor txid per stock output for life; the "Bound" state; the second-spend guard keyed on the outpoint and journaled before a partial leaves; no step on S_{k+1} without P_{k+1} fully signed; regtest R-SA-5 | 02 PS-2, PS-3, 5.1, C-15, 11 |
| H2 The timed layer's poison can be dodged | High | A single-input poison per output; every output descended from a replaced state poisoned (ancestry check); commitments on a replaced anchor revoked at the update (TLV-8, [DEVIATION] from our rule, not the designer's); C-1 holds under the layer; 6 redone; a front-run regtest | 03 4, 5, 6, 10, 11, 14 |
| M1 Coverage skips the leaf-kickoff frontier | Medium | K > 1 leaves: a payout at E on the leaf kickoff's output (owner to confirm, with PR #215); fallback: count it as 0; coverage table redone; regtest R-SA-6 | 02 4, 6.3, C-16 |
| M2 Owner Q13 to Q21 not reflected | Medium | Section 7; question 1 asks to confirm Q16 (a); G20 (Q19); G19 depends on Q18 | README, 08, 11 |
| M3 The phone companion has no safety design | Medium | Recommend desktop first (Q16 (a)); the companion's open questions listed; not estimated | 08 10, 13; README |
| L1 The release and CN-3a | Low | The release likely shares the channel's aggregate key; CN-3a and CN-4 amended to admit it, with its nonce rule | 01 4.3, 9 |
| L2 "No longer needs it on the closing day" | Low | The release needs a cut; its cost stated | 04 RL-4, 9 |
| L3 G1 made the timed layer unconditional | Low | G1 conditional | 11 G1 |
| L4 02 and 06 disagree on multipath | Low | First step one channel per payment in both; multipath later | 02 C-6, 06 5.3 |
| L5 05 assumes a spare equal to the channel | Low | Both figures; about 16 members at [8] without spare payouts | 05 6.2, 6.6 |
| L6 The graph read "rotation needs sales" | Low | RL-1, RL-3, R-RL-1, R-RL-3 marked as follow-ups landing with 02 | README 2, 04 |
| L7 The host's loss at E understated | Low | About 159,000 with the example's spare | 09 6 |
| N1 03's remainder rule | Nit | 199,865 each, fee 30 | 03 6 |
| N2 01's minimum-spare figure | Nit | 100,506, or 101,309 with a spare of 799 | 01 6 |
| N3 `DeterministicSign` availability | Nit | Checked: the pinned secp256k1-zkp has none and `signer/` records no deterministic mode (K20); implementing it is added (+6 days, shared with 04) | 01 12, 13 |

**Review of the owner's decisions of 2026-12-09, rows touching this folder:**

| Row | Finding | Change |
|---|---|---|
| 250 (High) | The forcing lead also delays a failed channel | 09 N-10 and R-NT-5: the lead applies to end-of-life forcing only; PR #205 needs the same change before it merges |
| 265 (Medium) | Q16 is a departure; the default tower's operator; conflict with 270 | Tagged [DEVIATION] in 08; the tower is never run by a host of the member's factories (11 G19); waking in the real 1.0 is the host side (section 1.1) |
| 266 (Low) | "1.0" changed meaning | Q4's "1.0" relabelled "the first milestone" (01) |
| 267 (Medium) | Q18 reverses owner decision 3 | Recorded as a scoped exception (11 G19) |
| 270 (Medium) | Q21 adopts sales without H1; no in/out list | Sales only under 02 C-1 and C-15; section 1.1 lists every item |

Rows 247 and 264 concern Slice 2's code (the onion and the member's channel limits), not these designs; they are noted in section 7 (Q13) and left to their own jobs.
