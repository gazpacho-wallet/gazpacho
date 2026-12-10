# The full scope: designs for every feature not yet built

Design proposal, draft 1, 2026-12-10. Not in force. For review before any spec or code.

The owner (2026-12-09): "get it all documented in depth to supplement what we have now … the real 1.0 is all the features honestly". This folder holds one in-depth design for each feature of SuperScalar that the current build does not have, plus the release requirements. It adds to the specs (`spec/`), the design notes (`docs/design-2026-12/`), `docs/MULTI-FACTORY.md` and `docs/LIFECYCLE.md`. It replaces none of them. Where a file here disagrees with a spec in force, the spec wins until the change is reviewed and merged.

**Sources, in order of authority:** the designer's posts (Delving Bitcoin threads 1143 and 1242, cited as `1143/n` and `1242/n`, n being the post number), then our own specs and design notes, then superscalar.win and upstream, for comparison only. Where they differ, the designer wins unless a file records a `[DEVIATION]` with its reasons.

**Marks used in every file:** [V] checked against the source; [U] taken from upstream or superscalar.win, not checked against the designer; [I] our own inference, to be confirmed; [P] proposal. Decisions use the project's form: `[DEVIATION|UNCLEAR|OPTIONS|CRITICAL] title — designer/spec position — options — choice and reasoning — what would make us revisit it`.

**Every file has the same 13 sections:** 1 what and why; 2 the designer's version, quoted; 3 where Gazpacho stands; 4 transactions and signers; 5 states and paths (failures, restarts, a silent party, old states); 6 accounting to the satoshi with a worked example; 7 who must be online when; 8 threat model; 9 spec changes; 10 options and decisions; 11 tests and signet proofs; 12 dependencies; 13 effort.

## 1. The files

An independent verification of this feature list (2026-12-10, "the review" below) was read before this draft was finished; its findings are built into the files, and each file says where it differs and why.

