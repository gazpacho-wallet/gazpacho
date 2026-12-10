# The full scope: designs for every feature not yet built

Design proposal, draft 1, 2026-12-10. Not in force. For review before any spec or code.

The owner (2026-12-09): "get it all documented in depth to supplement what we have now … the real 1.0 is all the features honestly". This folder holds one in-depth design for each feature of SuperScalar that the current build does not have, plus the release requirements. It adds to the specs (`spec/`), the design notes (`docs/design-2026-12/`), `docs/MULTI-FACTORY.md` and `docs/LIFECYCLE.md`. It replaces none of them. Where a file here disagrees with a spec in force, the spec wins until the change is reviewed and merged.

**Sources, in order of authority:** the designer's posts (Delving Bitcoin threads 1143 and 1242, cited as `1143/n` and `1242/n`, n being the post number), then our own specs and design notes, then superscalar.win and upstream, for comparison only. Where they differ, the designer wins unless a file records a `[DEVIATION]` with its reasons.

**Marks used in every file:** [V] checked against the source; [U] taken from upstream or superscalar.win, not checked against the designer; [I] our own inference, to be confirmed; [P] proposal. Decisions use the project's form: `[DEVIATION|UNCLEAR|OPTIONS|CRITICAL] title — designer/spec position — options — choice and reasoning — what would make us revisit it`.

**Every file has the same 13 sections:** 1 what and why; 2 the designer's version, quoted; 3 where Gazpacho stands; 4 transactions and signers; 5 states and paths (failures, restarts, a silent party, old states); 6 accounting to the satoshi with a worked example; 7 who must be online when; 8 threat model; 9 spec changes; 10 options and decisions; 11 tests and signet proofs; 12 dependencies; 13 effort.

## 1. The files

