# The host terms record

Specification draft 3, 2026-12-03. **Draft 3 applies the signing checks (section "Changes in draft 3") and is not itself reviewed.** Draft 2, 2026-11-12. Status of draft 2: draft 1 reworked after the third review (`docs/reviews/spec-review-3.md`), which found section 4 unable to express the tree Slice 1 needs. Draft 2 has not itself been reviewed. It specifies owner decision 1 of 2026-11-11 (`docs/ux/decisions.md`): a lobby's outer rules are fixed when it opens; adjustable values move only inside signed ranges and freeze at the ready check; the outer rules have a fingerprint that is the lobby's identity; the current values have a version and their own digest that includes the outer one; a member's ready names both. Items marked **(open)** are listed at the end. Values marked **proposed, owner to confirm** are Slice 1 choices the owner has not objected to and has not yet confirmed.

Conventions (integers, `point`, `sig`, `TH`) are those of `messages.md` section 1. Line citations into the import are at the pin `e6573950` unless they name `50f7fa13`, the pin of the re-import of 2026-11-16 (`core/superscalar/IMPORT.md`); passages that re-import changed cite the new pin.

**Re-import of SuperScalar `50f7fa13` (2026-11-16).** Tree transactions are version 3 (TRUC), and each pays the tree fee rate for its own exact signed size instead of one fee for every transaction. Section 4.2's fee and funding rules, its build table and T7 changed with it; T1 to T6 did not.

## Changes, 2026-12-29: the claim delay D is a signed term

SAFE lane; not itself reviewed. Until now D, the blocks the host waits after its own commitment confirms before it may take back a payment to the member (`channel.md` 5.1, CE-1), was a setting of each program that nobody compared.

| Change | Where |
|---|---|
| New outer term **44 `claim_delay`**, for design 2 only | 3 |
| Its floor for each network and its ceiling; when a member checks them; what a saved factory without the term means | 9 "The claim delay" |
| Vector T9 (T1 with `tree_design` 2 and `claim_delay` 144). It also takes the place of T1-D2, which no design-2 lobby can use any more | 11 |

Decisions D-cdelay-1 to D-cdelay-9 are in `docs/notes/d2-open.md` 15. Number 44 was free on main and on every open branch on 2026-12-29: 42 is taken by the open work on the host's late buffer, 36 is reserved.

## Changes, 2026-12-23: invitation-only before type 38 is decoded (piece invite1)

SAFE lane; not itself reviewed. The host's checks of an invitation-only lobby are built (`messages.md` 6.3, 6.11), but core/tree's terms decoder does not yet take type 38, so a record carrying it is still refused as an unknown even type.

- `[DEVIATION] D-invite1-2 Where "invitation-only" lives until type 38 is decoded — section 3 makes it type 38 of the outer record, signed and frozen with the terms — options: (a) decode type 38 in core/tree now; (b) the host's own setting, saved with the lobby when it opens (journal lobby_opened field 12) and never changed — (b) for this piece: core/tree's decoder is shared with the signer's hold and is outside the piece's files; members learn the setting only from a refusal (reason 16) until (a) — revisit in the next lobby piece: decode type 38, make the host take the setting from its terms, and refuse terms whose type 38 disagrees with field 12.`

## Changes, 2026-12-17: the solo tree (job solospec; owner question 1, "okay, yes on 1")

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** SAFE lane; not itself reviewed; the code is not yet built (`docs/design-2026-12/SOLO-TREE.md` 6); until it is, new design-2 proposals follow 4.2 or 4.2a as the code builds them, and nothing in 4.2b binds the code. The owner approved on 2026-12-17 that in every new design-2 factory a solo member's channel sits directly on the last tree transaction (`docs/notes/solo-leaf.md`, #295). New section **4.2b**: the shape, the amounts (bottom-up, every channel output exactly c), the `round_propose` records that mark it (54 `leaf_form`, 56 `slot_kinds`, absent meaning every member solo), and **the receipt floor** that E1 measured (the import's minimum funding binds first under this tree, so 4.2a's "never binds" does not hold here). Section 7 step 5 reads 4.2b's floor for a member that signs solo trees. Spare rules 0 and 1 (4.2, 4.2a) stay for INTERIM and for design-2 factories saved under them (MT-55, MT-78). Vectors: `tools/spec-vectors.py` section SOLO. Decisions D-solospec-1, -2, -5 (`SOLO-TREE.md` 8). Numbers taken: `round_propose` records 54 and 56 (free on main and on every remote branch and local clone on 2026-12-17).

## Changes, 2026-12-13: OD-16 decided (b), and the opt-in host reserve

**The owner decided OD-16 on 2026-12-13: option (b).** SAFE lane: it settles what a member checks and what the host must accept. Not itself reviewed. The whole design, the designer's statements and who pays on every path are in `docs/design-2026-12/SPARE-LIQUIDITY.md`, which this section specifies; the review behind it is k1fees (2026-12-13, local notes), whose findings M2 and L2 are answered here.