| # | File | Feature | Recommendation in one line | In the real 1.0? | Lane | Builder-days |
|---|---|---|---|---|---|---|
| 1 | [01-early-leave.md](01-early-leave.md) | Cooperative early leave | (a) pay out over Lightning and walk away; (b) keep key handover excluded (owner Q4), with its rationale corrected (review M1: a handed-over key lets the host spend a node before E), and revisit with laddering; add the stateless leaf release (b′), the designer's cooperative-signing option; (c) `close_request` and a departing output at the next rotation | Yes | SAFE | about 19 |
| 2 | [02-liquidity-sales.md](02-liquidity-sales.md) | Liquidity sales | Sales only with K > 1 (K = 1 is "pointless", 1242/1); chained pseudo-Spilman steps, no poison; **no host-alone path on any stock output** (review H1), so the relative-delay race of PS-4 is gone; the burn only if a step is ever 0-fee | Yes | SAFE | about 58 |
| 3 | [03-timed-levels.md](03-timed-levels.md) | Timed Decker-Wattenhofer levels | At most **one** timed layer, the leaf state transaction over K > 1 sub-factories, built only with and after K > 1 sales; poison only of replaced states; the timelock cost on the join screen | Yes, after 2 | SAFE | about 58 |
| 4 | [04-rotation-laddering.md](04-rotation-laddering.md) | Rotation and laddering (M4) | Build `LADDERING-DESIGN.md`; a fixed cadence of k ≤ D days as a host term; day-long windows for desktops; settle exit open point 11 with the release of 1 (b′); spare at its minimum in K = 1 leaves (review M7) | Yes | SAFE | about 71 |
| 5 | [05-member-cap.md](05-member-cap.md) | Lifting the member cap | First count payouts in the size check (with design 2's payouts signed the real cap is about 10, not 23); then **64 members** for the real 1.0; 127 (superscalar.win's figure, not the designer's) only after signet measurements; one stated maximum, 230 while the distribution is TRUC | 64: yes; 127: later | SAFE | about 21 (+5.5 for 127) |
| 6 | [06-wider-lightning.md](06-wider-lightning.md) | Payments to the wider Lightning network via the host's node | Host node pays and receives with hold invoices on the member's hash; signed fee quote per payment; Δ_ext margin toward the public network | Yes | SAFE | about 37 |
| 7 | [07-discovery.md](07-discovery.md) | Finding hosts | Direct query plus Nostr (reading on while the lobby browser is open); the beacon overlay and store nodes deferred until there are enough hosts | Direct + Nostr | FAST | about 17.5 |
| 8 | [08-phone-wake.md](08-phone-wake.md) | Waking phones (LSPS5-style) | Phones are the designer's target ("The mobile app is ***the*** target use-case", 1143/3); whether a phone client or companion is in the real 1.0 is an owner decision (review M8); if yes, opt-in per host, nothing in the push | Owner decides | FAST/SAFE | about 27 (0 if desktop only) |
| 9 | [09-host-notices.md](09-host-notices.md) | Host life-cycle notices (kinds 256 to 319) and notice before forcing | Odd, never-refused notices; `force_warning` supplies the message PR #205's H6 requires; the wallet's own warning as a back-stop; the UI says a notice may never come | Yes | SAFE/FAST | about 16 |
| 10 | [10-covenant-ready.md](10-covenant-ready.md) | Covenant-ready interfaces | **Not in the real 1.0** (the designer: "covenants will not achieve consensus in practice", 1143/1); kept as a reference; the only seam kept is one builder per kind of transaction | No | — | 0 (about 15 later) |
| 11 | [11-release.md](11-release.md) | Release requirements | Two-phase audit; pinned image then Guix; OpenPGP quorum (PR #40); close SC-1 before any public binary; disclose the watch interval and offer a default tower (review M4); a capped first main-network release after the full gate | Yes (the gate) | SAFE/FAST | about 91 to 101 |

**Total for the real 1.0** as recommended: about **420 builder-days** (about 395 if the owner chooses desktop only), before the auditor's own time and fixes beyond the estimates. Later: the 127-member stage (+5.5), the discovery overlay (+21), covenant backends.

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
                           ^   ^   ^
        2 sales (chains) ──┘   │   └── owner: phone or desktop (8) decided first
                               └── 9 notices (window and shutdown notices)
[PR #205 H6] ──────────────────> 9 force_warning

5 member cap: payout counting (first, alone) ──> 64 members ──> (later) 127
8 phone wake ──> 4 rotation on phones, 2 leaf partners online, 6 receiving on phones
7 discovery (direct + Nostr) ──> [public signet binary]
1 .. 9 ──> 11 release gate (G1, watch-interval disclosure, default tower) ──> [main-network switch]
10 covenants: not in 1.0
```

## 3. Proposed order of work

1. **5, step 1 only: count payouts in the tree-size check** ([CRITICAL] in 05). Small, and it must land before payouts are signed in the creation tier: under design 2 a factory above about 10 members would otherwise pass the open and fail at signing.
2. **The owner's platform decision** (question 1): it shapes rotation windows, sales and waking.
3. **9, `force_warning`**: completes PR #205's H6, which already says the host MUST warn before forcing.
4. **1 (a) and (c1)**: pay out and `close_request` on top of the cooperative close; correct exit.md 1.1's handover rationale (M1).
5. **4 rotation**, with **1 (b′)** inside it (it settles open point 11), **1 (c2)** departing outputs and the minimum spare; laddering alongside Slice 2 as the owner tentatively agreed (row 137). Revisit key handover here (EL-C2).
6. **2 sales, K > 1**, spec first with H1 built in, then code; then **3, one timed layer**, if stock runs out between rotations in signet use.
7. **6 wider Lightning**, which also makes a demo wallet worth releasing.
8. **5, 64 members**; **7 direct query and Nostr** before a public signet binary; **8** if the owner chooses a phone client or companion.
9. **11** runs alongside from now (SC-1, PR #40, the default tower, audit booking) and gates the switch.

## 4. Questions for the owner

Short; each with options and a recommendation. Details are in the file named.

1. **Platform** (08, review M8): phone client, phone companion to the desktop program, or desktop only for the real 1.0? *Recommend: a phone companion.* Without one, rotation needs day-long windows and K > 1 sales will often lack online leaf partners.
2. **Key handover** (01): keep excluded for the real 1.0 with the corrected rationale, and revisit when laddering is built? *Recommend: yes; add the stateless release now.*
3. **Liquidity sales** (02): K > 1 only, with no host-alone path on the stock (the host's unsold stock is frozen until E or the next rotation)? *Recommend: yes.*
4. **Timed levels** (03): one timed layer over K > 1 leaves, after sales; or none? *Recommend: one, built only if signet shows stock running out between rotations.*
5. **Rotation cadence** (04): the designer's fixed daily ladder; on demand; or a cadence of k ≤ D days as a host term, with day-long windows on desktops? *Recommend: the cadence term.*
6. **Exit open point 11** (04): waive it (LADDERING X1) or settle it with the release of 1 (b′)? *Recommend: settle with the release; X1 only for K > 1 leaves.*
7. **Spare in K = 1 leaves** (02, 04, review M7): keep, or set to the minimum? *Recommend: the minimum.*
8. **Member cap** (05): 64 for the real 1.0 and 127 after measurements? *Recommend: yes.* A 64-member signet proof at `channel_sat` 10,000 (about 1.36 M sat, all recovered)? *Recommend: yes.*
9. **Sale price** (02): 1,000 sat per sale from the first receipts, or set later? *Recommend: 1,000 to start.*
10. **Paying the wider network** (06): who pays the routing fee? *Recommend: a signed quote per payment, the member pays.*
11. **Demo wallet release** (07): now, or after the wider-Lightning slice? *Recommend: after.*
12. **Tor flood answer** (07): proof of work, a larger budget, or accept? *Recommend: a small proof of work.*
13. **Locked phones** (08): may a woken locked phone sign channel updates within standing consents? *Recommend: yes, never new destinations.*
14. **Notice leads** (09): keep `FORCE_NOTICE_LEAD` 144 and `WARN_LEAD` 432 for the main network, or set from measurements? *Recommend: measurements, never below these.*
15. **Online duty** (11, review M4): the member runs at least once per watch interval, not once per factory life as the designer promises; ship a default tower and say so before joining? *Recommend: yes.*
16. **Audit** (11): one engagement or two phases? *Recommend: two.* Guix before the switch? *Recommend: yes.* Bug bounty? *Recommend: an owner-funded pool live before the switch.*
17. **Release keys** (11): who are the release manager and the independent builders? *Blocks PR #40.*
18. **First main-network release** (11): only after the full gate; a capped beta earlier; or the full gate and then a capped first release? *Recommend: the last.*
19. **Milestone names**: see section 5.

## 5. Proposed milestone renaming

Today `PLAN.md` calls the current scope 1.0.0 and puts much of this folder in 1.1.0 and "Later". The owner's view is that the real 1.0 is the full set.

| Option | Current scope | Full set |
|---|---|---|
| (a) 0.x | 0.1 Slice 1; 0.2 Slice 1.5 (cooperative close); 0.3 Slice 2; 0.4 Slice 3; 0.5 M4 renewal; 0.9 signet release candidate (M6) | **1.0 "Full SuperScalar"**: 1.1.0's items + this folder's "in the real 1.0" column + audit, reproducible and signed builds |
| (b) Two names | 1.0-core | 1.0-full |
| (c) Codename | A codename for the current scope (for example "Core") | 1.0 |

*Recommend (a):* version numbers then mean what users expect, 1.0 is the first release fit for real money, and 11's gate maps onto it. The current scope becomes a milestone, proposed name **"0.9 Timeout tree"**: honestly, the designer's first, timeout-tree version ("The initial SuperScalar was lousy --- it was just laddered timeout trees", 1143/29), sound and safe, with the inversion and laddering, but without in-factory liquidity. It is not called SuperScalar-complete. Changing `PLAN.md`, `ROADMAP.md` and `docs/DESIGN.md` 16 is left for a separate PR after the owner chooses.

## 6. Decisions that need attention first

Every file lists its decisions in section 10. The `[CRITICAL]` ones:

- 02 C-1 (review H1): no host-alone path on a stock output; payouts at E only. C-2 (PS-6): no poison on chained steps.
- 03 TLV-3: a poison must never spend a current output.
- 05: the tree-size check must count payouts under design 2.
- 06: the host's margin Δ_ext toward the public network.
- 07: the Tor budget before the main network.
- 08: what a locked phone may sign.
- 11: SC-1, one account controls the repository, upstream and the build server.

Review findings outside this folder's features, for the record: M2 (the leaf kickoff's output has no payout at E, so a coinless member can be frozen in a fee spike), M3 (a tower key signed outside `signer/`), M5 (`fee_ceiling` mapping) and M6 (CI reds) belong to the existing specs and code, not to these designs; 04's capital example and 01's handover analysis assume none of them is changed.