| # | File | Feature | Recommendation in one line | Lane | Builder-days |
|---|---|---|---|---|---|
| 1 | [01-early-leave.md](01-early-leave.md) | Cooperative early leave | (a) pay out over Lightning and walk away; (b) keep the designer's key handover excluded (owner decision 4) and add a stateless leaf release (b′) instead; (c) `close_request` and a departing output at the next rotation | SAFE | about 19 |
| 2 | [02-liquidity-sales.md](02-liquidity-sales.md) | Liquidity sales (K = 1 and K > 1) | Sales as chained pseudo-Spilman steps from the stock, never replaced, so no poison; all 14 PS paths resolved, PS-4 and PS-6 included; K = 1 first | SAFE | about 58 (K = 1 alone about 48) |
| 3 | [03-timed-levels.md](03-timed-levels.md) | Timed Decker-Wattenhofer levels | **Not** for the real 1.0; if ever, leaf level only, poison only of replaced states | SAFE | about 67 if built |
| 4 | [04-rotation-laddering.md](04-rotation-laddering.md) | Rotation and laddering (M4) | Build `LADDERING-DESIGN.md` as drafted; a fixed cadence of k ≤ D days as a host term; settle exit open point 11 with the release of 1 (b′) | SAFE | about 69 |
| 5 | [05-member-cap.md](05-member-cap.md) | Lifting the member cap toward 127 | First count payouts in the size check (with design 2's payouts signed, the real cap is about 10, not 23); then per-round limits and 256-bit signer sets; 127 as the tested size | SAFE | about 22 (+2 signet run) |
| 6 | [06-wider-lightning.md](06-wider-lightning.md) | Payments to the wider Lightning network via the host's node | Host node pays and receives with hold invoices on the member's hash; signed fee quote per payment; Δ_ext margin toward the public network | SAFE | about 37 |
| 7 | [07-discovery.md](07-discovery.md) | Finding hosts | Finish the built direct query; Nostr off by default; a small proof of work for Tor askers; beacons later | FAST | about 17.5 (38.5 with beacons) |
| 8 | [08-phone-wake.md](08-phone-wake.md) | Waking phones (LSPS5-style) | Opt-in per host, off by default; APNs/FCM plus UnifiedPush; nothing in the push; a relay that learns no host | FAST/SAFE | about 27 (phone port separate) |
| 9 | [09-host-notices.md](09-host-notices.md) | Host life-cycle notices (kinds 256 to 319) and notice before forcing | Odd, never-refused notices; `force_warning` supplies the message PR #205's H6 requires; the wallet's own warning as a back-stop | SAFE/FAST | about 16 |
| 10 | [10-covenant-ready.md](10-covenant-ready.md) | Covenant-ready interfaces | Document the seams; build the backend interface during 5's engine rework, tested against a CTV mock; no covenant backend before activation | SAFE | about 15 (about 10 shared with 5) |
| 11 | [11-release.md](11-release.md) | Release requirements | Two-phase audit; pinned image then Guix; OpenPGP quorum (PR #40); close SC-1 before any public binary; a capped first main-network release after the full gate | SAFE/FAST | about 88 to 98 |

**Total for the recommended scope** (everything but timed levels, beacons in): about **375 builder-days**, before the auditor's own time and fixes beyond the estimates. Timed levels would add about 67.

## 2. Dependency graph

Arrows read "needs". Items in brackets are outside this folder.

```
[design 2 in code] ──┬─> 2 sales (K=1) ──> 2 sales (K>1)
[channel engine]   ──┤
[Slice 2 payments] ──┼─> 6 wider Lightning
                     │
[close.md, PR #210] ─┼─> 1 early leave (a, c1) ──> 1 (b') release
  and its code #214  │                              │
                     └─> 4 rotation <───────────────┘ (settles exit open point 11)
                           ^   ^
        2 sales (chains) ──┘   └── 9 notices (window and shutdown notices)
                                     ^
[PR #205 H6] ──────────────────────> 9 force_warning

5 member cap: payout counting (first, alone) ──> engine rework ──> 10 covenant interface
8 phone wake ──> 4 rotation on phones, 6 receiving on phones
7 discovery ──> [public signet binary]
3 timed levels ──> 2 (only if ever built; PS-5, PS-14)
1 .. 10 ──> 11 release gate (G1) ──> [main-network switch]
```

## 3. Proposed order of work

1. **5, step 1 only: count payouts in the tree-size check** ([CRITICAL] in 05). Small, and it must land before payouts are signed in the creation tier: under design 2 a factory above about 10 members would otherwise pass the open and fail at signing.
2. **9, `force_warning`**: completes PR #205's H6, which already says the host MUST warn before forcing.
3. **1 (a) and (c1)**: pay out and `close_request` on top of the cooperative close.
4. **4 rotation**, with **1 (b′)** inside it (it settles open point 11) and **1 (c2)** departing outputs; and the owner's tentative yes to laddering alongside Slice 2 (row 137).
5. **2 sales, K = 1**, then **K > 1**.
6. **6 wider Lightning**, which also makes a demo wallet worth releasing.
7. **8 phone wake** once a phone build exists; **7 discovery** finishing touches before a public signet binary.
8. **5 rest and 10** together (one engine rework).
9. **11** runs alongside from now (SC-1, PR #40, audit booking) and gates the switch.
10. **3** stays out unless the owner asks for it.

## 4. Questions for the owner

Short; each with options and a recommendation. Details are in the file named.

1. **Early leave by key handover** (01): keep excluded (decision 4) and add the two-party stateless release instead, or reopen the handover? *Recommend: keep excluded, add the release.*
2. **Timed levels** (03): leave out of the real 1.0, or build them? *Recommend: leave out.*
3. **Rotation cadence** (04): the designer's fixed daily ladder; on demand; or a cadence of k ≤ D days as a host term? *Recommend: the cadence term.*
4. **Exit open point 11** (04): waive it (LADDERING X1) or settle it with the release of 1 (b′)? *Recommend: settle with the release; X1 only for K > 1 leaves.*
5. **Member ceiling** (05): 64, 127 or 230? *Recommend: 127.* And is about 25.76 M sat per 127-member factory acceptable? *Recommend: decide the per-member sizes with 04's ladder capital.*
6. **127-member signet proof** at `channel_sat` 10,000 (about 2.72 M sat, all recovered)? *Recommend: yes.*
7. **Sale price** (02): 1,000 sat per sale from the first receipts, or set later? *Recommend: 1,000 to start.*
8. **Paying the wider network** (06): who pays the routing fee? *Recommend: a signed quote per payment, the member pays.*
9. **Demo wallet release** (07): now, or after the wider-Lightning slice? *Recommend: after.*
10. **Tor flood answer** (07): proof of work, a larger budget, or accept? *Recommend: a small proof of work.* And two store-node operators? *Recommend: yes.*
11. **Phone push** (08): on or off by default? *Recommend: opt-in per host, off by default.* May a woken locked phone sign channel updates within standing consents? *Recommend: yes, never new destinations.*
12. **Notice leads** (09): keep `FORCE_NOTICE_LEAD` 144 and `WARN_LEAD` 432 for the main network, or set from measurements? *Recommend: measurements, never below these.*
13. **Covenant interface** (10): build now with today's tree as its only backend, or document only? *Recommend: build inside 05's rework.* A covenant test node? *Recommend: no, mocks only.*
14. **Audit** (11): one engagement or two phases? *Recommend: two.* Guix before the switch? *Recommend: yes.* Bug bounty? *Recommend: an owner-funded pool live before the switch.*
15. **Release keys** (11): who are the release manager and the independent builders? *Blocks PR #40.*
16. **First main-network release** (11): only after the full gate; a capped beta earlier; or the full gate and then a capped first release? *Recommend: the last.*
17. **Milestone names**: see section 5.

## 5. Proposed milestone renaming

Today `PLAN.md` calls the current scope 1.0.0 and puts much of this folder in 1.1.0 and "Later". The owner's view is that the real 1.0 is the full set.

| Option | Current scope | Full set |
|---|---|---|
| (a) 0.x | 0.1 Slice 1; 0.2 Slice 1.5 (cooperative close); 0.3 Slice 2; 0.4 Slice 3; 0.5 M4 renewal; 0.9 signet release candidate (M6) | **1.0 "Full SuperScalar"**: 1.1.0's items + this folder + audit, reproducible and signed builds |
| (b) Two names | 1.0-core | 1.0-full |
| (c) Codename | A codename for the current scope (for example "Core") | 1.0 |

*Recommend (a):* version numbers then mean what users expect, 1.0 is the first release fit for real money, and 11's gate maps onto it. The current scope becomes **"0.9 Core"** as a whole. Changing `PLAN.md`, `ROADMAP.md` and `docs/DESIGN.md` 16 is left for a separate PR after the owner chooses.

## 6. Decisions that need attention first

Every file lists its decisions in section 10. The `[CRITICAL]` ones:

- 02 PS-4 (a sale's forward step must reach the chain in time) and PS-6 (no per-step poison): resolved there by four rules and by construction.
- 03 TLV-3: a poison must never spend a current output.
- 05: the tree-size check must count payouts under design 2.
- 06: the host's margin Δ_ext toward the public network.
- 07: the Tor budget before the main network.
- 08: what a locked phone may sign.
- 10: no preemptive add of absent members in a first covenant backend.
- 11: SC-1, one account controls the repository, upstream and the build server.
