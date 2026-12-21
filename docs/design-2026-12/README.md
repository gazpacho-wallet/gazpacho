# Design close-out, December 2026

Written 2026-12-07, from what was learned on 2026-12-06. **Proposed, for review. Nothing here is built yet.** `BACKUPS.md` was approved by the owner on 2026-12-07.

These documents close out the design before review. Code will be built from them later. They add to the older plans; they do not edit them. Where they differ from an older plan, the older plan is marked below as superseded or extended, and the older file is left as it was.

## What is in this folder

| File | What it says | Status |
|---|---|---|
| [ROADMAP.md](ROADMAP.md) | Where the slices stand, what must exist before Slice 2, when laddering lands, and the path to mainnet | Proposed |
| [WATCHTOWER.md](WATCHTOWER.md) | The key-less watchtower: what it holds, what it can and cannot do | Owner-approved 2026-12-06 (the product decision), and set on 2026-12-07 to ship before Slice 2; the protocol is in `spec/watchtower.md` of PR #145, which governs |
| [BACKUPS.md](BACKUPS.md) | Where a member's channel records are copied, and how a restore is treated. Resolves CH-20 as option C | **Owner-approved 2026-12-07**; the details are not built |
| [SIGNING-CEREMONIES.md](SIGNING-CEREMONIES.md) | How signing sessions could need fewer meetings without weakening the nonce rules | Proposed |
| [LADDERING.md](LADDERING.md) | A review of `MULTI-FACTORY.md` against the designer's posts, and the user experience of moving between factories | Proposed |
| [EXIT-FEES.md](EXIT-FEES.md) | Who pays exit and payout fees for a member with no on-chain coins: pinning and its bound, the options and their trust, the host-paid rate R left to the owner, and the tests | Proposed; built on tentative owner decisions (2026-12-07) |
| [KICKOFF-PAYOUT.md](KICKOFF-PAYOUT.md) | A coinless member frozen in a fee spike when the host publishes the leaf kickoff and stops (verifyscope M2): the options with their accounting, the recommendation (a payout on the leaf kickoff's output) and the regtest tests | Decided by the owner 2026-12-12 (OD-1 (a)), draft 3 after two reviews (both ACK); amounts restated under spare rule 1 (section 12): one-member leaves only; reverses owner Q1; K > 1 a blocker for shared leaves (1.0's receiving-room phase) |
| [SPARE-LIQUIDITY.md](SPARE-LIQUIDITY.md) | The spare (the designer's liquidity stock): what it is for, why it matters as a feature, how it works with figures at 1, 10 and 50 sat/vB, K = 1 against K > 1, spare rules 0 and 1, owner decision OD-16 (b) with the opt-in host reserve, who pays in every way a member leaves, every designer statement cited, and where each piece is built or planned | Records the owner's decision OD-16 (b), 2026-12-13; the rules are in `spec/terms.md` 4.2a |
| [SOURCES.md](SOURCES.md) | Which sources count, in which order, and every source read, with its date | Owner-approved order 2026-12-06 |
| [INVERSION-PLACEMENT.md](INVERSION-PLACEMENT.md) | Where the end-date payouts (the inversion) belong, from the designer's own words: today's build and the real 1.0 | Research note, 2026-12-10; for review |
| [REAL-PAYOUT.md](REAL-PAYOUT.md) | The real 1.0's payouts at the leaf kickoff above a timed leaf, and the coinless member frozen there: the designer's baseline, every candidate (floor payouts, member-keyed bump outputs, fee ladders, reserve coins) checked against the study, and the payout invariant for sales | PROPOSED, 2026-12-10; for two reviews and the owner |
| [SIGNING-64.md](SIGNING-64.md) | Slice 2b's design pass: what changes in the signing engine for a 64-member factory (sets, ceilings, a sparse slot pool, message bounds, M2 at the open, timeouts, kill points, the channel table), with measurements of today's code and the 64-process regtest | PROPOSED, 2026-12-12; for two SAFE reviews before code |
| [CLAIM-SAFETY.md](CLAIM-SAFETY.md) | An incoming payment a thieving host cannot keep, for a member with no coin. Draft 3: the host goes first (the host's HTLC-timeout delayed D blocks after its commitment confirms) and a claim ladder funded by the payment, sealed to two towers before release; one ladder per host commitment by message order; the member's own commitment held off chain while a released payment is unsettled; the member's own self-paying route at R kept for small payments; measured against block fee data since 2017, with what R costs, the small-payment floor and the trust that remains | PROPOSED, 2026-12-17; SAFE, docs only; the value of R is the owner's |
| [CLAIM-FLOOR.md](CLAIM-FLOOR.md) | The protected floor p_min as a function of the factory's claim delay D, its lifetime, the member's backing and the fee history: #310's 50,000 kept as the minimum, a release minimum that can only raise it (exposure compared per month, over max(T, 30 days)), the recent-market term, computed by the member's own wallet; backing only when the balance covers it; the fee-history guard and a floor that never falls when history is lost; the join screen with the refused band; D = 288 conditional on #354 | PROPOSED, 2026-12-21 (changes, round 1); SAFE, docs only; the design owner-directed 2026-12-21 |
| [JOURNAL-STEP1.md](JOURNAL-STEP1.md) | The journal's first step, reviewable and buildable alone: sparse whole snapshots (617 KB to 53 KB a member payment, 1,654 KB to 45 KB a routed payment), compared on the same records with saving only used slots and with deltas; each sparse record carries its length and a layout tag hashed from leaf offsets and sizes (every offset asserted at build), a mismatch, or a whole record of the wrong length, stopping the start as "another version" without a restore; W2-0 (CH-19's secret as S3 field 22) in the same PR; a stop-gap, with what is later thrown away listed | PROPOSED, 2026-12-17 (fix round 4); built on tentative owner decisions (2026-12-07); for two SAFE reviews before code |
| [JOURNAL-COMPACTION.md](JOURNAL-COMPACTION.md) | After step 1: why a payment writes over half a megabyte (measured by record type), compaction at a start that keeps every CH-19 entry and is crash-safe at every byte and on a full disk, start memory, the penalty file's 2,048 cap, the tower's store on disk, deltas later, sizes per 1,000 payments at 4, 23 and 64 members, tests first and a build plan; after PR #308's prior art: the H22 counter record, per-payment records, a versioned encoding and a CI budget, deltas dropped | PROPOSED, 2026-12-17 (fix round 4); built on tentative owner decisions (2026-12-07); for two SAFE reviews before code |
| [STORAGE-PRIOR-ART.md](STORAGE-PRIOR-ART.md) | How LDK, LND, Core Lightning and Eclair store channel and payment state, what storage practice says about our case, four designs compared with sizes, a verdict on the journal design of PR #302, and rules that would have caught the whole-state saves | Research note, 2026-12-17; built on tentative owner decisions (2026-12-07); for the owner and review |
| [COMPATIBILITY.md](COMPATIBILITY.md) | Compatibility and versioning across releases: prior art (Bitcoin Core, BOLT 1/9, LDK, LND, CLN, Eclair, migration frameworks, game saves), an area-by-area gap assessment, and a simplified design for a mixed-version network: odd/even with "understand before use", an odd `writer` record, two named exceptions and rules for fix-ups, a lobby's needs checked at `join`, and release-against-release tests | Design study, draft 2 (simplified), 2026-12-18; built on tentative owner decisions (2026-12-07); SAFE; for two reviews and the owner |

## What changed on 2026-12-06 and 2026-12-07, and why

1. **The owner approved a key-less watchtower as part of the wallet product.** In the owner's view, a place to keep signed transactions in a mempool-watching tower is part of launching a wallet product. It holds only pre-signed transactions and triggers on chain or mempool conditions. We run a public one; others may host their own public towers. A member may run their own always-on node with its own keys; a third party never holds a member's keys. Why: superscalar.win's security model says a client that comes online once a month is safe, but our own spec needs something holding the penalty data to run far more often than that (`spec/exit.md` 4.4, X-4). A tower closes that gap. See `WATCHTOWER.md`.
2. **The owner set the order of authority for sources.** The designer's own posts and refinements come first. superscalar.win, the upstream repository, soup wallet and other implementations are "good but incomplete". See `SOURCES.md`.
3. **Laddering was found to be planned already, not missing.** It is core SuperScalar (Delving topic 1143 post 1, topic 1242 post 1) and is planned for later in Gazpacho 1.0 in `docs/MULTI-FACTORY.md` (draft 1, not reviewed) and `docs/DESIGN.md` line 85. An earlier note that day said it was missing; that note had searched only `docs/SLICES.md`. The open question is timing. See `LADDERING.md` and `ROADMAP.md`.
4. **Member backups got a design, approved by the owner on 2026-12-07.** CH-19 and CH-20 of `spec/exit.md` left the owner a choice between option A (require an independent copy), B (warn) and C (a softened rule) as owner decision P7. `BACKUPS.md` takes option C, built from how other Lightning wallets handle backups. With it the owner restated the trust principle: never trust the host; each member's wallet and the watchtower verify everything.
5. **The member-side zero-balance gate was named a must-have before Slice 2.** Today's trees (called INTERIM) still give the host the money at the timeout. Every guard on the host's side can be bypassed by a hostile host. So the member's own wallet must refuse any balance on an INTERIM tree. The rule is written (`spec/safety-rule.md` section 12, "The zero-balance gate") but not yet in code. See `ROADMAP.md`.
6. **Signing ceremonies were checked against BIP 327 and simple taproot channels.** BIP 327 allows sending nonces early, with extra care. The merged simple taproot channel text was read first-hand and turned out to differ from its author's original "100% ephemeral" stance. See `SIGNING-CEREMONIES.md`.
7. **Trust and release hygiene are kept apart (owner, 2026-12-07).** Trustlessness is a property of the protocol and the code: members never trust the host, and their wallet and the tower verify. The software supply chain (accounts, reviews, signing, reproducible builds, the audit) is release hygiene before public release and mainnet. It has its own section, `ROADMAP.md` §6, separate from the protocol's trust model.

## Older documents this set supersedes or extends

No older file is edited. Read the older file together with the row below.

| Older document | Relation | What changes |
|---|---|---|
| [`docs/SLICES.md`](../SLICES.md) | **Extends** | `ROADMAP.md` adds Slice 1's completion, Slice 1.5's state, and the must-haves before Slice 2 (zero-balance gate, tower, backups, safety actions without an unlock). The slice definitions stand |
| [`docs/DESIGN.md`](../DESIGN.md) | **Extends**; **supersedes** one line of section 9 (owner-approved 2026-12-07) | Section 9 says the backup is "one copy with the host, one the user can export". `BACKUPS.md` has four copies, with the host's copy never the only one. Line 85 (rotation at wind-down) stands; `LADDERING.md` covers how |
| [`docs/MULTI-FACTORY.md`](../MULTI-FACTORY.md) | **Extends** (a review of draft 1) | `LADDERING.md` checks it against the designer's posts (its 30 + 3 days and 33 factories are the designer's own suggestion, correctly cited), and adds the user-experience choices and the timing question. Draft 1 stays the plan until it is reviewed |
| [`docs/AWAY.md`](../AWAY.md) | **Supersedes** its "Acting without the person" table, rows 2 and 3 | The "watcher holding pre-signed responses" row becomes the product's watchtower (`WATCHTOWER.md`). The "watcher holding keys" row becomes: only the member's own always-on node may hold keys; never a third party. The rest of `AWAY.md` stands |
| [`spec/exit.md`](../../spec/exit.md) CH-19 | **Extends** | `WATCHTOWER.md` and `BACKUPS.md` say where the penalty record's copies live. The record's contents stand |
| [`spec/exit.md`](../../spec/exit.md) CH-20 | **Resolves**, as its option C (owner decision P7, approved 2026-12-07; the spec text on main still says pending and is to be updated separately) | `BACKUPS.md` |
| [`spec/exit.md`](../../spec/exit.md) CH-OP-5 | **Resolved by PR #145** (`spec/watchtower.md`, not yet merged) | A tower independent of the host, offered at joining. `WATCHTOWER.md` explains it in plain words |
| [`spec/signing-round.md`](../../spec/signing-round.md) section 8 and 11 | **Extends** (proposals only) | `SIGNING-CEREMONIES.md`. The rules S1, S2 and "no recreation" stand unchanged |