| Change | Where |
|---|---|
| OD-16 decided (b): a K = 1 leaf keeps only S_min(R) and no host reserve by default; (d) and (d') dropped; (e) kept only as the member's opt-in | 4.2a "OD-16 decided"; decisions D-b03spec-1, D-b03spec-5 |
| The option table restated under rule 1 with #215 in force (k1fees M2): (b) nets 98,719 at D2-5 and 97,663 at G4 at 10 sat/vB, with no wallet coin; (e)'s reserve is 2,337 at 10 sat/vB, not 5,100 | 4.2a "What it costs the host"; `tools/spec-vectors.py` section AS ("OD-16") |
| The opt-in reserve specified: the member condition `require_host_reserve`, the amount `host_reserve` = C_leaf(`planning_feerate` at `join`), its declaration in `join` record 10 and its carrier in `accept_channel` record 34, the member's check (L2a), the host's behaviour and refusals, and the display of the exit cost (as amended by fix round 1, below) | 4.2a "The opt-in host reserve"; 9; `channel.md` 7.2; `exit.md` 5.10 |
| D-b03spec-8 is satisfied once #215 is built; the B0-3 gate itself is unchanged | 4.2a "B0-3 gate condition" |
| D-b03spec-5's designer position gains the lines that support (b): "put the account balance onchain, minus mining fees" (1242/2:273-274) and "plus some extra amount as a buffer" (1242/2:280-281) (k1fees L2) | decisions below |
| Tests 33 to 38 (39 added in fix round 1), each asserting amounts | 12 |

Numbers: the reserve travels in `messages.md` 14.2 `accept_channel` record 34, `channel_reserve_satoshis`, which `channel.md` 7.2 already assigns to `host_reserve`. Fix round 1 adds `join` record 10 and `lobby_status` reason 20 (`messages.md` 6.3, 7.9), free on main, on every open branch and in every local clone on 2026-12-13, as were MT-63 and MT-64.

- `[OPTIONS] D-sparedoc-1 OD-16 decided — see docs/design-2026-12/SPARE-LIQUIDITY.md 11 for the full line: the owner's (b), with (e) as the member's opt-in sized at C_leaf (2,337 sat at 10 sat/vB at every member count); (d) and (d') dropped — revisit if signet shows hosts letting full-balance members pay at E instead of forcing them, if the owner wants (e) on by default, or when balances can exceed the capacity.`
- `[OPTIONS] D-sparedoc-3 to D-sparedoc-6 (the reserve's field, amount, the host's duty, G0's shared bump; amended by fix round 1, D-sparedoc-10 to 12) — as SPARE-LIQUIDITY.md 11; they are specified in 4.2a "The opt-in host reserve".`

### Fix round 1 of #249 (2026-12-13; reviews revsda and revsdb, both NACK)

| Finding | Change | Where |
|---|---|---|
| revsda M1 | The reserve is **per leaf**: `host_reserve` = C_leaf(r), the channel payout's bump, the same at 4, 23 and 64 members (2,337 at 10 sat/vB); the whole-factory figure C_factory (2,337 / 9,933 / 27,389 at 4 / 23 / 64 members, 10 sat/vB) is shown at join and never reserved; the rate is fixed at `join`, so the value at open equals the value declared; cap ⌊`channel_sat` / 2⌋, passed only above about 213 sat/vB; figures at 4, 23 and 64 members; tests 33, 37, 38 | 4.2a "The opt-in host reserve"; 9; AS |
| revsdb M1 | The cap is enforced **before signing**: the member declares `host_reserve` in `join` record 10 and the host refuses an out-of-range one with seat state 7, reason 20, before any seat exists. The host never aborts on `accept_channel` record 34 (sent after every partial signature, `channel.md` 8.1); a mismatch is evidence, routed by the larger value. Test 36 rewritten; reason 9 no longer used for it | 4.2a; `messages.md` 6.3, 7.9; 12 |
| revsdb M2, revsda M2 | `channel.md` 7.2, its changes row, L2a, 8.2, D11 and CN-D18, and `docs/SLICE-2-PLAN.md` SL2-B5 and RQ17e restated to the decided rule | those files |
| revsda L1, revsdb L2 | The owner's decision (three points) separated from the builder's specifics, which are marked "specified here" with their decision IDs | 4.2a |
| revsda L4, revsdb L3 | Scope (design-2 rule-1 lobbies only), old channels (keep record 34 = 0), older hosts (refuse record 10, fail closed) and privacy (the opt-in is visible to the host, D-sparedoc-11); test 39 | 4.2a; 12 |
| revsda L5, L6; revsdb nit | The guarantee says "absent a pin"; the host's stake given per state (1,056 at G3, 0 at G4, 1,688 at G0) | 4.2a |
| revsdb L1 (b) | 1242/2:273-274, not 272-273 | decisions |
| revsdb L4 | L2a already exists in the channel engine with 0 meaning none; its default stays 0 | 4.2a |

- `[OPTIONS] D-sparedoc-10 Per leaf or per factory (revsda M1) — designer: coverage is per client, "the account limit plus a share of liquidity-in-stock" (1242/2:322-323) — options: (a) per factory, every stall state as if this member bumped it alone (2,337 / 9,933 / 27,389 at 4 / 23 / 64 members, 10 sat/vB; above the cap at 23 members and 50 sat/vB, so every such lobby would not fit); (b) per leaf, the states only this member is paid by (2,337 at every count); (c) per leaf plus each shared state's per-member share (identical to (b) at every figure computed) — (b): it is the owner's 2,337 at every member count, is fixed at join, and a shared state's extra cost is a fee in a state any member under it can bump and whose payout already pays a surplus; C_factory is shown at join — revisit if the owner wants (a), capped, or if signet shows members bumping shared states alone.`
- `[DEVIATION] D-sparedoc-11 The opt-in is visible to the host — terms.md 9 sends no condition to the host, but join record 10 carries the opt-in's result before signing — options: declare in join (visible, refusable before signing); declare only at open (visible later, refusable only after partial signatures); pad every member to a common reserve — declare in join (revsdb M1); the host's duty not to treat the seat differently binds within the lobby only — revisit if hosts are seen to drop opted-in members.`
- `[OPTIONS] D-sparedoc-12 Where the cap is enforced (revsdb M1) — options: (a) host aborts on accept_channel record 34 (after partial signatures: every member Unfinished, a new outpoint); (b) join record 10, refused before any seat exists (new even record, reason 20); (c) a ready record — (b): nothing is signed with a member whose declared value breaks the cap, and an older host refuses the even record, failing closed; record 34 stays the channel's carrier, never a reason to abort — revisit if the join record is folded into a signed ready.`

## Changes, 2026-12-13: the M2 fix named (#215 landed)

The owner adopted #215's kickoff payout on 2026-12-12 (OD-1 (a)), and #215 merged after this section's rule 1. 4.2a's B0-3 gate condition now names it as the M2 fix, landed as spec and not yet built; the gate is unchanged (no member balance in a rule-1 factory until the member holds that payout, fully signed). Test 30 (a) names it. #215's rule-0 figures listed in `exit.md`'s changes of 2026-12-12 are restated there (`exit.md` changes, 2026-12-13).

## Changes, 2026-12-12: what makes a lobby design 2 (SL2-B9 spec pass)

**SAFE lane. Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. Not itself reviewed.** Source: `docs/notes/d2-open.md` 2 (planning review sl2b9plan, H-2, S-1). Same exception to the frozen proto specs as S3 above (D2B-19, row 227).

| Change | Where |
|---|---|
| New outer term **40 `tree_design`**: 2 = design 2. Absent: INTERIM, never credits. Any other value refused. The host's proposal builder and the member's `gz_tree_member_profile` read it, and nothing else | 3 |
| Vector **T1-D2** (T1 plus `tree_design` = 2) owed; T1 unchanged | 11 |

Term 40 was free on main and on every open branch on 2026-12-12.

## Changes, 2026-12-12: the minimum spare (balance gate B0-3)

**SAFE lane: it changes the tree's amounts, the funding formula and the member's checks.** Built on tentative owner decisions (OD-16, "minimum spare in K = 1 leaves": yes, plan draft 5; 2026-12-07); to be compared with the owner's final answers. Not itself reviewed. **Built 2026-12-17 (B0-3, the rule-1 pull request):** the host's builder proposes rule 1 with record 52, the member checks it with both builders, and rule 0 is kept for INTERIM and for design-2 factories saved without record 52. What is still owed is listed under "Built" at the end of this section's tests (12). Source: `docs/full-scope/02-liquidity-sales.md` C-13 and open point 9 below (verifyscope M7, G28). The job that measured the builder found that B0-3 is not a terms default: the half split is fixed in the builder and checked byte for byte, so a minimum spare changes the tree. **Same exception as S3 above:** this pass edits `spec/`, which governs the code.

| Change | Where |
|---|---|
| **Spare rule 1** for design-2 trees: every leaf's spare is exactly S_min(R) = P(R) + 546 (799 sat at 0.1 sat/vB), every channel output exactly c = `channel_sat` + P(R), and the tree is sized bottom-up, so every output into a child is exactly that child's requirement R1 and the funding is R1(root). This is the import's capacity mode, so the member can rebuild the tree with two builders | 4.2a |
| T1 at 4 members: funding 407,019 sat instead of 804,835 (the host locks 397,816 sat less, 49%); every count of T1 needs about half | 4.2a, 11 T8 |
| The member checks the exact amounts, byte for byte, with both builders, and refuses anything else (reason 9) | 4.2a; `safety-rule.md` C8; `messages.md` 7.2 |
| Spare rule 0 (the half split) stays for INTERIM trees and for design-2 factories saved before rule 1; a new design-2 proposal names rule 1 in `round_propose` record 52 `spare_rule`, and a member refuses one without it | 4.2a; `messages.md` 7.2 |
| Open point 9 closed. Open point 6 is settled for equal capacities only | 13 |
| Tests 21 to 32, each asserting amounts | 12 |

Record number: `round_propose` record 52 (`messages.md` 7.2) was free on main and on every open branch on 2026-12-12; so was MT-55.

**Fix round 1 (2026-12-12; reviews revspa and revspb, both NACK on one Medium).**

| Finding | Change | Where |
|---|---|---|
| revspa M-1, revspb M1 | D-b03spec-5 rewritten as a `[DEVIATION]` against 1143/26 with net-of-fees figures (T1-4 at 10 sat/vB: the member nets 94,900 under rule 1 against 192,563 under rule 0; the host loses about 799 against 100,253); options (d), (d') and (e) added to D-b03spec-1 with their host capital; the choice left to the owner (OD-16), recommended (e) | Decisions above; 4.2a "What it costs the host" |
| revspb M1 fix 2 | **B0-3 gate condition:** no member balance in a rule-1 factory until the M2 fix (#215's kickoff payout or an equivalent) lands, enforced by the zero-balance gate (D-b03spec-8) | 4.2a; `safety-rule.md` C8 split row and 12; `docs/SLICE-2-PLAN.md` 0 |
| revspb M1 fix 3 | Test 30: D2-5 under rule 1 with a coinless member | 12 |
| revspa L-1 | Section 9 compares a member's minimum channel with `channel_sat` exactly under rule 1 | 9 |
| revspa L-2 | A missing spare payout is reason 1 in 4.2a step 5 as in C8 | 4.2a |
| revspa L-3, revspb L1, revspa L-4 | `exit.md` 5.9's 800 sat/vB and X11's figures marked rule 0, X11 gains rule 1's; the rule-0 figures in #215 and #225 listed, to be restated by whichever of #215, #225 and #234 merges second | `exit.md` changes, 5.9, 11.5 |
| revspa L-5 | No lobby-level signal, recorded (D-b03spec-9) | Decisions above |
| revspa L-6, revspb L3 | R1 assumes every interior node is fixed (C8 requires it); test 25 calls the C import and is a precondition of the code PR; section AS runs to 1,000,000 sat/kvB | 4.2a; 12; `tools/spec-vectors.py` |
| revspb L2 | The host leaves a spare out of a sweep when it is worth less than its input's cost (D-b03spec-11); test 31 | 4.2a; 12 |
| revspb L4 | A rule-1 factory needs software with rule 1; `tree_profile` builder version 2 (D-b03spec-10); test 32 | 4.2a; `journal.md` |
| revspb nit 1, revspa N-2 | Under rule 1, terms whose c exceeds 2,100,000,000,000,000, or whose R1(root) at `target` does, are refused on receipt | 4.2a; 7 step 5 |
| revspb nit 2 | The import's minimum is checked on receipt only by a reader that signs rule-0 trees | 4.2 |
| revspa N-1, revspb nit 3 | Record 52's binding: the host's record-240 signature covers it; the two rules can build identical bytes, and then it binds nothing that matters | `messages.md` 7.2 |
| revspa N-3 | Later purposes carry no record 52; they inherit the saved factory's rule | 4.2a; `messages.md` 7.2 |

- `[OPTIONS] D-b03spec-1 The minimum spare's value (revised in fix round 1, revspa M-1, revspb M1; **decided 2026-12-13: OD-16 (b), with (e) as the member's opt-in at C_leaf, 4.2a "OD-16 decided"; the figures below are pre-#215 and are restated there**) — designer: the stock is "an amount that the LSP has inside the factory, which it can use to add more liquidity" (1242/1:173), "the only way for the LSP to provide actual inbound liquidity" (1242/1:929), and at the timeout "LSP-unilateral L outputs are split among clients" (1242/1:615); with one client "such a construction is pointless" (1242/1:452); but the inversion exists "to force the LSP to handle unilateral closes and pay for them" (1143/26:9), and the clients "impose a minimum reserve on the LSP" so it always has something to lose (1242/1:386); SuperScalar's capacity mode defaults the stock to 546 (capacity_leaf_stock) — options, with T1-4's funding at R = 0.1 sat/vB and r_plan = 10 sat/vB: (a) no spare output (not buildable by the import: leaf_output_amounts refuses a stock below dust); (b) S_min = P(R) + 546, 799 sat, funding 407,019; (c) 546 with no payout, funding 406,007, one payout fewer per member; (d) S_min = P(R) + 546 + C_E(r_plan), 5,899 sat, funding 427,419 (+20,400, 5%): abandoning a member at D2-5 costs the host at least the member's C_E; the member nets 98,209 at 10 sat/vB, because claiming the spare payout costs its own 2,337; (d') as (d) plus the spare payout's own child, 8,236 sat, funding 436,767 (+29,748, 7%): the member nets 100,546, above its balance; (e) (b)'s amounts tied to DESIGN-2-BUILD D2B-21 (`channel.md` CH-14 host reserve: b ≤ capacity − host_reserve, host_reserve ≥ C_E at the member's planning rate), funding 407,019 (no extra host capital), the member's receiving room 5,100 smaller; the member nets 94,900 = its largest balance, and the host loses its 5,100 reserve plus the 799 spare — **the choice is the owner's (OD-16, with Q6/D2B-21)**; recommendation: (e), the designer's own mechanism (1242/1:386) at no host capital, and (d') if the owner declines D2B-21; under every option rule 1 holds no member balance until the M2 fix lands (D-b03spec-8). The amounts written in 4.2a, T8 and tests 21 to 30 are (b)'s, which (e) keeps; if the owner takes (d) or (d'), S_min and those figures are restated before code (tools/spec-vectors.py section AS already computes them) — revisit at the owner's answer on OD-16 and D2B-21, or if the signing-item count (05, B0-2) makes (c) worth its cost.`
- `[OPTIONS] D-b03spec-2 Where the excess goes — terms.md 4.2 (rule 0) splits top-down in equal shares, so members under smaller subtrees get more (open point 6); SuperScalar answered with per-member capacities sized bottom-up (#495, factory_set_member_capacities) — options: (a) top-down, the excess to the channel (channels unequal); (b) top-down, the excess to the spare (spares not minimal); (c) bottom-up, no excess — (c): every leaf is the same, so a member checks exact amounts from the terms alone, the import's capacity mode rebuilds the same bytes as an independent check, and the host locks no excess at all (T1 at 3 members: 305,200 against 804,835) — revisit if per-member capacities (different c per member) are taken in.`
- `[OPTIONS] D-b03spec-3 A rule or a term — options: (a) a derived rule, no new term; (b) a new even term for the spare, at least S_min — (a): without sales a larger spare has no use in a one-member leaf (1242/1:452), and a term would give one lobby two valid trees to judge — revisit with shared leaves (K > 1), whose stock is sold and needs a host-chosen amount (02-liquidity-sales.md C-13).`
- `[OPTIONS] D-b03spec-4 How old factories stay unaffected — options: (a) a new proposal record naming the rule (record 52), absent meaning rule 0; (b) the builder version in journal record tree_profile only; (c) nothing, since the funding amounts differ — (a): the rule is then in the saved, signed proposal itself, which every rebuild already reads (restart, the zero-balance gate, the exit engine), and a member whose software predates it refuses record 52 as an unknown even record instead of failing on amounts; (b) is not in the proposal a tower or a restored copy holds; (c) fails with a misleading reason — revisit if the proposal format is versioned as a whole.`
- `[DEVIATION] D-b03spec-5 The host's stake against abandonment shrinks (rewritten in fix round 1, revspa M-1, revspb M1; **OD-16 decided (b) on 2026-12-13: with #215 the member needs no coin and nets 98,719 at D2-5, 97,663 at G4, at 10 sat/vB; 4.2a "OD-16 decided"**) — designer: his coverage puts "the account balance onchain, minus mining fees" (1242/2:273-274), "plus some extra amount as a buffer" (1242/2:280-281); the LSP "***must*** initiate the unilateral exit itself, *and* pay for the confirmation of those nodes, or else it risks loss of all funds" (1143/26:18), "a way to force the LSP to handle unilateral closes and pay for them" (1143/26:9); its coverage is "the account limit plus a share of liquidity-in-stock" (1242/2:318-326) — under rule 0 the spare is the host's stake in every path where it leaves a member's leaf transaction unconfirmed, not only at E. Worked, T1-4 at R = 0.1 sat/vB, a member whose balance equals its capacity (100,000), the host publishing its path to the leaf kickoff and leaving (D2-5), fees at 10 sat/vB: under rule 0 the member pays C_E = 5,100 and the spare payout's child 2,337 and **nets 192,563**, and the host loses 100,253; under rule 1 (b) the 546-sat spare payout is not worth its 2,337-sat child, so the member **nets 94,900, 5,100 below its balance**, and needs a wallet coin of at least C_E to get even that, and the host loses **about 799**. A coinless member cannot confirm the two-key leaf transaction at all above the anchor-only rate (verifyscope M2, still open on main): under rule 1 that freeze costs the host 799 sat per victim instead of about 100,000 — options: (d), (d') or (e) of D-b03spec-1, and in every case the M2 gate of D-b03spec-8 — choice: the owner's (OD-16); recommended (e) with the M2 gate. No principal is lost under any option (the channel payout pays the capacity, the commitment pays b); what moves is who pays fees above R and how long a coinless member waits — revisit at the owner's answer on OD-16 and D2B-21 (Q6), or if sales or rotation let a balance exceed the capacity.`
- `[UNCLEAR] D-b03spec-6 E's placement after the minimum spare — exit.md 4.4 places E S_spare blocks later so that the host can sweep a forced member's spare before its payout, because otherwise "every member the host forces out also collects its leaf's spare liquidity at E" — options: (a) keep the placement; (b) drop S_spare from it under rule 1, shortening the host's capital life by about 144 blocks — (a), unchanged here: the windfall is now 546 sat per member, so the reason is small, but dropping it changes the host's forcing dates (H6), a separate SAFE change — revisit with the owner when host capital is weighed (OD-44).`
- `[OPTIONS] D-b03spec-7 A new rule-0 design-2 proposal after rule 1 lands — options: (a) refuse; (b) accept either rule — (a): one tree, one encoding (4.2), one code path at signing; rule 0 survives only for rebuilding saved factories and INTERIM trees — revisit never, unless rule 1 is withdrawn.`
- `[OPTIONS] D-b03spec-8 Rule 1 gated on the M2 fix (fix round 1, revspb M1 fix 2; **satisfied once #215's kickoff payout is built, 2026-12-13**) — designer: the host pays for the exit or loses the subtree's funds (1143/26:18); verifyscope M2: a coinless member can be stalled at the leaf kickoff — options: (a) rule 1 holds no member balance until #215's kickoff payout or an equivalent lands; (b) keep rule 0 until then — (a): the code can be built and tested at zero balance, the 49% saving arrives with the fix, and the freeze is closed by a payout rather than by host capital; the zero-balance gate enforces it (4.2a "B0-3 gate condition") — revisit if #215 is rejected, then (b) or option (d') of D-b03spec-1.`
- `[OPTIONS] D-b03spec-9 A lobby-level signal for rule 1 (revspa L-5) — options: (a) a terms record or feature bit, so a seat whose software predates rule 1 does not fit; (b) none: such a lobby forms and fails at the proposal (unknown even record 52), moving no money — (b) for now: every design-2 member from rule 1's release supports it, a mismatch costs one lobby, and a new outer-terms type would change T1's bytes and digests (4.6's S2-D10) — revisit if mixed-version lobbies occur on signet.`
- `[OPTIONS] D-b03spec-10 Restoring a rule-1 factory into older software (revspb L4) — options: (a) state it and fail closed; (b) a journal format marker older builds understand — (a), with `tree_profile` field 10 (builder version) written as 2 for a rule-1 factory so that software from rule 1 on names the cause for any later rule; builds older than rule 1 cannot be taught after the fact and refuse record 52 as an unknown even record, which moves no money — revisit with the journal's format version (journal.md open point 3).`
- `[OPTIONS] D-b03spec-11 The host's sweep of a rule-1 spare (revspb L2) — options: (a) always sweep; (b) leave out of a sweep any spare whose value is below its input's marginal cost at the sweep's rate — (b): a CSV script-path input adds about 84 vB, more than 799 sat above about 9.5 sat/vB; the spare is then left to the member's spare payout at E, which is the host's money only — revisit never.`

## Changes, 2026-12-08: the exit-fee rate R, the member's floor and the exit cost (DESIGN-2-BUILD S3)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Not itself reviewed. **A marked, dated exception to the frozen proto specs (2026-12-08):** the owner keeps `spec/` as the proto specs while a new set is written; whether design 2's edits go here or only into the new set is open (`docs/design-2026-12/DESIGN-2-BUILD.md` D2B-19), and this pass follows the note's recommendation to edit `spec/`, which governs the code, and carry each edit into the new set.

| Change | Where | DESIGN-2-BUILD |
|---|---|---|
| Term 32 named the exit-fee rate R: it binds the tree, the payouts, the distribution transaction and every host commitment; default 100 sat/kvB; one pre-signed rate per transaction | 4.4 | TM-1 |
| Three member conditions: `min_tree_feerate` (the floor on R), `planning_feerate` (r for the cost shown), `max_exit_cost`; a lobby below the floor or above the cost does not fit | 9 | TM-2, TM-4 |

## Changes in draft 3 (2026-12-03): the signing checks

Not itself reviewed.

| Change | Where |
|---|---|
| Spare-liquidity output at least 546 sat; payouts pay at least the member's own channel output | 4.4 |
| E's placement is checked by the host (H6); the member checks `messages.md` record 24's lower bound and (review of #138) an upper bound from the frozen lifetime and wind-down | 4.5 |
| A design-2 member accepts a `target` of at most 230 | 7 step 5a |

## Changes, 2026-11-16: the host-paid tree fee rate

Not itself reviewed. Specifies `exit.md` 5.9 (draft 3).

| Change | Where |
|---|---|
| Term 32's floor raised from 1 to 100 (0.1 sat/vB). The rate is chosen and paid by the host, from the funding, on every tree transaction and payout | Section 3, term 32 |
| New section 4.4: who pays, the payout reserve P(r), the spare-liquidity floor, and why there is no "fee payer" term | Section 4.4 |

## Changes, 2026-11-17: review of PR #48

Not itself reviewed. From `docs/reviews/review-pr48.md` (accept after fixes).

| Finding | Change | Where |
|---|---|---|
| M1 | The design-2 channel check is against the promise: channel output ≥ max(`channel_sat`, the member's minimum) + P(r); capacity is defined as output − P(r) only after it | 4.4 |
| M2 | R(leaf) has a design-2 form with P(r) on the channel and the spare liquidity; the builder receives `channel_sat` + P(r) | 4.2, 4.4 |
| M7 | One fee rule: each tree transaction pays the rate for its own signed size (the builder of #46 and later); the pin `e6573950`'s single `fee_per_tx` is INTERIM | 4.2 |
| L2 | P(r) uses 125 vbytes (a 65-byte signature fits) | 4.4 |
| H2 | The end height under design 2 is placed `host_spare_by` after the wind-down: 190 blocks at D ≤ 3 on signet (with the confirmation round's N4: the sweep's allowance and the proposal's spare-liquidity delay) | 4.5 |

## Changes after review 3

| Finding | How it was handled | Where |
|---|---|---|
| F1 shape table against `factory_set_level_arity` | The shape entry now carries the interior widths and a separate leaf kind, which must be 3 (one-member pseudo-Spilman leaf, K = 1); the import's last arity entry is the leaf kind. The split rule is stated, so a reader can check every entry statically; an entry that would make a multi-member or non-pseudo-Spilman leaf is refused on receipt. Confirmed by building the corrected T1 shapes with the import on the build server | Section 4 |
| F1 vectors | T1 uses the shapes {up to 4: leaf kind 3} and {up to 16: width 4, leaf kind 3}; T1 to T6 regenerated | Section 11 |
| F4 leaf amount against channel size | Term 30 renamed `channel_sat` (the smallest channel output on any leaf); the funding amount and the fee per transaction are now functions of the terms, the member count and the shape | Sections 3, 4.2 |
| F11 keep-alive against step timeout | `step_timeout_ms` now starts at 60,000 ms, twice the keep-alive | Section 3 |
| F13 member-side writes | A current version is saved only when the member readies for it | Section 7 |
| F16 "T1 is the slice 1 example" | True again: T1 builds the Slice 1 tree for 3 to 16 members | Sections 2, 11 |
| F17 fixed levels | The number to write is D, the depth of the deepest leaf, from the split rule | Section 4.2 |
| F19 stale "(provisional)" text | Section 10.4 states draft 3's decision; former open point 8 closed (draft 3 keeps those values in the proposal) | Sections 10, 13 |
| F24, F25 anchors and 16-wide levels | Tree anchors are always on in 1.0.0 (owner decision 6), so an interior width is at most 15 | Section 4.1 |
| F28 protocol id | No change here: the terms records carry no protocol field; the tags carry the domain | Section 6 |
| Slice 1 values | Short factory life in T1 (144 blocks plus 36 of wind-down), so the host recovers its signet coins by its timeouts (**proposed, owner to confirm**) | Section 11 |

## Changes, 2026-12-08: payment limits, invitation-only, the join check and the commitment's cost (SL2-A5f)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Not itself reviewed. SAFE lane (it decides whether a member joins). **A marked, dated exception to the frozen proto specs (2026-12-08):** the owner keeps `spec/` as the proto specs while a new set is written; whether new rules go here or only into the new set is open (`docs/design-2026-12/DESIGN-2-BUILD.md` D2B-19, register row 227), and this pass follows D2B-19's recommendation to edit `spec/`, which governs the code, and to carry each edit into the new set. Source: `docs/SLICE-2-PLAN.md` piece SL2-A5f. The exit-fee rate R, the member's floor on it, `planning_feerate`, `max_exit_cost` and `max(C_E, C_leave)` are DESIGN-2-BUILD S3's (TM-1 to TM-4, pull request #167) and are not redefined here.

| Change | Where | Source |
|---|---|---|
| Payment limits as adjustable host terms (74 `payment_min_sat`, 76 `payment_max_sat`, 78 `max_in_flight_sat`), compared with three new member conditions | 3, 4.6, 9 | Register row 171 |
| Type 38 `invitation_only` made valid | 3 | Owner decision 10; register rows 7, 160, 173; `messages.md` 6.3, 6.11 |
| Row 186's join check: refuse a new lobby when the wallet's coins cannot fund the worst-case concurrent claims of all its coin-backed factories; a wallet with no coin is not refused (owner decision 6) and runs every factory under the coinless cap | 9 | Register row 186; piece SL2-F3 |
| The commitment's own cost in `C_leave`: `C_commit(r, 0) + C_sweep(r)` of `channel.md` 6.4 | 9 | `channel.md` 6.4 (#176); DESIGN-2-BUILD TM-3 |
| No new terms vector for Slice 2: T1's bytes are unchanged | 4.6, 11 | Decision S2-D10, option (a) |

- `[UNCLEAR] Row 186's join check against owner decision 6 — row 186 (proposed): "refuse a new join when the wallet cannot fund the worst-case concurrent claims of all its factories"; owner decision 6 (2026-12-03): no reserve, a member holds no coins for fees (exit.md 5.1); the designer: "move some funds onchain and reserve it for paying for unilateral close fees", and "This reserve is not locked" (1242/1) — read literally, row 186 refuses every join of a wallet with no coin, which decision 6 allows — options: (a) refuse only wallets that hold coins but too few, and let a wallet with none join with every factory under P-1's coinless cap; (b) a factory the coins do not cover runs under the coinless cap instead of being refused; (c) row 186 literally — (a): it keeps decision 6 for the coinless member, keeps row 186's refusal for the case it was written for (coins counted on that are not there), and fails closed: a wallet with coins never treats an uncovered factory as covered; (b) would let one wallet mix capped and uncapped channels by accident of coin order — revisit at the owner's answer on row 186, or with MULTI-FACTORY G1.`
- `[OPTIONS] Payment limits: fixed or adjustable terms — row 171 (a): "host terms with ranges, checked against the member's conditions" — options: fixed terms (1 to 63); adjustable ranges (64 to 127) — adjustable, as row 171 says: a host can tune limits during the lobby inside a range the member has judged as a whole (decision 1's default, 9) — revisit if channel.md fixes them as protocol constants (row 171's own revisit).`

## 1. What the record is

A host's terms for one lobby are two signed records.

| Record | Holds | Changes | Digest | Signed by |
|---|---|---|---|---|
| **Outer rules** | The profile, every fixed term, and for each adjustable term its allowed range | Never. Different outer rules are a different lobby | `outer_digest`: the lobby identifier | Host's long-term key |
| **Current values** | A version number, the outer digest, and one value for each adjustable term | Only to a higher version, only inside the ranges, only until the freeze | `current_digest` | Host's long-term key |

The host's long-term key is its BOLT 8 key, the key the member pinned when it connected (`messages.md` section 2).

Both records travel in `terms_offer`. Each signature is over its own record's digest, so either record can be shown to a third party without the message around it.

## 2. Encoding rules

Both records are BOLT 1 TLV streams with these extra rules. Together they make the encoding **canonical**: one set of terms has exactly one valid byte string, so equal terms always have equal digests.

1. BOLT 1's rules: BigSize type and length, minimally encoded; types strictly increasing; a length past the end is invalid.
2. **Fixed widths.** Every value has the exact size in its table. No truncated integers (`tu64` and the like are not used), because they give a second way to write a value unless every reader checks for leading zeros.
3. **Even types must be understood.** A record with an unknown even type makes the whole record invalid. **Every term that can cost the member money or affect what it signs has an even type.** An app that does not understand such a term must refuse the lobby rather than ignore the term.
4. **Odd types are for display only** (a host name, a description). An app may skip them. They are still inside the digest and the signature.
5. **Type numbers say what kind of term a record is.**

| Types | Kind | In the outer record | In the current record |
|---|---|---|---|
| 1 to 63 | Fixed terms, and display text | The value | Never (2 and 4 have their own meaning there) |
| 64 to 127 | Adjustable terms | The range: `u64` minimum then `u64` maximum, 16 bytes | The value: `u64`, 8 bytes |
| 128 and up | Reserved | Invalid in draft 2 | Invalid |

So an app that meets an unknown even type in 64 to 127 knows it is an adjustable term it cannot judge, and refuses.

6. A reader checks every bound in sections 3 and 4 and refuses a record that breaks one. Bounds are the widest values the software accepts at all; a member's own conditions are narrower.
7. Limits: an outer record is at most 4,096 bytes; a current record at most 1,024 bytes. The Slice 1 example (vector T1) is 225 bytes and its current record 70 bytes. The limits leave room for a long shape table and display text, keep both records inside one `terms_offer`, and bound what a reader must hold.

## 3. The outer rules

Required unless marked. "Slice 1" says which values a Slice 1 app accepts; others are refused by Slice 1 apps.

| Type | Term | Size | Bounds | Slice 1 | Why it is here |
|---|---|---|---|---|---|
| 2 | `chain` | 32 | | The genesis hash of the host's network, internal order: signet `f61eee3b…08000000` or testnet4 `43f08bda…00000000` | A record for one network can never be used on another. Mainnet is refused (`SLICES.md` rule 3). The member refuses a chain other than its own (`messages.md` section 2, contract v2 item 15) |
| 3 | `host_alias` | 1 to 32 | UTF-8 | Optional | Display only |
| 4 | `host_key` | 33 | Valid point | Must equal the pinned BOLT 8 key | Binds the terms to the key the member connected to |
| 5 | `description` | 1 to 280 | UTF-8 | Optional | Display only |
| 6 | `lobby_salt` | 16 | Random | Required | Two lobbies with the same rules get different identifiers. 128 bits make a collision among one host's lobbies negligible. A host MUST draw a fresh salt for every lobby and MUST NOT reuse one: a withdrawal is final and hides every listing with that identifier, so a reused salt would silently hide the new lobby (`discovery.md` W4) |
| 8 | `profile` | `u8` | 1 Safety, 2 Standard, 3 Starter, 4 Circle | 2 only | `LOBBY.md`: four profiles; Slice 1 has Standard only |
| 10 | `target` | `u16` | 3 to 1,000 | | Start at once at this many members (host not counted). 3: Slice 1 needs at least three members. 1,000: the largest tree built and signed so far (`KNOWLEDGE-BASE.md` section 4) |
| 12 | `minimum` | `u16` | 3 to `target` | | Start at the deadline only with at least this many |
| 14 | `deadline` | `u64` | Unix seconds | | When the start rule is applied if the target was not reached |
| 16 | `on_shortfall` | `u8` | 0 cancel, 1 carry over | 0 only | `LOBBY.md`: cancelling is the default |
| 18 | `ready_window_ms` | `u32` | 1,000 to 600,000 | | How long members have to answer a ready check. At least 1 s to cross a network; at most 10 minutes, beyond which "present now" means little. It may be below the keep-alive: a member whose connection drops during a ready check only misses that check |
| 20 | `signing_budget_ms` | `u32` | `step_timeout_ms` to 86,400,000 | | Total time for all attempts (`signing-round.md` section 11: a time budget, not a count). At most a day |
| 22 | `step_timeout_ms` | `u32` | 60,000 to 600,000 | | The longest a party waits for one round message. At least twice the 30 s keep-alive of `messages.md` section 2, so a dead connection is noticed, and the member can reconnect, within one step |
| 24 | `shape_table` | 4 to 1,000 | Section 4 | | Every member's app builds the same tree for the same number of members (`LOBBY.md`) |
| 26 | `lifetime_blocks` | `u32` | 1 to 52,560 | | How long the factory is active. 52,560 blocks is about a year, far above the 30 days the design expects (4,320 blocks) |
| 28 | `winddown_blocks` | `u32` | 1 to 52,560 | | The winding-down period after the lifetime (design: about 3 days, 432 blocks) |
| 30 | `channel_sat` | `u64` | 546 to 2,100,000,000,000,000 | | **The smallest channel a member gets**: every member's leaf pays at least this to its channel output (section 4.2). Under spare rule 0 (INTERIM, and design-2 factories saved before rule 1) the leaf holds the same again as spare liquidity, plus fees; under spare rule 1 (every new design-2 tree, 4.2a) the channel output is exactly this plus P(R) and the spare only S_min(R). 546 is the import's dust limit [C: `channel.h:14`]; the maximum is the supply in satoshis. Draft 1 called this `leaf_amount_sat` and gave it two meanings (review 3, F4) |
| 32 | `tree_feerate` | `u32` | 100 to 1,000,000 satoshis per 1,000 vbytes | | Fee rate of the tree transactions and payouts (section 4.2), **chosen and paid by the host** from the funding (section 4.4); each tree transaction pays it for its own signed size, and `round_propose` carries it in record 30. The import also allows 0 (no fee and a zero-value anchor); these terms do not. Thousandths of a satoshi per vbyte are needed: the owner's test rate is 0.1 sat/vB, which is 100 here and the floor (Bitcoin Core's relay floor from 29.1). The ceiling, 1,000 sat/vB, is far above any fee seen |
| 34 | `switches` | `u8` | Bit 0 names, bit 1 chat, bit 2 rule-change requests; other bits 0 | 0 | `LOBBY.md`: three host switches. A set unknown bit is refused, since this is an even record |
| 38 | `invitation_only` | `u8` | 1 | Optional; refused by Slice 1 apps | Seats only with the host's invitation or approval (`messages.md` 6.3, 6.11; owner decision 10; SL2-A5f, 2026-12-08). Absent: open to anyone. 0 is refused (absent says it) |
| 40 | `tree_design` | `u8` | 2 | Optional; refused by Slice 1 apps | **What makes a lobby design 2** (SL2-B9 spec pass, 2026-12-12; `docs/notes/d2-open.md` 2). 2: the lobby forms design-2 factories. The member's app takes its signing profile from this term alone (`gz_tree_member_profile`). A `ready` then carries record 64, and a proposal carries records 44, 52 (value 1) and 64 (`messages.md` 6.4, 7.2). Absent: INTERIM, whose factories never credit a member (`safety-rule.md` 12). Any other value is refused. The zero-balance gate still derives what is credited from the held set, never from this term |
| 44 | `claim_delay` | `u16` | 1 to 65,535 as read; section 9's floor and ceiling to be joined | Only with type 40; refused by Slice 1 apps | **D**, in blocks: how long after its own commitment confirms the host waits before it may take back a payment to the member (`channel.md` 5.1, CE-1). For those blocks the member alone can claim the payment. Fixed for the lobby, so it is part of its identity. 0, and a record without `tree_design` 2, are refused as malformed. Absent: only in factories saved before the term (section 9) |
| 64 | `joining_fee_sat` | 16 | Range, `min` ≤ `max` ≤ 2,100,000,000,000,000 | | A flat joining fee, taken from the first payment the member receives (decision 2). Not collected in Slice 1 |
| 66 | `fee_base_msat` | 16 | Range, `max` ≤ 4,294,967,295 | | The per-payment base fee. The ceiling is BOLT 7's `fee_base_msat` width (`u32`) |
| 68 | `fee_proportional_millionths` | 16 | Range, `max` ≤ 4,294,967,295 | | The per-payment proportional fee, in BOLT 7's unit and width |
| 74 | `payment_min_sat` | 16 | Range, `max` ≤ `channel_sat` | Optional; refused by Slice 1 apps | The smallest payment the host forwards to or from a member (4.6; register row 171). Absent: no limit beyond the channel's |
| 76 | `payment_max_sat` | 16 | Range, `min` at least 74's `max` when 74 is present, `max` ≤ `channel_sat` | Optional; refused by Slice 1 apps | The largest single payment (4.6) |
| 78 | `max_in_flight_sat` | 16 | Range, `max` ≤ `channel_sat` | Optional; refused by Slice 1 apps | The most a member's channel carries in pending payments toward the member (4.6) |

Reserved even types, not valid in draft 2: 70 a joining fee as a share of the chain cost with a ceiling (decision 2, proposed for 1.0.0, **(open)**); 72 the fee for extra receiving room (the receiving-room phase of 1.0, decision 3); 36 the share of seats for members who bring nothing. Type 38, invitation-only, is valid from Slice 2 (SL2-A5f, 2026-12-08), and so are 74, 76 and 78. Type 40, `tree_design`, is valid from SL2-B9 (2026-12-12), and type 44, `claim_delay`, from 2026-12-29. An app that sees one refuses the lobby, which is the right default for a term it cannot judge.

[MILESTONE-ONLY] MT-56, INTERIM lobbies formed beside design-2 lobbies. Here: type 40's "absent: INTERIM": a lobby without it still forms, at zero balance, after design-2 lobbies exist. Real 1.0: every lobby design 2; a record without type 40 refused once the INTERIM branch retires. Designed: `docs/design-2026-12/DESIGN-2-BUILD.md` 2.4.

Not in the record: anything about channels (revocation window, reserve, dust limit), timed layers, end-date payouts and deposits. They arrive with the slices that use them, as new even types. The tree settings that are the same for every attempt (spare-liquidity delay, layer step and states) stay proposal fields, as `signing-round.md` draft 4 section 4.1 decides; a member judges them at signing (C8).

## 4. The shape table

The tree's shape depends on the number of members. The host fixes it per size in the outer rules, so the shape is never chosen after members are known.

### 4.1 Encoding, and what the import makes of it

Value: one or more entries, each

| Field | Size | Bounds |
|---|---|---|
| `max_members` | `u16` | 3 to 1,000; strictly increasing from entry to entry |
| `n_interior` | `u8` | 0 to 6 |
| `interior` | `u8` × `n_interior` | 4 to 15 each: the width of each interior level, from the root down |
| `leaf_kind` | `u8` | **3 only** in 1.0.0: a one-member pseudo-Spilman leaf |

[MILESTONE-ONLY] MT-22, One member per leaf (K = 1). Here: `leaf_kind` 3 only: one-member pseudo-Spilman leaves. Real 1.0: shared leaves (K > 1) with sales; K = 1 leaves keep only a minimum spare. Designed: `docs/full-scope/02-liquidity-sales.md` 4; `docs/full-scope/04-rotation-laddering.md` 10.

For n members the first entry with `max_members` ≥ n applies. The last entry's `max_members` must be at least `target`.

**What the imported builder does with it.** The engine calls `factory_set_level_arity` with the list `interior ‖ leaf_kind` (length `n_interior` + 1) [C: `src/factory.c:1164-1176`]. The import reads that list in a way draft 1 did not say:

- The **last entry is also the leaf type**: `leaf_arity` is set to it [C: `src/factory.c:1175-1176`]. The leaf types are 1, 2 and **3 = `FACTORY_ARITY_PS`**, pseudo-Spilman [C: `factory.h:52-56`].
- A depth beyond the list uses the last entry [C: `src/factory.c:927-932`]. So below the interior levels, every depth uses 3, and the real tree is usually deeper than `n_interior` + 1.
- At a depth whose entry is 3, a node with one member is a pseudo-Spilman leaf (K = 1), and a node with more is split **in two** [C: `src/factory.c:948-955`, `:971-975`].
- At a depth whose entry is a width a ≥ 4, a node with **at most a members is itself one leaf**, with several members (`setup_nway_leaf_outputs`) or, for one member, the non-pseudo-Spilman `setup_single_leaf_outputs` [C: `src/factory.c:948-955`, `:1774-1808`]. That is what made draft 1's T1 unusable (review 3, F1). A node with more than a members is split into a children (below).
- Widths 1, 2 and 3 have special meanings at interior depths (1 and 2 are other leaf types, 2 splits by a different rule, 3 splits in two) [C: `src/factory.c:948-955`, `:971-986`]; draft 2 allows none of them as an interior width. Binary splitting is what the leaf kind 3 already does below the interior levels.
- At most 8 entries are read [C: `factory.h:415`, `src/factory.c:1172`], so `n_interior` is at most 7; draft 2 allows 6, leaving one entry spare.
- Interior widths stop at 15 because tree anchors are always on in 1.0.0 (`signing-round.md` section 4.1, owner decision 6) and a node has at most 16 outputs [C: `factory.h:21`]. The first import silently left out the anchor of a node with 16 children; at `50f7fa13` it refuses such a node [C: `src/factory.c:1921-1926`, `:2107`].
- **At `50f7fa13` a width level holding at most its width in members no longer makes one multi-member leaf**: it keeps splitting until every leaf is of the leaf kind, so it builds one-member leaves [C: `src/factory.c:1132-1142`] (SuperScalar #486). The split rule below still refuses such a node (m ≤ a), which is stricter than the import and refuses only shapes that would also have built under the first import's rule. Allowing them is possible later; nothing in 1.0.0 needs it.

### 4.2 The tree an entry builds

Every reader must be able to compute, from the terms alone, the tree's leaves, its depth, the fee per transaction and the funding amount. These rules are the import's behaviour written out; RD test 12 and section 12 test 17 check them against the import.

**The split rule.** Let `levels` = `interior ‖ leaf_kind`, and let the entry for depth d be `levels[d]`, or the last entry if d is past the end. A node at depth d (the root is depth 0) with m members, in member order:

- entry 3: if m = 1 the node is a leaf; otherwise its children hold ⌊m/2⌋ and m − ⌊m/2⌋ members, in that order;
- entry a ≥ 4: m must be greater than a (otherwise the shape is invalid for this n, section 4.3); the node has up to a children, made in order: with r members still unplaced and j children made so far, the next child takes ⌈r / (a − j)⌉ members, until none are left [C: `src/factory.c:994-1010`].

**D**, the number of fixed levels: the depth of the deepest leaf. The proposal's `fixed_levels` must equal D (`messages.md` 7.2), and the engine passes D to `factory_set_static_near_root`, so every interior node is a fixed (kickoff-only) node and every leaf is a kickoff and state pair [C: `src/factory.c:1659-1669`]. A smaller value builds a different tree; a larger one builds the same bytes (build server, 2026-11-12); only D is accepted, so that one tree has one encoding.

**The fee of each tree transaction.** **The rule** (from the re-import of #46 on, and so for every design-2 slice): each tree transaction pays exactly ⌈`tree_feerate` × its own signed virtual size / 1000⌉ [C at `50f7fa13`: `src/factory.c:588-608` `node_reserve` and `factory_tree_tx_fee`; `src/fee.c:92-114`]. The first import (pin `e6573950`) paid one fee, `fee_per_tx`, on every tree transaction instead [C at `e6573950`: `src/factory.c:1694-1696`, `:1759-1761`, `:1299-1300`]. A tree transaction with k P2TR outputs and the anchor has 64 + 43·k unsigned bytes and

```
vsize(k)  = ⌈(4 × (64 + 43·k) + 2 + 66) / 4⌉ = 81 + 43·k vbytes
fee(k)    = ⌈ tree_feerate × vsize(k) / 1000 ⌉
anchor    = 240 satoshis (0 at rate 0, which draft 2 does not allow)
```

the 2 for the segwit marker and flag and the 66 for a witness of one 64-byte signature. In T1 at 100 sat/kvB: the leaf's kickoff (k = 1, 124 vbytes) pays 13 sat, a two-output transaction (167 vbytes) 17 sat, a four-output one (253 vbytes) 26 sat. The proposal carries the rate itself (`round_propose` record 30), which must equal the frozen terms' rate. The first import paid one fee on every transaction, the rate for the largest one, V; V is still computed (`gz_tree_params`) and is now only a size bound.

**The funding amount.** With every interior node fixed, the import gives a node's coins less its fee and the anchor (240 satoshis, `ANCHOR_OUTPUT_AMOUNT` [C: `channel.h:19`]) to its children in equal shares, the remainder to the last child, and splits a leaf's coins, less its kickoff's fee and anchor and its state transaction's fee and anchor, into a channel and an equal spare-liquidity output [C at `50f7fa13`: `src/factory.c:2131-2142`, `:2194-2205`, `:1604-1649`]. So define, for a node, its requirement R, as follows.

With the rule above (own-size fees) and, **under design 2**, the payout reserve P(r) of section 4.4 on the channel (and so, by the equal split, on the spare liquidity):

```
c                       = channel_sat + P(r)                    the capacity the builder receives for every member
R(leaf)                 = 2 × c + fee(leaf kickoff) + fee(leaf transaction) + 2 × 240
R(node with k children) = k × max R(child) + fee(node) + 240
funding_amount          = R(root)
```

where fee(x) = ⌈`tree_feerate` × vsize(x) / 1000⌉. Without payouts (Slices 1 to 2 on #46), P(r) is 0 in these lines. In T1 at 4 members and 100 sat/kvB: 802,811 without the reserve, 804,835 with it (P(100) = 253) [R; vector owed, `exit.md` open point 24].

**This is spare rule 0**, the half split. It applies to INTERIM trees and to design-2 factories whose saved proposal carries no `spare_rule` record (`messages.md` 7.2 record 52). **Every new design-2 tree uses spare rule 1 instead (4.2a)**: the spare at its minimum and the tree sized bottom-up.

**The import's minimum.** `factory_build_tree` also refuses a funding amount below 2 × (2 × leaves − 1) × (fee(1) + 240) + 1,092 × leaves [C at `50f7fa13`: `src/factory.c:2388-2404`], whatever the shape. At 0.1 sat/vB that is 253 sat per assumed transaction, so terms whose `channel_sat` is small can make a member count unfundable: T1's shapes need `channel_sat` of at least 685 at 8 members (638 at 4). A reader that signs rule-0 trees (INTERIM) refuses such terms on receipt (section 7, step 5). A reader that signs design-2 trees checks rule 1's bounds instead (4.2a), and the import's minimum never binds there (fix round 1, revspb nit 2).

The proposal's `funding_amount` must equal R(root). With it every leaf's channel output is at least `channel_sat`, and the leaf with the largest requirement gets exactly `channel_sat`. Leaves under smaller subtrees get more, because the import splits equally between children, not by their sizes: with 3 members, member 1's channel is about twice `channel_sat` (build server, below). Requesting a split by subtree size is listed for SuperScalar **(open)**.

**Confirmed by building**, 2026-11-16, on the build server with the imported code at pin `50f7fa13…`, using `signing-round.md` section 13's order and section 4.1's Slice 1 settings and T1's values (`channel_sat` 100,000, fee rate 100). The first import (`e6573950`, one fee of 17 or 26 sat on every transaction) gave 802,827, 1,605,586 and 3,211,970.

| Members | Level arity | Fees (sat) | funding_amount | Leaves | Channels |
|---|---|---|---|---|---|
| 3 | [3] | 13, 17 | 802,811 | 3, each pseudo-Spilman with 1 member | 200,383; 100,000; 100,000 |
| 4 | [3] | 13, 17 | 802,811 | 4, each pseudo-Spilman with 1 member | 100,000 each |
| 5 | [4, 3] | 13, 17, 26 | 1,605,374 | 5, each pseudo-Spilman with 1 member | 100,000 (2); 200,383 (3) |
| 8 | [4, 3] | 13, 17, 26 | 1,605,374 | 8, each pseudo-Spilman with 1 member | 100,000 each |
| 16 | [4, 3] | 13, 17, 26 | 3,211,510 | 16, each pseudo-Spilman with 1 member | 100,000 each |

In every row every interior node was fixed, every transaction was version 3 and paid exactly the rate for its size (the import's own audit, `factory_check_tree_fees`, agrees), and the layer step and states (144 and 4, or 1 and 2) left every txid unchanged. Draft 1's T1 shape (level arity [4]) at 3 and 4 members, and review 3's suggestion [4, 3] at 3 members, each built **one N-way leaf holding every member** under the first import (at `50f7fa13` they would build one-member leaves; section 4.1). `tools/spec-vectors.py` applies the same rules and reproduces the funding amounts.

### 4.2a The minimum spare: spare rule 1 (B0-3, 2026-12-12)

Built on tentative owner decisions (OD-16, 2026-12-07); **OD-16 decided by the owner on 2026-12-13: (b)** ("OD-16 decided" below). Not itself reviewed. SAFE lane. Decisions D-b03spec-1 to 7 are listed under "Changes, 2026-12-12" at the top of this document. What the spare is, why it matters and who pays on every path: `docs/design-2026-12/SPARE-LIQUIDITY.md`.

**Why.** In a one-member leaf with no sales, the spare can never be sold: it is host capital locked for the factory's life, and its only effect is a larger member payout at E (open point 9; `exit.md` 3.1). The designer's stock exists to be sold as inbound liquidity (1242/1:173, :929) and to feed the poison of a replaced state (1242/1:236-237). Neither applies here: K = 1 has nothing to share (1242/1:452, "If there is only one client, such a construction is pointless"), and no state is ever replaced (`safety-rule.md` 4.2). Rule 0 makes the spare as large as the channel, so it roughly doubles the host's coins per member.

**Which rule a tree uses.** A design-2 proposal names its spare rule in `round_propose` record 52 `spare_rule` (`messages.md` 7.2):

| Tree | Spare rule | Record 52 |
|---|---|---|
| Every new design-2 proposal | 1 (this section) | Present, value 1. Absent or any other value: refused, reason 9 |
| An INTERIM proposal (Slices 1 to 1.5) | 0 (4.2, the import's half split) | Absent. Present: refused, reason 9 |
| A design-2 factory saved before rule 1 | 0 | Absent in the saved proposal. Every later rebuild (a restart, the zero-balance gate's re-run, the exit engine, the tower's blobs, a restored copy) reads the rule from the saved, signed proposal, never from the software's default |

[MILESTONE-ONLY] MT-55, Spare rule 0 kept for saved design-2 factories. Here: design-2 factories saved before rule 1 keep the half split, and the rebuild and checks of rule 0 stay in the code for them. Real 1.0: spare rule 1 only for design-2 trees; the rule-0 design-2 path is removed once no factory saved under it is live (rule 0 stays only as long as INTERIM trees, MT-07). Designed: `spec/terms.md` 4.2.

**B0-3 gate condition (fix round 1; D-b03spec-8).** Rule 1 makes the host's stake against abandoning a member about 799 sat (D-b03spec-5). A coinless member whose path the host leaves at the leaf kickoff (D2-5) cannot confirm its two-key leaf transaction above the anchor-only rate (verifyscope M2). So, until the M2 fix is built — #215's kickoff payout, adopted by the owner on 2026-12-12 (OD-1 (a)) and landed as spec (`exit.md` 3.1, `safety-rule.md` C8), not yet built; it pays a coinless member at least its capacity at E without a wallet coin (101,056 in T1-4, `exit.md` 3.1) — **no rule-1 factory holds a member balance**. Rule-1 trees may be built, signed, funded and exited at zero balance (regtest and signet, tests 21 to 29), and the host's capital saving is real there, but the zero-balance gate (`safety-rule.md` 12) MUST refuse every credit in a factory whose saved proposal names rule 1 unless the member holds that payout for its leaf, fully signed, in `payouts_held`. The gate reads the rule from the saved proposal (record 52) and the payout from the held set, never from a software flag. It fails closed. This condition is part of balance gate B0-3: B0-3 is closed only when the M2 fix and rule 1 are both built and the owner has chosen among D-b03spec-1's options (OD-16). (2026-12-13: #215 landed, so the fallback, rule 1 at zero balance until the owner picks (d') or keeps rule 0, applies only if OD-1 is reopened. Landing the spec does not lift the gate: the member must hold the kickoff payout, which only its code signs. The owner chose among D-b03spec-1's options on 2026-12-13: OD-16 (b), below; so B0-3 closes when rule 1 and #215 are both built. 2026-12-17: both are built; the gate in code (`core/node/zbgate.c`) asks for the held kickoff payout of every design-2 factory, whatever its rule, which is stricter than this condition.)

**The rule.** For a design-2 tree of spare rule 1, with R = `tree_feerate` (term 32) in sat/kvB, P(R) the payout reserve of 4.4, and fee(x) = ⌈R × vsize(x) / 1000⌉ as in 4.2:

```
c         = channel_sat + P(R)                          every member's capacity input (4.4)
S_min(R)  = P(R) + 546 = ⌈R × 125 / 1000⌉ + 240 + 546   the minimum spare
leaf transaction outputs, exactly:   channel c,  spare S_min(R),  anchor 240
R1(leaf)                 = c + S_min(R) + fee(leaf kickoff) + fee(leaf transaction) + 2 × 240
R1(node with k children) = Σ R1(child) + fee(node) + 240
output j of a fixed node = R1(child j), exactly         (no equal split, no remainder)
funding_amount           = R1(root)
```

The split rule, the shapes, D, the fees, the anchors, the scripts and every transaction's form are those of 4.2 and `exit.md` 3.1; only the amounts change. R1(node) assumes every interior node is fixed (kickoff only), which C8 already requires (`fixed_levels` = D); the import adds a state transaction's cost for a node that is not (fix round 1, revspa L-6). At 0.1 sat/vB: P = 253, S_min = 799, c = `channel_sat` + 253.

- **Why S_min = P(R) + 546.** The spare's payout (`exit.md` 3.1) is a one-member payout: it pays the spare less its own fee (124 vbytes with a 64-byte signature) and the 240-sat anchor, and exists only when that is at least 546 (#508). P(R) counts 125 vbytes, so the payout pays at least 546 at every rate: exactly 546 at 0.1 sat/vB (799 − 13 − 240). So every leaf keeps its spare payout, the designer's payout on every L output (1242/1:615). The payout set, the payout count of B0-2 and C_E (which leaves out the spare, `exit.md` 5.10) are the same as under rule 0.
- **Why bottom-up.** Rule 0 splits each node's coins equally between its children, so the leaves of a smaller subtree get more (open point 6; T1 at 3 members: member 1's channel output 200,889). With a fixed minimum spare that excess would have to go to the channel (unequal channels) or to the spare (no longer minimal). Rule 1 sizes every output at exactly what its subtree needs, so no excess exists. Every leaf is then identical and computable from the terms alone. This is SuperScalar's capacity mode (#495, in the import since `50f7fa13`): `factory_set_member_capacities` with every capacity c, `factory_set_leaf_stock(S_min)`, and `factory_capacity_funding_amount` = R1(root) [C at `50f7fa13`: `src/factory.c` `capacity_subtree_input`, `leaf_output_amounts`, `child_budgets_for`; `factory_build_tree` refuses a funding output that differs from the root's need].
- **Channels.** Every channel output is exactly c. A member whose own minimum channel is above `channel_sat` does not fit the lobby (9, compared exactly under rule 1).
- **Bounds** (fix round 1). Under rule 1 a reader refuses on receipt (7, step 5) terms whose c = `channel_sat` + P(R) exceeds 2,100,000,000,000,000 (the import's capacity bound, `factory_set_member_capacities`) or whose R1(root) at `target` members does; no such tree can be built or funded. The capacity of decision 5 and `exit.md` CH-14 is c − P(R) = `channel_sat` for every member.
- **The import's minimum** (4.2) never binds under rule 1 (it does bind under the solo tree, 4.2b). Every count from 3 to 16 under T1's shapes, at `channel_sat` 546 and rates 100 to 100,000, funds above it (`tools/spec-vectors.py` section AS). Under rule 0, `channel_sat` must be at least 638 or 685.

**How the member verifies it, byte for byte** (`safety-rule.md` C8; any failure is reason 9 unless named, before any nonce is sent):

1. Record 52 is 1 (the table above).
2. From the frozen terms, the member count and the proposal alone, it computes c, S_min(R), R1 of every node, and the expected amount of every output. Record 14 and the funding output of record 18 must both equal R1(root).
3. It rebuilds the tree with Gazpacho's builder (`core/tree`, design-2 profile, rule 1). It also builds it with the import in capacity mode, given the capacities c and the stock S_min, and compares the two with `gz_tree_import_compare`, which applies design 2's nSequence and outpoint patches as today. The two must agree byte for byte, and every transaction it signs is its own rebuild (C1).
4. On the bytes it signs, independently of both builders: every leaf transaction pays exactly c to output 0, exactly S_min(R) to output 1 and 240 to the anchor; every fixed node's output j is exactly R1(child j); each input equals its outputs plus its fee and anchor.
5. The payouts are rebuilt as before (`exit.md` 3.3), and the spare's payout must exist: exactly S_min(R) − fee(1) − 240 to the member's payout script (546 at 0.1 sat/vB). A missing spare payout is reason 1 (the payouts are missing), as `safety-rule.md` C8's payouts row says; a wrong amount is reason 9.

A host that moves even one satoshi between a channel and a spare, between two children, or into the funding is refused by every member. A member's tree has one valid encoding under its rule, so step 4 catches a builder that both rebuilds agree on wrongly.

**What it costs the host.** Rule 0 locks 2c per leaf plus fees, and more under smaller subtrees. Rule 1 locks c + S_min(R) per leaf plus fees and nothing else. Per leaf that saves `channel_sat` − 546 before the interior levels. T1 (`channel_sat` 100,000) at 100 sat/kvB, with the payout reserve (`tools/spec-vectors.py` section AS):

| Members | Rule 0 funding | Rule 1 funding | The host locks less by |
|---|---|---|---|
| 3 | 804,835 | 305,200 | 499,635 (62%) |
| 4 | 804,835 | 407,019 | 397,816 (49%) |
| 5 | 1,609,422 | 508,333 | 1,101,089 (68%) |
| 8 | 1,609,422 | 813,790 | 795,632 (49%) |
| 16 | 3,219,606 | 1,628,342 | 1,591,264 (49%) |

At 1 and 10 sat/vB, S_min is 911 and 2,036 sat. The saving at 4, 8 and 16 members is the same at every rate (397,816 sat at 4), because c − S_min(R) = `channel_sat` − 546 whatever R is. The host's capital is held for the same time (E's placement is unchanged, D-b03spec-6). What the host gives up is its stake against abandonment, at E and in every partial publication (D-b03spec-5).

**The options, restated under rule 1 with #215 in force** (2026-12-13, k1fees M2; `tools/spec-vectors.py` section AS, "OD-16" and "D2-5 net of fees"). T1-4 at R = 0.1 sat/vB, a member whose balance equals its largest allowed balance, the host stopping at G3 (D2-5, the leaf kickoff published) or at G4 (its leaf transaction confirmed, no commitment), with no pin:

| Option (D-b03spec-1) | Leaf spare | T1-4 funding | Receiving room | Member nets, G3 / G4, at 10 sat/vB | Member nets at G4, 50 sat/vB | Wallet coin needed | The host's stake against abandoning it, beyond the capacity |
|---|---|---|---|---|---|---|---|
| Rule 0 (saved factories only, MT-55) | 100,253 | 804,835 | 100,000 | 198,173 / 195,326 | far above b | no | about 100,253 |
| **(b) decided** | 799 | 407,019 | 100,000 | 98,719 / 97,663 | 88,263 | no | 1,056 at G3, 0 at G4, 1,688 at G0 (what that state pays above the capacity) |
| (d) dropped | 5,899 | 427,419 | 100,000 | above b | not computed (dropped) | no | 5,899 |
| (d') dropped | 8,236 | 436,767 | 100,000 | above b | not computed (dropped) | no | 8,236 |
| **(e) as the member's opt-in**, `host_reserve` 2,337 at a 10 sat/vB `join` rate | 799 | 407,019 | **97,663** | at least 97,663, its largest balance, in each state of its own leaf | 88,263 (9,400 below its largest balance) | no | at least 2,337 (the reserve) in every state; plus the state's surplus (1,056 at G3, 0 at G4) |

Before #215 the same table read (b) 94,900 with a wallet coin of 5,100, (d) 98,209, (d') 100,546, (e) 94,900 with a 5,100 reserve; those figures assumed the member must confirm its two-key leaf transaction at E and are withdrawn for rule-1 trees. (d) and (d') existed to pay that leaf transaction and the spare payout's separate child; the kickoff payout pays neither, so both are dropped.

**OD-16 decided (owner, 2026-12-13): (b).** What the owner decided, in a one-member (K = 1) leaf:
- **No host reserve by default.** The leaf keeps only S_min(R) = P(R) + 546 (799 sat at 0.1 sat/vB), which pays the end-date payout's fee and stays above dust.
- **The member's exit cost is shown before joining.**
- **An optional member join setting requires a host reserve**, 2,337 sat at the 10 sat/vB planning rate (the k1fees figure for T1-4).
- The gate condition above holds under (b) unchanged.

**Specified here, not decided by the owner** (fix round 1 of #249; decisions D-sparedoc-3 to D-sparedoc-6 and D-sparedoc-10 to D-sparedoc-12, builder choices pending review): the per-leaf sizing C_leaf and the whole-factory figure C_factory, the declaration in `join` record 10 and its refusal before signing, record 34 as the channel's carrier, the bound ⌊`channel_sat` / 2⌋, the host's duty to accept within it, and the scope. They are written so that the owner's figure, 2,337 sat at 10 sat/vB, holds at every member count.

The opt-in reserve's K = 1 sizing is a first-milestone measure, registered as MT-64 (`docs/MILESTONE-TEMPORARY.md`; marked in `docs/design-2026-12/SPARE-LIQUIDITY.md` 8): K > 1 leaves use coverage instead.

**The opt-in host reserve** (OD-16 (b), 2026-12-13; fix round 1 of #249, 2026-12-13; it answers `docs/design-2026-12/DESIGN-2-BUILD.md` D2B-21 and owner question 6, and `channel.md` CN-D18).

- **Name.** The member condition `require_host_reserve` (section 9): off (the default) or on. It is stored on the member's device. Its result, `host_reserve`, is sent to the host in `join` (below), so the opt-in is visible to the host before signing (D-sparedoc-11).
- **Scope.** The setting applies only to lobbies whose factories are design-2 trees of spare rule 1 with #215's kickoff payout (every new design-2 lobby). With the setting on, any other lobby does not fit. A channel opened before this rule keeps its saved record 34 (0); nothing already opened is changed.
- **Two figures, at a rate r in sat/kvB** (`tools/spec-vectors.py` section AS, "OD-16 per leaf / per factory"). A stall state is each point at which the host can stop publishing the member's path at E: nothing published (the member sends the distribution transaction), each published tree level (it sends the payout of the next output on its path; below the leaf kickoff, #215's kickoff payout), and the leaf transaction without a commitment (it sends the channel payout). For a state s, V_s is the size of what the member sends and pay_s what that pays it, and

  ```
  bump_s(r)    = 0 if the anchor-only child alone reaches r (⌈R × V_s / 1000⌉ + 240 ≥ r × (V_s + 65) / 1000),
                 else max(0, ⌈r × (V_s + 111) / 1000⌉ − ⌈R × V_s / 1000⌉)
  short_s(r)   = max(0, bump_s(r) − (pay_s − channel_sat))
  C_leaf(r)    = max of short_s(r) over the states whose transaction pays this member alone
               = bump of the channel payout (124 vB, no surplus) = max(0, ⌈r × 235 / 1000⌉ − ⌈R × 124 / 1000⌉),
                 or 0 below the anchor-only rate
  C_factory(r) = max of short_s(r) over every state, a shared state counted as if this member bumped it alone
  ```

  **The reserve is per leaf: `host_reserve` = C_leaf(r_join).** The states of the member's own leaf (the one-member payout into its leaf kickoff, the kickoff payout, the channel payout) are each a 124-vB one-member payout that only this member is paid by, so C_leaf does not depend on the member count, the member's depth or its position. **C_factory is per factory and is shown, not reserved**: a shared state (the distribution transaction, the payout of an output above several members) pays every member under it more than its capacity and can be bumped by any of them, and its size grows with the members it pays (the distribution transaction is 81 + 43·n vB). Counting a shared state by each member's share (its bump divided by the members it pays) adds nothing to C_leaf at any of the figures below (D-sparedoc-10).

  | Members (shape) | C_leaf at 1 / 10 / 50 sat/vB | C_factory at 1 / 10 / 50 sat/vB |
  |---|---|---|
  | 4 (T1, [3]) | 0 / **2,337** / 11,737 | 0 / 2,337 / 16,486 |
  | 23 ([4, 3], the first milestone's cap) | 0 / **2,337** / 11,737 | 0 / 9,933 / 57,173 |
  | 64 ([4, 4, 3]) | 0 / **2,337** / 11,737 | 893 / 27,389 / 145,149 |

  (`channel_sat` 100,000, R = 0.1 sat/vB; shapes beyond T1's table, [4, 3] at 23 and [4, 4, 3] at 64, are used for illustration. C_factory is the largest over every member position.)
- **The cap.** `host_reserve` MUST be at most ⌊`channel_sat` / 2⌋. C_leaf passes it, with `channel_sat` 100,000 and R = 0.1 sat/vB, only above 212,821 sat/kvB (about 213 sat/vB) [AS]. A member whose C_leaf at its planning rate exceeds the cap, with the setting on, finds the lobby **does not fit** (section 9), sends no `join`, and is told "the host reserve you require would take more than half your receiving room at your planning rate". C_factory has no cap and decides no fit; with `max_exit_cost` set, `max(C_E, C_leave)` is compared as before (`exit.md` 5.10).
- **The rate, fixed at join.** r_join is the member's `planning_feerate` when it sends `join`. The wallet computes `host_reserve` then, saves it with the seat before sending `join`, and never recomputes it for that seat: a later change to `planning_feerate` or to the setting applies to later joins only. Because C_leaf depends on nothing the proposal adds, the value at channel open is the value at join (revsda M1).
- **Declared before signing.** With the setting on, the member's `join` carries record 10, `host_reserve` (`u64`, even; `messages.md` 6.3). The host (reader) MUST refuse a `join` whose record 10 is above ⌊`channel_sat` / 2⌋: seat state 7 with `lobby_status` reason **20** ("the declared host reserve is above half the channel", `messages.md` 7.9), before any seat is created, so nothing is ever signed with that member. Within the cap the host MUST accept the `join` on that ground, MUST save the value with the seat, MUST NOT refuse, remove or deprioritise the seat for it, and MUST route by it. A host built before this rule refuses record 10 as an unknown even record, so an opted-in member never enters such a lobby (fail closed, nothing signed). Without the setting, record 10 is absent and `host_reserve` is 0.
- **Carried into the channel.** At channel open (`channel.md` 8.1 and 8.2) the member's `accept_channel` record 34, `channel_reserve_satoshis`, MUST equal the seat's record 10 (0 when absent). It is fixed for the channel's life. Because `accept_channel` is sent only after every member's partial signatures (`channel.md` 8.1), **the host never aborts on record 34**: an abort there would leave every member's round Unfinished and spend a funding outpoint (`messages.md` 7.9). A record 34 that differs from the record 10 the host holds is saved by the host as a record that they differ, and the host routes by the larger of the two. It is not proof of a fault: the host does not echo record 10 (D-hostres-8), so a member whose newer `join` the host did not take can differ honestly, and the host MUST NOT blame, remove or refuse a member on it (rev450a L2); the member's own L2a, with its own value, is what binds its receiving room.
- **The member's check.** The member (reader) MUST NOT accept an update that leaves its balance plus its pending payments, incoming and (D-hostres-1, 2026-12-29) its own outgoing ones not yet fulfilled, above `channel_sat` − `host_reserve`: `channel.md` 7.3 check L2a, "refuse at commit; at release as L2". Its wallet shows the receiving room as `channel_sat` − `host_reserve`. (L2a is already in the channel engine, with 0 meaning no reserve; the engine's default MUST stay 0.)
- **What it guarantees** [AS]. At r_join and absent a pin (the pin's figure is shown beside it: 11,337 for a stranger's P2A pin, 11,680 for the host's at G3, at 10 sat/vB), the member is paid at least its largest allowed balance in every state of its own leaf, without a wallet coin. In a shared state the payout's surplus above the capacity pays part of the bump; if the member alone bumps a shared state it may pay up to C_factory, which it was shown at join. Above r_join the shortfall is smaller by `host_reserve`. It costs the member `host_reserve` of receiving room and nothing else; it costs the host no funding.
- **The room is an upper bound** (2026-12-31; `[UNCLEAR] D-rev450c-2`, D-fix450m-6). An honest host also keeps the floor of `channel.md` 7.1 on every commitment still to come (rule 39), and stops at the tighter of the two: at 2,337 sat and R = 0.1 sat/vB some satoshis before `channel_sat` − `host_reserve`, at a raised rate more. What it does not offer it fails back; the member loses nothing, and the host's side never holds less than the reserve. Invoices and the join screen show `channel_sat` − `host_reserve`.
- **Fees and the reserve** (2026-12-31; `[UNCLEAR] D-fix456-4`, the owner's; D-fix450m-3). Above R, an honest host sets no commitment fee rate, and offers no payment at one, that would leave its own output, after every fee, below `host_reserve` (`channel.md` 7.1); of a record 34 above ⌊`channel_sat` / 2⌋ only that half counts here, so no member can hold the host's fee rate at R for the channel's life (`[OPTIONS]` D-rev450d-1, 2027-01-01). At R itself L2a's line stands alone: the commitment's fee at R and its anchor come out of the host's side. The member does not fail its channel over a rate that spends the reserve: it cannot tell a crossing from a fault (D-feefail-4). Whether fees may spend the reserve is not decided here.
- **The solo tree** (4.2b; 2026-12-31; D-fix450m-4). The reserve is carried, not refused: a `join` cannot know which tree the proposal will build, and the payout it stands for is the member's channel payout in either. The amount stays C_leaf (D-solospec-6, open with the owner), so it covers that payout and not the shared levels. The solo channel's L2a, its saved field and the comparison at a start are the leaf pair's.
- **Compared at a start** (2026-12-31; D-fix450m-5). The saved reserve is one of the channel's terms. While the node holds the round, a start compares it with record 10 of the seat that signed it, on both sides; another value and the channel is not set up (`d2-open.md` 8). A member's seat given up with its key epoch has no `join` left, and the saved value stands.
- **Privacy** (D-sparedoc-11). A non-zero record 10 tells the host that this member opted in. The host's duty not to treat the seat differently binds within the lobby; nothing stops a host from declining such members in later lobbies. This is recorded, not prevented.
- **The display** (`exit.md` 5.10; `local-api.md` `exit_cost`, owed). Before the person joins a lobby, the wallet MUST show, at its `planning_feerate`: C_leaf with the worst pin's figure; C_factory at the lobby's `target`, the largest over every member position the terms' shape table allows, labelled "if you alone push the shared levels"; `C_leave` with the commitment (section 9); the receiving room without a reserve (`channel_sat`) and with one (`channel_sat` − C_leaf); and the sentence "If the host does its duty (moves you, or closes your channel itself before the end date), this costs you nothing." With the setting on it shows the reserve that `join` will declare. In T1-4 at 10 sat/vB: C_leaf 2,337 (worst pin 11,680), C_factory 2,337, `C_leave` 15,306, receiving room 100,000 and 97,663; in a 23-member lobby the same, except C_factory 9,933.

The spare at its minimum in every first-milestone leaf is registered as MT-63 (marked in `docs/design-2026-12/SPARE-LIQUIDITY.md` 4): shared leaves (K > 1) carry a stock for sale.

**The host's sweep of a spare** (fix round 1; D-b03spec-11). A rule-1 spare is small. The host's engine MUST leave a spare out of a sweep when its value is below its input's marginal cost at the sweep's rate (about 84 vB for the CSV script-path input: 799 sat stops paying above about 9.5 sat/vB). The spare is then left to the member's spare payout at E. This is the host's money only.

**Software that predates rule 1** (fix round 1; D-b03spec-10). A saved rule-1 factory needs software that supports rule 1. An older build refuses record 52 as an unknown even record, so a backup restored into it cannot load that factory or run its exit engine; it fails closed and moves no money. The member's `tree_profile` record (`journal.md`) carries builder version 2 for a rule-1 factory, so that later software can name the cause for any later rule.

**Later purposes** (fix round 1). Record 52 appears only in a creation proposal (purpose 1). A later round on a held factory (purposes 2, 3 and 4) carries none and inherits the saved factory's rule. A rotation (purpose 5) creates a new factory and carries its own record 52 when it is specified.

**Old saved factories are unaffected.** Nothing already signed is rebuilt under rule 1, re-signed or moved. A design-2 factory saved before rule 1 has no record 52 in its saved proposal. It keeps rule 0's amounts and checks (channel output at least c, spare at least 546, 4.4), and its txids, payouts and bundle do not change. The journal's `tree_profile` record (`journal.md`) still names the builder pin under which its bytes were compared. The exact-amount check of step 4 applies only to rule-1 trees.

### 4.2b The solo tree (every new design-2 factory; owner question 1, 2026-12-17)

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. Not itself reviewed. Why, the designer's sources and the code plan: `docs/design-2026-12/SOLO-TREE.md`.

**Which tree a proposal builds.** A new design-2 creation proposal carries `round_propose` record 54 `leaf_form` = 1 and no record 52 (`messages.md` 7.2). It builds the solo tree below. Record 56 `slot_kinds` absent means every member is solo; in this stage its presence is refused (reason 9), even with every entry 0, so that an all-solo tree has one encoding (MT-79 below). How saved trees of other kinds are told apart, and why a mismatch fails closed: `SOLO-TREE.md` 2.

[MILESTONE-ONLY] MT-79, Solo slots only; `slot_kinds` refused. Here: record 56 present is refused, so every member of a new design-2 factory is solo. Real 1.0: shared slots (#297) of two members, a group's channels and its stock as siblings on one last tree transaction, beside solo ones, with sales; slot layouts the import cannot check are refused unless the owner accepts vectors (E2). Designed: `docs/design-2026-12/SOLO-TREE.md` 3.

**The shape.** The split rule of 4.2 is unchanged, with one difference: where it meets a node of **one member under the leaf kind 3**, that member is not a leaf pair but **a channel output of the parent node**. So every last tree transaction pays its members' channels directly, in member order, with the P2A last. D, the depth of the deepest channel, is computed as 4.2's D and is still record 36's `fixed_levels`; every interior node is fixed. A member at depth d has d tree transactions on its path (the root at depth 0 to its last node at depth d − 1). There is no leaf kickoff, no leaf transaction, no spare and no spare payout. The shape check of 4.3 is unchanged.

**The amounts.** With R = `tree_feerate` (term 32), P(R) of 4.4 and fee(k) = ⌈R × (81 + 43·k) / 1000⌉:

```
c                       = channel_sat + P(R)                     every channel output, exactly
R_S(channel)            = c
R_S(node with k outputs) = Σ R_S(child) + fee(k) + 240            each output exactly its child's R_S
funding_amount          = R_S(root)
```

T1 at 100 sat/kvB (P = 253, c = 100,253): 301,273 at 3 members, **401,783 at 4**, 501,788 at 5, 803,318 at 8, 1,607,398 at 16; with the illustration shapes of `docs/notes/solo-leaf.md`, 2,310,968 at 23 ([4, 3]) and 6,429,858 at 64 ([4, 4, 3], 53 tree transactions) [SOLO-A]. Against spare rule 1 (407,019 at T1-4) the host locks 1,309 sat less per member at this rate.

- Every channel output is exactly c, whatever the member's position; a member whose own minimum channel is above `channel_sat` does not fit (9, compared exactly).
- The capacity of decision 5 and `exit.md` CH-14 is c − P(R) = `channel_sat`.
- `round_propose` record 32 (`lstock_delay`) MUST be 144 and record 34 (`lstock_hashes`) empty: the tree has no spare, and the import's prefix build (below) needs a value for the leaf states it then drops (D-solospec-5). Any other value is refused (reason 9).

**How the member verifies it** (`safety-rule.md` 3a; any failure is reason 9 unless named, before any nonce):

1. Record 54 is 1, record 52 absent, record 56 absent.
2. From the frozen terms, the member count and the proposal alone it computes c, R_S of every node and every output's amount. Record 14 and the funding output of record 18 both equal R_S(root).
3. It builds the tree with Gazpacho's builder, and **the import's prefix build** (`signing-round.md` 13a): the import in capacity mode with every member capacity c′ = c − 546 − fee(1) − fee(2) − 480 and leaf stock 546, then the leaf pairs cut with exact assertions, then today's nSequence and outpoint patches and the byte compare. The two must agree byte for byte; every transaction it signs is its own rebuild (C1). At T1 c′ = 99,197.
4. On the bytes it signs, independently of both builders: every channel output is exactly c with CN-2's script; every output into a node is exactly that node's R_S; every input equals its outputs plus its fee and anchor.
5. The payouts are rebuilt as `exit.md` 3.1a says.

**The receipt floor (refused on receipt, section 7 step 5; D-solospec-2).** The prefix build in step 3 runs the import, which refuses a funding amount below its own minimum, 2 × (2n − 1) × (fee(1) + 240) + 1,092 × n for n members (4.2), sized for leaf pairs. The solo tree funds about 1,300 sat less per member, so this minimum binds before any other bound, and 4.2a's "the import's minimum never binds" does **not** hold for the solo tree. A reader that signs solo trees MUST refuse, on receipt, terms for which any of these fails for **every** member count n from 3 to min(`target`, 230), each subtraction checked for underflow (an underflow is a failure):

```
c  = channel_sat + P(R)                   ≤ 2,100,000,000,000,000
c′ = c − 546 − fee(1) − fee(2) − 480      ≥ 546                   (the import's capacity bound)
R_S(root at n)                            ≥ 2 × (2n − 1) × (fee(1) + 240) + 1,092 × n
R_S(root at n)                            ≤ 2,100,000,000,000,000
```

It never falls back to skipping the import. Otherwise a factory would fail only at signing, after `join`. The lowest `channel_sat` accepted, each also refused one sat below (E1's measurements, reproduced by SOLO-F):

| Members, shape | 0.1 sat/vB | 1 sat/vB | 10 sat/vB |
|---|---|---|---|
| 2, [3] (illustration; terms allow 3 and up) | 1,470 | 1,616 | 3,087 |
| 4, [3] | 1,532 | 1,696 | 3,350 |
| 23, [4, 3] | 1,606 | 1,794 | 3,696 |
| 64, [4, 4, 3] | 1,630 | 1,828 | 3,827 |

Vectors [SOLO-F]: T1's shape table with `target` 4: `channel_sat` 1,531 refused and 1,532 accepted at 100 sat/kvB; 3,349 refused and 3,350 accepted at 10,000; [4, 4, 3] at 64 members: 1,629 refused, 1,630 accepted; `channel_sat` 100,000 at 1,000,000 sat/kvB refused; at `channel_sat` 100,000 the highest rate accepted is 535,983 sat/kvB at 4 members and 442,991 at 64. **Acceptance is not monotone in the rate** (the ceilings in fee(·)): 535,976 is refused at 4 members and 442,984 at 64, below those tops. So the check is evaluated exactly at the terms' rate, never interpolated, searched or cached across rates (revssa L1). T1 itself (100,000 at 100) is accepted at every count to 16.

**R stays a term** (2026-12-17; job claimsafe studies prepaid fees above 0.1 sat/vB; #310 may raise it and add tower duties, which this section leaves room for and does not adopt). Every amount above is a formula in R; the figures named T1's are at R = 100 sat/kvB. With R move: P(R) and c, every fee(k), R_S and the funding, the distribution's and payouts' amounts, the receipt floor and the highest accepted rate, and every exit cost of `exit.md` 5.10a and 6.4a. The anchor (240), dust (546), the vsizes, the item counts and the dates do not. Vectors [SOLO-RT]: T1-4 at R = 1,000 sat/kvB: c 100,365, funding 402,681, tree payout 100,365, channel payout 100,001; at R = 10,000: c 101,490, funding 411,690, tree payout 101,490, channel payout 100,010.

**Old trees.** Spare rules 0 and 1 (4.2, 4.2a) and their leaf pairs stay for INTERIM factories and for design-2 factories saved under them; their saved proposals carry no record 54, and every rebuild reads the rule from them (MT-78 below). Nothing already signed is rebuilt under 4.2b.

[MILESTONE-ONLY] MT-78, Leaf-pair design-2 trees kept for saved factories. Here: design-2 factories saved under spare rule 0 or 1 keep their leaf kickoff, leaf transaction, spare, kickoff payout and spare payout, and the builder, checks, exit and signer code for them stay. Real 1.0: the solo tree (and its shared slots) only for design-2 factories; the leaf-pair design-2 code is removed once no factory saved under rule 0 or 1 is live (INTERIM's own leaf pairs go with MT-07). Designed: `spec/terms.md` 4.2b; `docs/design-2026-12/SOLO-TREE.md` 6.

### 4.3 What a reader checks

On receipt of the outer record (section 7, step 5), for every entry and every n from the previous entry's `max_members` + 1 (or 3, for the first entry) to its own `max_members`: the split rule never meets a node at an interior depth with m ≤ a. So every leaf comes from the leaf kind, with one member. A shape that fails for any n in its range is refused before the member joins. That is at most 1,000 small simulations per record.

The member's app still builds the real tree at signing and checks every leaf (`safety-rule.md` C8): this section lets it refuse a bad lobby early; C8 is what protects.

### 4.4 Who pays the tree fee

**The host pays every pre-signed fee and anchor.** The tree's fees and anchors are inside the funding amount, which is the host's own coins: under section 4.2's rule R(root) grows with the fee while every channel stays at least `channel_sat`, and at the re-import of #46 the builder sizes the tree bottom-up so that each node's input is its outputs plus its own fee and anchor (`exit.md` 5.9). No member output is reduced by any tree fee, at any rate. A term naming the payer (`tree_fee_payer`) is therefore not added: it would have one valid value.

**The rate.** Term 32, `tree_feerate`, is the host's choice, from 100 (0.1 sat/vB, Bitcoin Core's relay floor from 29.1) to 1,000,000. At or above a server's floor, a tree transaction is accepted alone, without a fee package (`exit.md` 5.9).

**The exit-fee rate R** (S3, 2026-12-08; owner, register row 193: R is a lobby term with a default, and a member may require a floor). Term 32 is called **the exit-fee rate R** in prose. It binds every pre-signed transaction of the factory: the tree transactions, the payouts and the distribution transaction (each pays ⌈R × its own signed size / 1000⌉, `safety-rule.md` C8), and, through `channel.md` CN-15 (`commit_feerate` ≥ R), every host commitment. Default 100 sat/kvB (0.1 sat/vB). **One pre-signed rate per transaction, no ladders** (owner decision 3, 2026-12-03): no transaction is signed at several rates. Above R, whoever wants a transaction confirmed pays by a child: the host before E, the payee from E (`exit.md` 5.1, 5.10). A member may require a floor on R and a ceiling on its worst-case exit cost (section 9).

**The payout reserve (design 2).** Each payout pays its own fee at the tree rate and a 240-sat anchor from the output it spends. For a rate r in sat/kvB:

```
P(r) = ⌈ r × 125 / 1000 ⌉ + 240        (125: a one-member payout, vbytes, with room for a 65-byte signature;
                                         124 with a 64-byte one; exact size owed by #508)
channel output         ≥ max(channel_sat, the member's own minimum) + P(r)
spare-liquidity output ≥ 546                              (spare rule 0)
channel output = channel_sat + P(r); spare = P(r) + 546     (spare rule 1, every new design-2 tree: exactly, 4.2a)
```

The writer (the host) MUST build every leaf so, passing `channel_sat` + P(r) to the builder as every member's capacity (section 4.2's design-2 R(leaf)); the reader (the member) MUST refuse a tree that does not satisfy the lines of its spare rule (`safety-rule.md` C8; rule 1's exact amounts are checked as 4.2a says). Only after that check is the member's **capacity**, for decision 5 and `exit.md` CH-14, defined as the channel output less P(r). The tree payouts and the distribution transaction pay each member at least its own channel output, by #508's split, which the reader rebuilds and compares byte for byte (`exit.md` 3.3). Because the writer passes the same capacity for every member, the channel outputs are equal under rule 1 (exactly c, 4.2a); under rule 0 the equal split of 4.2 gives the leaves of smaller subtrees larger ones. 1.0.0 has no record for unequal capacities. The spare-liquidity output has a payout only when it covers the payout's fee and anchor and 546 sat per member (#508); that payout is not bound to the capacity. P(r) assumes a key-path input, one P2TR member output and one P2A; a member-named payout script (`exit.md` open point 5) MUST be at most 34 bytes.

**After 1.0.0.** A fee ladder, several pre-signed copies at rising rates, is not part of 1.0.0.

**Rationale.** The fee is already the host's; this section only says so, sets the floor, and closes the one gap, the channel payout, where a fee would otherwise come out of the member's capacity. P(r) is in T1 253 sat at 0.1 sat/vB, 365 at 1 and 1,490 at 10. Term 32's floor of 100 sat/kvB rules out a later zero-fee tree with ephemeral anchors without a new term version; and servers on Bitcoin Core 28.x and 29.0 still need a package at 0.1 sat/vB (`exit.md` 5.9).

### 4.5 The end height under design 2

Under design 2 (`exit.md` 4.4) the proposal's end height E is placed so that the host can force every silent member out after the wind-down and still sweep each forced member's spare liquidity before any payout is valid:

```
E − E_wd ≥ (B − 1) + S_spare + (D + 3) × A + M_host          E_wd: funding confirmation + lifetime + wind-down;
                                                              S_spare: the proposal's spare-liquidity delay
```

With the signet constants (B 3, A 6, M_host 8) and S_spare = 144 that is 178, 184 and 190 blocks at D = 1, 2, 3 (the + 3 counts the spare sweep's own allowance). **Decision taken 2026-11-17, pending the owner's confirmation** (`exit.md` 4.4, open point 22). The host checks it (H6), taking E_wd as tip + F + lifetime + wind-down at proposal time and again at funding with the real confirmation height. A member does not refuse a proposal for it; it checks only `messages.md` record 24's design-2 bounds: the lower bound, and an upper bound from the frozen `lifetime_blocks` and `winddown_blocks` with its funding deadline F and this placement at its own constants (review of #138). The INTERIM slices (1, 1.5, 2) keep T1's E = tip + lifetime + wind-down.

### 4.6 Payment limits (Slice 2; SL2-A5f, 2026-12-08)

Register row 171: "host terms with ranges, checked against the member's conditions", so that a member can bound the host's channel behaviour before signing. Built on tentative owner decisions (2026-12-07).

- **What they bind.** The host (writer) MUST NOT forward a payment, to or from a member, whose amount is below `payment_min_sat` or above `payment_max_sat`. The amount is `amt_out`, what the payee receives, compared in msat with 1000 × the term; the host's fee is not counted (`payment.md` PM-4, PM-10; fix round 1). It also MUST NOT offer a member a payment that would put its pending incoming value above `max_in_flight_sat` (`payment.md` PM-10 step 5). They are the host's rules. A member does not rely on them for safety, which rests on `channel.md` 7.3 (L4 is the member's own in-flight limit), but it uses them to judge a lobby (9) and its wallet refuses to pay outside them (`payment.md` PM-4).
- **With the channel's limits.** `max_in_flight_sat` is at most `channel_sat`. A member's own `max_htlc_value_in_flight` (L4) can be lower, and then L4 binds. `payment_min_sat` below the channel's `htlc_min` is allowed: such payments are trimmed and count toward L6's budget (`channel.md` 4.6).
- **Values are adjustable terms** (types 74, 76, 78), so a member compares the whole range (9). Fees taken later are checked at the moment they are taken; so are these, against the frozen values.
- **Absent** means no limit beyond the channel's own. Every type is even, so a Slice 1 app refuses a lobby that carries one, which is the right default for a term it cannot judge.
- **Vectors.** T1 to T7 carry none of 38, 74, 76, 78, so their bytes and digests are unchanged and Slice 2 needs no new vector to run on T1 (decision S2-D10, option (a)). Owed: one vector, T1-PL, T1 with types 38, 74, 76 and 78 added, for the encoder and the comparison of 9.

## 5. The current values

| Type | Field | Size | Rule |
|---|---|---|---|
| 2 | `outer_digest` | 32 | The digest of the outer record these values belong to |
| 4 | `version` | `u32` | 1 for the first; each later version strictly greater. Gaps are allowed |
| 64 to 127 | one value per adjustable term | `u64` | Exactly the adjustable types present in the outer record, no more, no fewer; each inside its range, ends included |

`u32` versions: a host that changes a value every second would need 136 years to run out.

## 6. Digests and signatures

```
outer_digest   = TH("gazpacho/terms/outer",   outer record bytes)
current_digest = TH("gazpacho/terms/current", current record bytes)
outer_sig      = BIP 340 signature by host_key over outer_digest
current_sig    = BIP 340 signature by host_key over current_digest
```

- The current record contains `outer_digest`, so `current_digest` commits to the outer rules too. One 32-byte value names everything a member agreed to.
- The tags differ, so an outer digest can never be passed off as a current digest, a message hash (`gazpacho/msg`) or a round identifier.
- The digests are signed directly. They are already tagged hashes specific to this protocol (`signing-round.md` section 2).
- `outer_digest` is the lobby identifier: the `scope` of every lobby and round message (`messages.md` section 4).
- The records bind the chain but no protocol version: the tags carry the domain. If the tags are renamed for a shared format (`messages.md` 4.3), these digests change with them.

## 7. What a member's app checks on receipt

In this order; any failure refuses the offer and saves nothing.

1. Both records decode under section 2, inside their size limits.
2. `TH("gazpacho/terms/outer", outer)` equals the message's `scope`.
3. `host_key` equals the pinned BOLT 8 key; both signatures verify under it.
4. `chain` is the member's own network (signet or testnet4).
5. Every bound in sections 3 and 4, including the shape check of section 4.3, and, for a member that signs design-2 trees, 4.2a's bounds on c and R1(root); for a member whose software signs solo trees (every new design-2 factory), 4.2b's receipt floor instead, for every member count from 3 to min(`target`, 230).
5a. A member whose own software signs design-2 factories (`exit.md` 1.2) accepts only a `target` of at most 230 (`safety-rule.md` C8), so it never joins a lobby whose full count it would refuse; section 4.3's check of every member count then runs for n up to min(target, 230).
6. The current record's `outer_digest` equals the computed outer digest; it has exactly the outer record's adjustable types; each value is inside its range.
7. Its `version` is higher than any accepted for this lobby, or equal with identical bytes (a duplicate). Equal with different bytes is the host signing two values under one version: keep both as evidence and leave.
8. The lobby is not frozen (section 8), or the record is the frozen one.

Then it compares the records with the member's conditions (section 9). It **saves** the outer record before its first `join`, and a current version only before a `ready` that names it (`journal.md` record `terms_received`). Versions it only displays are kept in memory, so a host that signs a new version every second costs the member no writes (review 3, F13). Evidence of a fault is saved once, before `leave`.

## 8. Freezing

- The **ready check** freezes the current values. The first `ready_check` of a lobby (`messages.md` section 6.8) names a version and its digest. From then on that version is the lobby's only current values, for every later ready check and every signing attempt. Decision 1: "After it nothing moves."
- The host saves the freeze before it sends the first `ready_check`, so a restarted host cannot sign different values for the same lobby.
- A host-signed current record with a different version after the freeze, or a ready check naming other values, is proof that the host broke its terms. The member's app leaves and keeps the evidence.
- A lobby that returns to Open after a ready check without a start stays frozen. Members who join later see only the frozen values.

## 9. Comparing a member's conditions

A member's conditions are its own limits: the highest fees it accepts, the smallest channel, the profiles it accepts, the shortest and longest lifetime, the smallest number of members, and so on. They are stored on the member's device and never sent, except `min_members` as an optional hint (`messages.md` section 6.4).

**Fixed terms** are compared with their one value. For `channel_sat` that is the guaranteed minimum; under spare rule 0 the member's real channel can be larger (section 4.2) and is checked at signing. Under spare rule 1, which every member that signs design-2 trees applies, it is exact: every channel is `channel_sat` + P(R) (4.2a), so a member whose own minimum channel is above `channel_sat` does not fit, and never readies (fix round 1, revspa L-1).

**Adjustable terms** are compared, by default, with the **whole range**: the value the member likes least. For a fee, that is the range's maximum. This is decision 1's default: a member whose limits cover the whole range can never be caught out by a late change.

Each lobby is shown in one of three classes:

| Class | When | What the app does |
|---|---|---|
| **Fits** | Every fixed term fits, and every range fits as a whole | May ready automatically. No change the host can make inside the outer rules takes the member out |
| **Fits only now** | Every fixed term fits; a range does not fit as a whole, but its current value does | Listed with the lobbies that do not fit, one tap showing the numbers (decision 6, answer A). Readies only if the member chose the looser option ("ready while the current value fits"), and then sends `unready` as soon as a new version moves outside its limits |
| **Does not fit** | A fixed term, or a current value, is outside the member's limits | Never readies |

At the freeze, a "fits only now" lobby whose frozen values fit becomes, in effect, "fits": the values can no longer move.

**The join rule** (`docs/MILESTONE-PLAN.md` ruling 37, the owner's; 2026-12-28; SAFE lane, not itself reviewed). A member joins only a factory whose host pre-pays exits at R (term 32) or more of the **minimum R of the network** (term 2). It is a condition of joining and of signing the creation; it never refuses a payment. It is not one of the member's own conditions: no setting loosens it, and a member's own `min_tree_feerate` may only ask for more.

| Network | Minimum R | |
|---|---|---|
| signet | 100 sat/kvB (0.1 sat/vB) | **[CRITICAL] D-joinr-1**: the owner's low point for test networks, not yet confirmed as this minimum |
| the main network, and every other | none decided | Nothing is joined there: a network without a minimum refuses every R. Register row 268: the main network's is set at mainnet planning |

- **Compared**: R in sat/kvB, as signed, with the minimum; equal passes. No arithmetic is done on either. An absent R, 0, or one above term 32's range is refused earlier, as terms that do not decode or are out of bounds; no value stands in for it.
- **When**: (1) wherever terms are compared with the member's conditions, before them, so from the first reading of the terms, before a `join` is made or saved, before every `ready` and before the answer to the ready check: the lobby **does not fit**; (2) again on the rate the proposal asks the member to sign (`round_propose` record 30), before any nonce: reason 9. The host cannot change R after the join (it is in the outer record, whose digest names the lobby, and `safety-rule.md` C8 holds record 30 to it), and (2) does not rely on that.
- **Not judged**: a proposal replayed from the member's own journal, and a creation already handed over. A seat whose round has started is not made unready by (1); a proposal of that round the member has not yet taken is still judged by (2). Only a seat taken by a version without the rule can be there.
- **The host is told**: the preview of a draft under the minimum carries a warning with both rates (`local-api.md` 15.1). It may still open the lobby.

**The claim delay** (2026-12-29; D-354-9; SAFE lane, not itself reviewed). In a design-2 lobby the host signs D (term 44). A member joins, signs and opens a channel only when D is at least the **floor of the network** (term 2) and at most the ceiling. It is not one of the member's own conditions, and no setting loosens it. A lobby without `tree_design` has no such channel and is not concerned.

| Network | Floor | |
|---|---|---|
| signet | 144 blocks | **D-cdelay-1, decided by the owner on 2026-12-22 (D-chat-22, D-chat-60): 144 on signet**, the same as on real factories, so that signet tests what ships. The register's row 1062 (D-claimsafe-11), "36 on signet (owner)", was the question (D-chat-58); 36 was not chosen |
| the main network, and every other | none decided | **[CRITICAL] D-cdelay-2**: no design-2 factory is joined, signed or opened there, whatever D it names. The main network's floor is the owner's (ruling 2, at M14) |

**The ceiling** is the lower of 1,008 blocks and `lifetime_blocks` + `winddown_blocks` (D-cdelay-3).

- **Why the end date asks for no lower one.** D counts from the block that confirms the host's commitment. Once that commitment confirms, the channel's output is spent, so the payout at the end date E cannot take it: the member has its D blocks even if E passes in between. If the commitment never confirms, the payout pays the member everything, pending payments included. The dates by which the host must act (`exit.md` 4.4) and those by which it recovers its own payments do not contain D. A longer D favours the member; what it costs is the time the payer's and the host's money stays locked, and that is what the ceiling bounds.
- **Payments.** D is in the host's delta toward the member (`payment.md` PM-7, PM-10). At 1,008 the delta still fits under the 2,016-block limit on a payment's expiry at every depth the program accepts.
- **When.** (1) With the join rule, before the member's own conditions: at the first reading of the terms, before a `join`, before every `ready` and before the answer to the ready check: the lobby **does not fit**. (2) Before any nonce, when the proposal arrives: reason 9. (3) In the signer, before it opens a signing round, for both roles (`GZ_SG_E_CLAIM`). (4) When the channel opens. As with the join rule, a seat whose round has started is not made unready by (1).
- **The reason is shown**: the bound that was broken and the value the host signed (`local-api.md` 13.4, 14, 15.1). The host's preview warns it with the same two values.
- **One factory, one D.** The lobby's identifier is the digest of these terms, and each funding output belongs to one lobby. So no two values of D ever apply to one channel, and a signature made under one is of no use under another. Two sides that read different values do not get a channel: `fwd_delta` contains D and must be exactly the factory's.
- **A factory saved before the term** has no record 44. Its D is 144, the only value any program signed before it, for ever and whatever a later version chooses (D-cdelay-5). It is never joined, signed or opened anew: if its channel was not yet open, it never opens, and the member is paid by the factory's payout at the end date (D-fix447-3).
- **Not judged again** by this rule: a channel that is already open, and the signer's hold of its factory. At each start the saved D must be the one of the signed terms, while the node still holds the round; after that the saved D stands, and the signer refuses any other (`channel.md` 5.1). Today's floor is not asked, so a floor raised later never takes a live channel, and the claims in it, away from its owner (D-cdelay-6).
- **The signer's hold has two bounds of its own**: the lowest floor and the highest ceiling any release ever shipped for the network the terms name (signet: 144 and 1,008). It takes no factory outside them, whatever its program says of the round, and none on a network that never had a floor. They are fixed numbers, apart from the rule above: raising the floor does not move them, and lowering it must lower them too (D-fix447-1).

**The exit-fee rate and the exit cost** (S3, 2026-12-08; register row 193; `docs/design-2026-12/DESIGN-2-BUILD.md` TM-2, TM-4). Three conditions, each the member's own:

| Condition | Unit | Default | Rule |
|---|---|---|---|
| `min_tree_feerate` | sat/kvB | 100 | The member's floor on R (term 32). Terms whose R is below `max(100, min_tree_feerate)` **do not fit** (the class below): the member never readies in that lobby. At signing, a proposal below it is refused (reason 9, `safety-rule.md` C8 tree fee rate row) |
| `planning_feerate` | sat/kvB | 10,000 (10 sat/vB) | The rate r at which the wallet computes the worst-case exit cost before joining (`exit.md` 5.10). It decides nothing on chain |
| `max_exit_cost` | sat | none | Terms whose worst-case exit cost at `planning_feerate`, `max(C_E, C_leave)` of `exit.md` 5.10 with no pin, exceeds it **do not fit**: the member never readies in that lobby. With none, nothing is refused for cost, and the cost is still shown |
| `require_host_reserve` | on / off | off | OD-16 (b), 2026-12-13 (4.2a "The opt-in host reserve"). On: the member declares `host_reserve` = C_leaf(`planning_feerate`), fixed at `join`, in `join` record 10, sends the same in `accept_channel` record 34, and keeps its balance plus its pending payments, incoming and its own outgoing ones not yet fulfilled (D-hostres-1; 4.2a "The member's check"), at or below `channel_sat` − `host_reserve` (L2a). While it is on, a lobby **does not fit** if C_leaf at `planning_feerate` exceeds ⌊`channel_sat` / 2⌋, or if its factories are not design-2 trees of spare rule 1. Off: no record 10, `host_reserve` 0 |

Term 32 is a fixed term, so these compare with its one value. They are not sent to the host (as every condition but `min_members`).

**At signing** the member's app checks the real tree it built from the outer rules, the frozen values and the proposal's parameters against its conditions and the safe-to-sign rule (`safety-rule.md` C8). Fees taken later (joining fee, per-payment fees) are checked at the moment they are taken against the frozen values. Nothing said in the lobby replaces those checks (`LOBBY.md`, "What protects a member", point 2).

**Payment limits** (SL2-A5f, 2026-12-08; register row 171). Three member conditions, each the member's own, never sent:

| Condition | Unit | Default | Fits when |
|---|---|---|---|
| `min_payment_max_sat` | sat | none | The range of `payment_max_sat` (76) lies wholly at or above it |
| `max_payment_min_sat` | sat | none | The range of `payment_min_sat` (74) lies wholly at or below it |
| `min_in_flight_sat` | sat | none | The range of `max_in_flight_sat` (78) lies wholly at or above it |

An absent term fits each condition. A present term whose range fails one does not fit, or fits only now, as the class table above says.

**The commitment's cost in the exit cost** (SL2-A5f; `channel.md` 6.4, #176; DESIGN-2-BUILD TM-3). The worst-case exit cost the member compares with `max_exit_cost` (DESIGN-2-BUILD S3, #167) is `max(C_E, C_leave)` where `C_leave` includes the member's commitment: `C_commit(r, 0) + C_sweep(r)`, at `planning_feerate` r. Payments are bounded separately by L6 and L7. In T1-4 at R = 0.1 and r = 10 sat/vB that is 10,626 + 3,310 + 1,370 = **15,306 sat** [R; `channel.md` 6.4, vector V-CH-14 owed]. This rule takes effect with both documents. Until both merge, no lobby whose factory carries channels is offered as fitting `max_exit_cost`: the join screen shows the cost as "not yet known" (fail closed; fix round 1, review rev178a L-8).

**Fee cover across factories** (SL2-A5f, 2026-12-08; register row 186; piece SL2-F3). Before it readies in a new lobby, the member's wallet checks that its coins can fund, in `exit.md` 5.1's order, the worst-case concurrent claims of every factory it counts on coins for:
- **Coin-backed factories.** A wallet holding at least one confirmed coin counts every factory it is in, and the new one, as coin-backed. The class is used for this join check only. Whether L7 (a)'s coinless cap applies is decided at each commit and each release from the confirmed coins held then (`channel.md` 7.3; fix round 1, review rev178a L-6). A wallet holding **no** confirmed coin is coinless. It is **not refused** a join (owner decision 6: no reserve), and every one of its factories keeps P-1's coinless cap (`exit.md` 7.6).
- **Per factory f**, at `planning_feerate` r: `need(f)` = the largest single wallet-funded child of f's worst case (the costliest step of `C_E` or of `C_leave`, the commitment included, above the anchor-only rate), and `total(f)` = `max(C_E, C_leave)` with the commitment.
- **The check** [R]: sort the coin-backed factories' `need(f)` and the wallet's confirmed coins (less the change output's dust) from largest to smallest. There must be at least as many coins as factories, the i-th coin at least the i-th `need`, and the coins' sum at least `Σ total(f)`. One coin per concurrent child (`exit.md` 5.1): a mass exit can need a child in every factory at once.
- **Refused** when it fails: the lobby **does not fit**, with the reason "your coins cannot cover leaving every factory at once" and the shortfall shown in coins and satoshis. The member can add a coin and try again. A coin spent after joining changes nothing already joined. The wallet raises `exit_needs_fee_coin` (`exit.md` 5.5) while the check fails for the factories it is in.
- **Designer** (1242/1): "move some funds onchain and reserve it for paying for unilateral close fees", "This reserve is *not* locked". The check counts coins; it locks none.

## 10. How the digests enter the signing round

1. A member's `ready` names `outer_digest` (also its `scope`), `current_version` and `current_digest`, and is signed by its contribution key.
2. The `ready_check` names the version and `current_digest` it freezes, signed by the host.
3. `round_propose` names the frozen `terms_version` and `terms_digest`. A member refuses a proposal whose digest is not its frozen one.
4. The round identifier (`signing-round.md` section 3, encoded in `messages.md` section 7.1) lists both the outer digest and the frozen current digest. `signing-round.md` draft 3 settles this: the current digest already includes the outer one, and both are listed as owner decision 1 describes, at a cost of 32 bytes. Every nonce and partial signature a member makes is therefore tied to exactly the terms it readied for. A host that ran the round under other terms would produce a different identifier, and the member would see the mismatch before contributing.
5. The proposal's parameters must equal the frozen values, and the values section 4.2 derives from the terms, wherever the terms define them; the frozen digest must equal the one in the member's own `ready` (check C8a). Attempts within one signing budget reuse the frozen values; nothing moves between attempts.

## 11. Test vectors

Computed by `tools/spec-vectors.py`, which uses its own BIP 340 code checked against BIP 340's first official vector. Auxiliary randomness is 32 zero bytes for every signature, so the vectors repeat. **Every vector below changed after review 3**, because T1's shape and lifetime changed and everything else here depends on T1's digest.

**Test keys. Never use them for coins.** Each secret key is `SHA256("gazpacho test key: <label>")` taken modulo the curve order:

| Label | Public key (33 bytes) |
|---|---|
| `host` | `02b8dd739a5d2b0709fec5cea4e84eb7811b904ccf871c77a1a78b1e3473349156` |
| `member 1 factory` | `0223a26c411e719d542783e3bb05fa00a467fb73227d495ab89734fef0ecec3974` |
| `member 1 contribution` | `024322bd904fa9770421b0b48f08e961d473f3ee9a36a5bc85fa3cac30fa2e15ae` |

**T1. Outer rules, the Slice 1 example.** Signet; the test host key; `lobby_salt = SHA256("gazpacho test lobby salt")[0:16]` = `c31b4b333d598e176bb883203548a5e6`; Standard; target 8; minimum 3; deadline 1,794,441,600 (2026-11-12 00:00 UTC); cancel on shortfall; ready window 30 s; signing budget 10 minutes; step timeout 60 s; shapes {up to 4 members: no interior level, leaf kind 3} and {up to 16: one interior level of width 4, leaf kind 3} (bytes `0004 00 03` and `0010 01 04 03`); lifetime 144 blocks and wind-down 36 (a short Slice 1 life, **proposed, owner to confirm**, `safety-rule.md` section 12); `channel_sat` 100,000; tree fee rate 100 (0.1 sat/vB); switches 0; joining fee 0 to 2,000 sat; fee base 0 to 1,000 msat; fee proportional 100 to 2,500 millionths.

```
outer record, 225 bytes:
0220f61eee3b63a380a477a063af32b2bbc97c9ff9f01f2c4225e97398810800
0000042102b8dd739a5d2b0709fec5cea4e84eb7811b904ccf871c77a1a78b1e
34733491560610c31b4b333d598e176bb883203548a5e60801020a0200080c02
00030e08000000006af501801001001204000075301404000927c016040000ea
6018090004000300100104031a04000000901c04000000241e08000000000001
86a02004000000642201004010000000000000000000000000000007d0421000
0000000000000000000000000003e84410000000000000006400000000000009
c4
outer_digest = 75e970b6d95c7de97bf35f67033e2c9f55de1ea54beecb8431419659f0a424f2
outer_sig    = 0bb885ba5dbf0f21fda26a90c68d6736f71619b72583d8691581319efafdfeb5
               db7c87c85def6708994c5b78dc93be56fd9dd9f670147f353d74787d922bf54d
```

**T1-D2. Outer rules, the design-2 example**: replaced by T9 (2026-12-29), since a design-2 lobby now carries record 44 too.

**T2. Current values, version 1:** joining fee 500, base 1,000, proportional 1,000.

```
current record, 70 bytes:
022075e970b6d95c7de97bf35f67033e2c9f55de1ea54beecb8431419659f0a4
24f2040400000001400800000000000001f4420800000000000003e844080000
0000000003e8
current_digest = d1db6ddfd5a2c12ae197036f285457ae6ceaf468c2a47fb71691dde4b1153942
current_sig    = a739c225be7e2842c2e7925c12b8e824751ba1d019e31c9f16342cf78f02633f
                 f00d0ef1ff618b18456f472818758017a0e682b211d553d00edf3e2d1b1c140d
```

**T3. Current values, version 2:** joining fee 1,500, others unchanged.

```
current record, 70 bytes:
022075e970b6d95c7de97bf35f67033e2c9f55de1ea54beecb8431419659f0a4
24f2040400000002400800000000000005dc420800000000000003e844080000
0000000003e8
current_digest = ba3bccb892b8b65321956753d973bfba1bbdcbf2e5c68e28052683a713b2b7be
current_sig    = 7a692794d41ad38a845e6533b2499b197a3d63d86f196d274a14d4aa33478bf3
                 f563f2503def1c0b1bf53e096cd2e7be0f45f10c30066f5a6be5d98ff53fff5b
```

**T4. Must be refused:** T1 with record 10's length written `fd 00 02` instead of `02` (not minimal). The bytes differ from offset 91. A reader that hashed it anyway would get a different identifier (`adb3a733…eb352a4d`), which is why non-minimal encodings must be refused, not tolerated.

**T5. Must be refused:** version 3 with joining fee 2,001, outside 0 to 2,000:

```
022075e970b6d95c7de97bf35f67033e2c9f55de1ea54beecb8431419659f0a4
24f2040400000003400800000000000007d1420800000000000003e844080000
0000000003e8
```

**T6. Comparison.** A member with limits joining fee ≤ 1,000, base ≤ 1,000, proportional ≤ 2,500, against T1 and T2: joining fee "fits only now" (range up to 2,000; current 500); base fits the whole range; proportional fits the whole range. So the lobby is "fits only now". After T3 (joining fee 1,500), it does not fit, and a member on the looser option sends `unready`.

**T7. The tree T1 builds** (section 4.2, the generator's split and funding rules, and the build server): for 3 and 4 members, level arity [3], D = 2; for 5 to 8, [4, 3], D = 2; for 9 to 16, [4, 3], D = 3 (corrected after the confirmation review); every leaf a one-member pseudo-Spilman leaf. At 100 sat/kvB (fees 13 and 17) the funding amount is 802,811 satoshis for 3 or 4 members (802,827 under the first import's flat fee). Draft 1's shape entry `0004 01 04` (level arity [4]) is refused by section 4.3 at n = 3.

**T8. The tree T1 builds under spare rule 1** (4.2a; design 2, R = 100 sat/kvB, P = 253, S_min = 799, c = 100,253; `tools/spec-vectors.py` section AS; amounts only, bytes owed with `exit.md`'s X10 to X14):

| | T1 at 4 members | T1 at 3 members |
|---|---|---|
| `funding_amount` (record 14) | 407,019 | 305,200 |
| Root kickoff outputs | 203,381 and 203,381 (fee 17, anchor 240) | 101,562 and 203,381 |
| Depth-1 kickoff outputs | 101,562 each (fee 17) | 101,562 and 101,562 under the second |
| Each leaf kickoff: input, output | 101,562, 101,309 (fee 13) | the same |
| Each leaf transaction: channel, spare, fee, anchor | 100,253, 799, 17, 240 | the same, for all three members (rule 0: member 1's channel 200,889) |
| Distribution transaction (fee 26) | 101,689 to member 1, 101,688 to each other | |
| Tree payouts | 101,562 each on a root output (two members), 101,309 on a depth-1 output | |
| Channel payout, spare payout | 100,000 and 546 | the same |
| Payouts in all | 15 (1 distribution, 6 tree, 4 channel, 4 spare), as under rule 0; with the kickoff payout (B0-1, `exit.md` 3.1) 19: 4 kickoff payouts of 101,056 more | |

Rule 0, for comparison (4.2 with the reserve): 804,835 at 3 or 4 members, every spare 100,253 at 4 members, spare payout 100,000.

**T9. Outer rules for design 2** (2026-12-29): T1 with records 40 `tree_design` = 2 and 44 `claim_delay` = 144 before record 64.

```
outer record, 232 bytes:
0220f61eee3b63a380a477a063af32b2bbc97c9ff9f01f2c4225e97398810800
0000042102b8dd739a5d2b0709fec5cea4e84eb7811b904ccf871c77a1a78b1e
34733491560610c31b4b333d598e176bb883203548a5e60801020a0200080c02
00030e08000000006af501801001001204000075301404000927c016040000ea
6018090004000300100104031a04000000901c04000000241e08000000000001
86a02004000000642201002801022c0200904010000000000000000000000000
000007d04210000000000000000000000000000003e844100000000000000064
00000000000009c4
outer_digest = 0a9af9449cbc01316380649e8c2ad61fc1635939c8b28e3e43b82300285f65da
outer_sig    = c546ea5766725af5e13249acb8adcb758e03b71a598c021126d0293df4fe46af
               83be954c4535ca616e2dc9de70159bb137c2ec665f0067bc447a7bbad048b135
```

The same terms with `claim_delay` 145 are another lobby: `outer_digest` = `97a12637f94f528d8667086327a2eeb3d422000a64710a9a6240b2bcceebf62e`. With 0 in its place the record is malformed and refused.

## 12. Tests

**Encoding**
1. T1 to T3 encode to exactly the bytes above; digests and signatures match.
2. T4 and T5 are refused. So are: a record with types out of order or repeated; each fixed-width value one byte short or long; a truncated last record; an outer record of 4,097 bytes; a current record of 1,025 bytes.
3. An unknown even type in 1 to 63, in 64 to 127 and from 128: refused. An unknown odd type in 1 to 63: skipped, but a change to it changes the digest and fails the signature.
4. A current record missing one adjustable type, or carrying one that the outer record lacks: refused.
5. Every bound in sections 3 and 4 at its edge (accepted) and one past it (refused), including `min` > `max`, `minimum` > `target`, a shape table not increasing, a last shape entry below `target`, `n_interior` 7, an interior width of 3 or 16, a leaf kind other than 3, a step timeout of 59,999 ms, a `channel_sat` of 545, a set unknown switch bit.
6. A fuzzed decoder for both records.

**Shape (section 4)**
17. For T1 and for every n from 3 to 16, the split rule gives n one-member leaves and the depth D stated in T7; the imported builder, given `interior ‖ 3` and `fixed_levels` = D, builds exactly those leaves, each a pseudo-Spilman leaf with one member, every interior node fixed (`signing-round.md` test 12).
18. An entry whose split puts m ≤ a members at an interior depth for some n in its range (for example draft 1's {4: width 4}): refused on receipt, before joining.
19. Each transaction's fee and `funding_amount` computed by section 4.2 for T1 at 3, 4, 5, 8 and 16 members equal the build-server table; every channel output is at least `channel_sat`; with `funding_amount` − 1 at 4 members some channel output is below it.

**Signatures and identity**
7. A record signed by another key; a valid record whose `host_key` is not the pinned key; a signature over the wrong digest (the outer digest under the current tag and the other way round): refused.
8. Two lobbies with equal rules and different salts have different identifiers.
9. A mainnet chain hash: refused by a Slice 1 app.

**Versions and freezing (hostile host)**
10. Version 2 then version 1: version 1 ignored. Two different records both numbered 2: the member leaves with both as evidence, and a separate checker confirms the evidence.
11. A new version after the first ready check: the member leaves with evidence. A ready check naming a version other than the latest accepted: not answered with those values.
12. The host restarts between saving the freeze and sending the ready check, and after sending it: it never signs another current record for that lobby.
13. A `round_propose` whose `terms_digest` is not the frozen digest: refused before the member saves anything.
20. A host that signs a new current version every second for an hour: the member's journal grows only when it readies.

**Comparison**
14. T6 gives the classes stated. A member on the default option never readies for a "fits only now" lobby; on the looser option it readies and is unreadied by T3.
15. A lobby that fits by its terms but whose real tree breaks a member condition at signing (for example a funding amount one satoshi short, so one channel is below the member's minimum): the member refuses at signing. This is Slice 1's "a member whose conditions are not met is seen to refuse".
16. Rule removed: with the range comparison replaced by a current-value comparison, test 14's default-option member must be seen to ready and then be caught by a version change. That test must fail.

**The minimum spare (4.2a, spare rule 1; B0-3).** Each test asserts amounts, txids or who can spend, not only that a check fired. "Refused" means `round_abort` reason 9 before any nonce is sent, with no exposure record saved, and the host's funding coin left unspent.
21. **T8, unit and regtest.** T1 at 4 members, R = 100, rule 1. The host proposes `funding_amount` 407,019. Every member's two rebuilds (Gazpacho's builder, and the import in capacity mode) agree byte for byte with the proposal. Every member signs. The funding transaction confirms with an output of exactly 407,019 sat. Each leaf transaction pays exactly 100,253 to the channel and 799 to the spare. The host's wallet spends 407,019 plus the funding fee, against 804,835 under rule 0.
22. **Moved satoshis.** A host builds T1-4 under rule 1 with one leaf paying channel 100,252 and spare 800, everything else consistent. Variants: channel 100,254 and spare 798; one root output 203,382 and the other 203,380; `funding_amount` 407,020 with the excess on the last child. Each is refused by every member (the leaf variants at 4.2a step 4, even when the host's own builder produced them). The same proposals built at the right amounts are signed.
23. **Rule 0 amounts under rule 1.** A design-2 proposal with record 52 = 1 and rule 0's amounts (804,835, spares 100,253) is refused. A design-2 proposal without record 52, or with record 52 = 0 or 2, is refused. An INTERIM proposal with record 52 is refused. A member built before rule 1 refuses a proposal carrying record 52 as an unknown even record, not on amounts.
24. **The unbalanced count.** T1 at 3 members under rule 1: `funding_amount` 305,200. All three channel outputs are 100,253 (rule 0: member 1's is 200,889), every spare is 799, and the root's outputs are 101,562 and 203,381.
25. **The import agrees.** For T1 at 3, 4, 5, 8 and 16 members at 100, 1,000 and 10,000 sat/kvB, `factory_capacity_funding_amount` (every capacity c, stock S_min) returns 305,200, 407,019, 508,333, 813,790 and 1,628,342 at 100 sat/kvB, equal to R1(root) in each case. The import's tree equals Gazpacho's byte for byte after the design-2 patches, node by node (every output of T8). The test calls the C import itself, not a model of it, and it is a precondition of rule 1's code PR (fix round 1, revspa L-6, revspb L3).
26. **The spare's payout at E, regtest.** T1-4 under rule 1. The host leaves after publishing member 1's path to its leaf kickoff. Member 1 publishes its leaf transaction, then at E its channel payout and its spare payout. They confirm paying exactly 100,000 and 546 sat to member 1's payout script, and nothing to the host. The other members are paid by their tree payouts: 101,309 to member 2 and 101,562 each to members 3 and 4. Without E reached, neither payout is accepted by the node.
27. **The host forces a member out (H-1), regtest.** T1-4 under rule 1, member 1's balance 30,000. The host forces member 1 out from `host_spare_by`, its commitment confirms, and it sweeps member 1's spare by its CSV leaf. Member 1 ends with 30,000. The host gets 69,996 from its commitment plus the 799 spare, 70,795 in all. At E, members 2 to 4 are paid 101,309, 101,562 and 101,562. The ledger sums to 407,019 (`tools/spec-vectors.py` section AS).
28. **Old factories unaffected.** A design-2 factory signed and saved under rule 0 (no record 52, funding 804,835) is loaded by software with rule 1. Its rebuild gives the same txids as its saved round. The zero-balance gate still derives design 2, and no exact-amount check is applied to it. Its payouts at E pay 100,000 on each channel and 100,000 on each spare, as signed. Nothing is re-signed or rebroadcast early.
29. **B0-2's count and rules removed.** T1-4 has 15 payouts under both rules (test 21's tree), 19 with the kickoff payout (B0-1, 2026-12-13): M2 counts 11 transactions and 19 payouts, 30 items. Mutants: (a) step 4's exact-spare check weakened to "at least 546"; (b) the bottom-up sizing replaced by rule 0's equal split for rule-1 trees; (c) record 52 ignored on load, so a saved rule-0 factory is rebuilt under rule 1. Each must make a test above fail: (a) test 22 against a host whose builder is changed in step with both of the member's rebuilds, so only step 4 can catch it; (b) tests 21 and 24; (c) test 28.
30. **D2-5 under rule 1 with a coinless member, regtest** (fix round 1, revspb M1). T1-4 under rule 1 at R = 0.1 sat/vB. Member 1 holds no wallet coin. The host publishes member 1's path down to its leaf kickoff and stops. The node's fee floor is then raised above the leaf transaction's anchor-only package rate.
   (a) **With the M2 fix (#215's kickoff payout, landed as spec 2026-12-13) built:** at E, member 1 broadcasts the leaf kickoff's payout with its anchor-only child. It confirms, paying exactly 101,056 sat (101,309 − 13 − 240) to member 1's payout script and nothing to the host. No wallet coin is used, and member 1's capacity, 100,000, is covered.
   (b) **Without it:** the zero-balance gate refused every credit in this factory (the gate condition of 4.2a), so member 1's balance is 0 on every commitment it signed. A payment toward member 1 is refused before release, and the factory's state is unchanged. The test asserts that the leaf transaction stays unconfirmed while the floor is above its package rate, and confirms once the floor drops (the freeze bound: delay only, no balance at stake).
31. **The host's spare sweep** (unit; D-b03spec-11). A forced member's 799-sat spare is due. At a sweep rate of 10 sat/vB it is left out of the sweep, and the sweep's other inputs and amounts are as without it. At 1 sat/vB it is included and adds exactly 799 sat less its input's marginal fee.
32. **Software versions** (unit; D-b03spec-10). A journal holding a rule-1 factory (record 52 in its saved proposal, `tree_profile` builder version 2) loads, and rebuilds to its saved txids. The same journal with builder version 3 starts as well: that one factory is kept to its exit, the person is told, the other factories go on, and the record is not rewritten (`journal.md` 9.4, the owner's answer of 2027-01-01; this test said "refused" before). A lobby whose `channel_sat` + P(R) exceeds 2,100,000,000,000,000 is refused on receipt (4.2a bounds), and so is one whose R1(root) at `target` does.

**Built (2026-12-17, B0-3's rule-1 pull request).** Unit: tests 21 (amounts and both rebuilds), 22, 23 (the member's record-52 checks; the old-member case holds by the decoder's unknown even record), 24, 25 (the C import, every count and rate), 28 (rebuild and proposal rule) and 32's bounds, in `tests/tree/test_tree_r1.c` and `tests/tree/test_tree_checks.c`; record 52 on the wire in `tests/signing/test_round_msg.c`. Regtest: the design-2 host-gone runs (`exit.md` 11.4, RD2-1 to RD2-15) under rule 1 (`d2_hostgone_rule1_regtest`), the rule-0 run kept for saved factories. Owed: 26's and 27's own regtests, 30, 31 (the host's spare sweep), 32's journal (`tree_profile` builder version 2 has no writer yet), and tests 33 to 39 (the opt-in reserve and the rule-1 exit-cost display, which still shows rule 0's tree).

**OD-16 (b) and the opt-in host reserve (4.2a "OD-16 decided"; 2026-12-13; fix round 1 of #249).** Each test asserts amounts, not only that a check fired. T1-4 under rule 1 at R = 0.1 sat/vB with #215's kickoff payout built.
33. **The amounts, unit** (`tools/spec-vectors.py` section AS, "OD-16" and "OD-16 per leaf / per factory"). T1-4: the bumps of G0 to G4 are 338/0/0/0/0 at 1 sat/vB, 3,614/2,763/2,337/2,337/2,337 at 10 and 18,174/13,883/11,737/11,737/11,737 at 50; the member's nets at 10 sat/vB are 98,074, 98,799, 98,972, 98,719 and 97,663. C_leaf is 0, 2,337 and 11,737 at 1, 10 and 50 sat/vB at 4, 23 and 64 members alike; C_factory is 0 / 2,337 / 16,486 at 4 members, 0 / 9,933 / 57,173 at 23, and 893 / 27,389 / 145,149 at 64. The wallet's own functions return the same figures from each proposal, for every member position.
34. **Default off, regtest.** A member with `require_host_reserve` off sends no `join` record 10 and `accept_channel` record 34 = 0. It accepts payments up to a balance of 100,000 (100,000 accepted; 100,001 refused by L2). The host publishes its path to the leaf transaction and leaves (G4). With the node's floor and fee estimate at 10 sat/vB, the member, holding no wallet coin, confirms the channel payout with a child on its own output: its payout script receives exactly 97,663 net (100,000 − 2,337), and the host's wallet receives nothing from the leaf.
35. **Opted in, regtest.** The same member with the setting on and `planning_feerate` 10,000 sends `join` record 10 = 2,337 and, at open, record 34 = 2,337. A payment that would bring its balance plus its pending payments (incoming, and its own outgoing ones not yet fulfilled; D-hostres-1) to 97,664 is refused at commit (L2a) and leaves both commitments unchanged; one bringing that sum to 97,663 is committed. (Since rule 39, `channel.md` 7.1, an honest host stops some satoshis before that line; the payments at the line are a hostile host's, D-rev450c-1, and what the honest host offers is checked against the tighter of the two.) With a payment of its own of 1,000 on its way out, the host's payment that would fill the room behind it is refused the same way, and the host failing the 1,000 afterwards leaves the member at or below 97,663. The host's program offers no payment above that room (its invoice for the member carries at most 97,663 of room). Abandoned at G4 as in test 34, the member nets exactly 97,663, its whole balance. Abandoned at G3 (D2-5), it nets 98,719 from the kickoff payout, 1,056 above its balance.
36. **The cap, refused before signing, unit and simulator.** (a) Member side: with the setting on, `channel_sat` 100,000 and R = 0.1 sat/vB, a planning rate of 212,822 sat/kvB (C_leaf 50,001) makes the lobby "does not fit" and no `join` is sent; at 212,821 (C_leaf 50,000) the `join` is sent with record 10 = 50,000. (b) Host side: a `join` with record 10 = 50,001 is answered with seat state 7, reason 20; no seat is saved, the lobby's counts are unchanged, and no ready check, proposal or nonce ever names that key. A `join` with record 10 = 50,000 is accepted, saved with the seat, and routed by. A host build that refuses any non-zero record 10 fails this test. (c) Record 34 differs from record 10 (a non-conforming member wallet sends record 10 = 2,337 and record 34 = 5,000 after the partial signatures): the host does not abort; the round completes, the funding confirms with exactly 407,019, every member's payouts are as test 21 states, and the host saves both values as evidence and routes that member by 5,000.
37. **The display, unit.** For T1-4 at `planning_feerate` 10,000 the join screen's exit-cost object carries C_leaf 2,337 (worst pin 11,680), C_factory 2,337, `C_leave` with the commitment 15,306, receiving room 100,000 without the reserve and 97,663 with it, and the duty sentence; with the setting on it also carries the reserve `join` will declare, 2,337. For a lobby of `target` 23 with the shape [4, 3] it carries C_factory 9,933 and the same C_leaf. At 1,000 it carries C_leaf 0 and receiving room 100,000 in both lines.
38. **Fixed at join, unit.** A member joins with the setting on at `planning_feerate` 10,000 (record 10 = 2,337), then raises its rate to 50,000 before the ready check: its record 34 at open is 2,337, not 11,737, and its L2a refuses 97,664. After open it turns the setting off: the channel's `host_reserve` stays 2,337, and a restart reloads 2,337 from the journal. A lobby joined afterwards uses the new values (off: no record 10, 0).
39. **Scope and old channels, unit.** With the setting on, a lobby whose terms build an INTERIM tree is "does not fit". A channel saved before this rule with record 34 = 0 reloads with `host_reserve` 0 whatever the setting is.
Mutants for the code that follows (each must make a test above fail): L2a removed (test 35); the bump counted as 0 below the anchor-only rate removed, so C_leaf at 1 sat/vB becomes 222, the channel payout's keyed child (test 33); the reserve sized by C_factory instead of C_leaf (test 33 and test 37: 9,933 instead of 2,337 at 23 members); the host's acceptance range cut to 0 only (test 36 (b)); the host's check of record 10 moved to record 34 at open (test 36 (b): a seat is saved and partial signatures are released); `host_reserve` recomputed from the current `planning_feerate` at open (test 38).

**The claim delay (section 9; 2026-12-29).** HH-38 (`THREAT-MODEL-2.md` 5.2).
40. **The rule, unit.** Every value from 0 to 65,535 against a second, separately written model, for nine pairs of life and wind-down (one whose sum passes 32 bits); on signet, one bit away from signet's identifier, and on none. T9 read and written byte for byte. `tests/tree/test_tree_terms.c`.
41. **At the join and the signing, unit.** D absent, 1, 36, 143, 181 and 65,535 on the example terms (life 180): no `join` is sent or saved, the view shows the bound and the value, and the proposal is refused with reason 9 before any nonce. 144 and 180: joined. `tests/lobby/test_lobby.c`, `tests/node/test_node_lobby.c`.
42. **In the signer, unit.** D travels from the signed terms to the nSequence of the host's HTLC-timeout; every other value is refused with nothing signed; in every block, who can take the payment is as a separate model says. `signer/tests/test_signer_hold.c`, `test_signer_round.c`.
43. **The chain, regtest.** At D = 144, 180, 288 and 1,008 the host's HTLC-timeout is refused in the block one before D and confirms in the block exactly D after its commitment's output. `tests/regtest/claim_delay_regtest.py`.

## 13. Open points

1. **Which terms may be ranges.** Draft 2 has exactly three: joining fee, per-payment base fee, per-payment proportional fee. Channel size (`channel_sat`) and lifetime are fixed. Should the channel size be a range too?
2. **The chain-cost joining fee** (type 70): its formula and ceiling (decision 2).
3. **Freeze for ever after the first ready check**, including when the lobby returns to Open. Decision 1 says "after it nothing moves"; this draft reads that strictly. The alternative is unfreezing when a check fails before the deadline.
4. **Timed layers and channel terms** in the record, when those slices come. Timed layers will need a new even leaf or level description, and C8's bound on step × (states − 1) (review 3, F23).
5. **Whether `host_key` should be a separate signing key** bound to the BOLT 8 key, rather than the BOLT 8 key itself (`messages.md` open point 9).
6. **Unequal channels.** The import splits a node's coins equally between its children, so members under smaller subtrees get larger channels (section 4.2). We asked SuperScalar to split by subtree size (request 7, `docs/handoff/README.md`). **Pending change:** their reply (2026-11-12) confirms the bug but chooses a **per-member capacity carried in the proposal** instead of equal channels, and Gazpacho agreed. Section 4.2 and `messages.md` 7.2 must then carry a capacity per member, each member checking its own. **Their change has landed** (`factory_set_member_capacities`, SuperScalar #495, in the import since `50f7fa13`); taking it is a follow-up to the re-import (owner, 2026-11-16). **Settled for equal capacities (2026-12-12):** spare rule 1 (4.2a) takes the capacity mode with every member's capacity c, so every channel is equal and the bottom-up sizing removes the excess. Different capacities per member are still not written.
7. Closed: a listing carries exactly the outer record, the same bytes on every carrier (Lightning query, store node, Nostr); see `discovery.md`.
8. **Slice 1 lifetime**: 144 blocks plus 36 of wind-down in T1, so the host recovers its signet coins within about a day and a half (`safety-rule.md` section 12) — **proposed, owner to confirm**.
9. **Closed 2026-12-12 by spare rule 1 (4.2a).** **Spare liquidity in one-member leaves** (independent verification 2026-12-09, `docs/reviews/verifyscope-2026-12-09.md` M7, Low; item 12). With one member per leaf and no sales, a leaf's spare liquidity (today as large as the channel, section 4.2) can never be sold in 1.0. It is host capital locked for the factory's life whose only effect is to enlarge the member's payout at E (`exit.md` 3.1). Recommendation: default terms set it to the minimum the payout rule needs; settle with the builder's split (open point 6). Owner. Taken as a tree rule, not a term (D-b03spec-3): every new design-2 leaf's spare is S_min(R) = P(R) + 546.

[MILESTONE-ONLY] MT-23, One member per leaf (K = 1). Here: spare liquidity in one-member leaves, now the minimum spare of every leaf (4.2a), with no stock term because no leaf is shared. Real 1.0: shared leaves (K > 1) with sales; K = 1 leaves keep only a minimum spare. Designed: `docs/full-scope/02-liquidity-sales.md` 4; `docs/full-scope/04-rotation-laddering.md` 10.

Closed in draft 2: draft 1's open point 6 (shape validity is now a static check, section 4.3) and open point 8 (lobby-constant tree parameters stay in the proposal, as `signing-round.md` draft 4 section 4.1 decides).