## How claims are marked

- **[V]**: verified first-hand: the source was read, and the quote copied from it. The date read is in `SOURCES.md`.
- **[U]**: unverified. Not read first-hand, or no exact quote was found.
- **[I]**: our own inference or estimate.
- **[P]**: proposed here, for the owner or a reviewer to accept.

Words used across this folder:

- **Host**: the SuperScalar LSP (Lightning service provider). **Member**: its client.
- **Factory**: one on-chain coin shared by a host and many members, each with a Lightning channel inside a tree of pre-signed transactions.
- **INTERIM tree**: the tree shape Gazpacho imports today, where the host alone can take outputs after a timeout. It is allowed only while no member holds a balance.
- **Design 2**: the owner's choice of 2026-12-03, the designer's "inversion of timeout default": at the end date, pre-signed payouts pay the members, and the host gets nothing (upstream PR #508, open draft).
- **Revoked state**: an old channel state that both sides have agreed to replace. Publishing it is cheating, and the other side can take the whole channel as a penalty.
- **Penalty record**: what a member needs to punish the host for publishing a revoked state (`spec/exit.md` CH-19).

[MILESTONE-ONLY] MT-46, INTERIM trees (design 1's host-only timeouts). Here: the INTERIM tree of this glossary. Real 1.0: none; design 2 only (already the first milestone's money-holding design). Designed: `docs/design-2026-12/DESIGN-2-BUILD.md` 2.4.
