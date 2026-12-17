# Roadmap to 1.0: the whole of SuperScalar

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Docs only, 2026-12-17 (job roadmap). **FAST lane: it changes no spec rule, amount or check.** It orders work and names gates. The specifications in `spec/` govern; where this file and a specification differ, the specification wins and this file is corrected.

**Why this file exists.** The owner, 2026-12-09: "the real 1.0 is all the features honestly". The owner, 2026-12-17: "i hate that we are not doing the full superscalar experience by v1.0 ... think in terms of building the whole of this all out properly for v1.0". The old labels "1.0.0" and "1.1.0" kept putting half of SuperScalar in a later release, and they confused readers, the coordinator included. From here on:

- **1.0** means the whole of SuperScalar, as listed in section 2. Nothing smaller is called 1.0.
- **Today's build** is a milestone on the way. This file proposes one name for it (section 1).

**Sources.** The designer's posts are the authority: delvingbitcoin.org topic 1143 posts 1, 16 and 26, and topic 1242 post 1, read first-hand for this file (cited as `1143/n`, `1242/1`). Then our own specifications and design notes: `docs/full-scope/` (all files), `docs/MILESTONE-TEMPORARY.md`, `docs/SLICES.md`, `docs/PLAN.md`, `docs/DESIGN.md` 7 and 16, `docs/MULTI-FACTORY.md`, `docs/SLICE-2-PLAN.md`, `docs/SLICE-3-PLAN.md`, `docs/LIFECYCLE.md`, `docs/design-2026-12/SPARE-LIQUIDITY.md`, `INVERSION-PLACEMENT.md`, `REAL-PAYOUT.md` and `docs/notes/signer-process.md`. superscalar.win and upstream are evidence only.

**Status is read from the code** on `main` at `e0c39c5e` (2026-12-17). It is not taken from the documents. Slice names after Slice 3 (2b, 4a, 4b, 5, 6a, 6b, 7, 9a, 9b) come from the re-slicing proposal, plan draft 5. That proposal is **not in force** past Slice 3 (`docs/SLICES.md`, "The spare"); the names are used because the specifications already use them.

**Time.** This file adds no estimate. Builder-day figures are quoted from `docs/full-scope/README.md` 1, and are marked as quotes. The one date quoted is the "S1 lands" checkpoint of `docs/notes/signer-process.md`.

## Contents

0. In one screen
1. Names
2. Every feature of 1.0: status, needs, gate, place in the order
3. What the designer describes that we have placed nowhere
4. The order: options, what each reworks, and the recommendation
5. What can be built now, in parallel, without conflict
6. The gates
7. Old labels: where they were, what this PR fixed, what is proposed for the specifications
8. Decisions

## 0. In one screen

- **1.0 is the whole of SuperScalar.** Today's build is a milestone. This file proposes calling it **0.9 "Timeout tree"** (section 1).
- **Where the code stands (`main`, 2026-12-17).**
  - Creating a factory works end to end.
  - The cooperative close is merged.
  - The design-2 tree and its end-date payouts are merged, but **switched off in release builds**.
  - The channel and payment engines are merged, but **every member balance is still held at zero**.
  - The tower is merged. The exit engine is merged in core; the forced exit is not yet wired into the program.
  - The cores of payments to the wider Lightning network are merged; their wiring is open in #285.
  - Not started: the separate signing process; renewal (rotation and laddering); shared leaves; sales; the replaceable leaf; the planner for many factories.
- **The order recommended (option C, section 4): specify the whole once, then build in milestone order.** Before rotation's specification is accepted, write and review the specifications for shared leaves, sales and the replaceable leaf. Then rotation, the signer's checks and the exit engine are designed for K ≥ 1 and one timed layer from the start. The build order stays: finish payments and leaving; then renewal; then shared leaves and sales; then the replaceable leaf. Payments and leaving are not delayed, and the core code is not built twice.
- **Four gates are written in here** (section 6):
  - (a) **before any real money**, the separate signing process repeats the creation checks itself. Today the signer is a library inside the wallet program, and every creation check runs in the program.
  - (b) **before a replaceable leaf**, the owner decides how a member with no coin gets through a stalled leaf. Both ideas on the table are ours, not the designer's.
  - (c) **before sales in shared leaves (K > 1)**, coverage for a member with no coin is decided.
  - (d) **before design 2 leaves the test builds**, the owner gives a final go-ahead.
- **Gaps:** section 3 lists 14 things the designer describes, or our own gap tables raise, that no slice or gate yet holds.

## 1. Names

**Proposal (D-roadmap-1):**

| Name | What it means | Replaces |
|---|---|---|
| **0.9 "Timeout tree"** | Today's milestone: the advanceless tree, one member per leaf (K = 1), no sales, end-date payouts on the creation round's outputs, payments inside the factory and to the wider network, leaving alone, the cooperative close. Its public signet binaries are 0.9.x. It is what the designer calls his first version: "The initial SuperScalar was lousy --- it was just laddered timeout trees" (1143/29, as `docs/full-scope/README.md` 5 quotes it). It is sound and safe, but it is not SuperScalar-complete | "1.0.0", "the first release", "1.0" when it meant today's scope |
| **1.0** | The whole of SuperScalar: every row marked "1.0" in section 2, through the release gate of `docs/full-scope/11-release.md` | "1.1.0" (its features are now 1.0), and "1.0.0 + 1.1.0" |
| **After 1.0** | What the owner has placed later: the 127-member stage, the phone client, local multipath (unless section 8, D-roadmap-5, puts it in), the discovery overlay, built-in Tor, watchtower services (mode D), covenant backends | "1.2.0", "later", "after 1.2.0" |

**Why 0.9.** Version numbers then mean what users expect, and 1.0 is the first release fit for real money (`docs/full-scope/README.md` 5, option (a), recommended there). The other options were two names (1.0-core, 1.0-full) and a codename. They are kept in README 5 for the owner. Until the owner chooses, documents say **"the first milestone"** for today's scope and **"1.0"** or **"the real 1.0"** for the whole. Section 7 explains how this PR applies that rule.

Builds between 0.9 and 1.0 that carry 1.0 features are signet test releases. `spec/release.md` (PR #40) names their tags; this file uses only the names above.

## 2. Every feature of 1.0

**Status words:**
- **merged**: on `main`, wired into the program and tested.
- **partly**: some code on `main`; the cell says what is missing.
- **designed**: a design or specification exists, but there is no code.
- **not designed**: neither.

**"Gate"** is what must pass before the feature counts as done. Each feature's own tests (amounts, txids, who can spend) are part of its gate and are not repeated here. Section 6 has the cross-cutting gates. **Order** is the step of section 4's recommended order.

### 2.1 The base: today's milestone, finished

| # | What the person gets | Status on `main` (evidence) | Needs first | Gate | Order |
|---|---|---|---|---|---|
| B1 | **Form a factory**: a host opens a lobby, members join, everyone signs, the host funds last | **merged**: `core/lobby/`, `core/signing/signing.c`, `core/funding/funding.c`, wired by `core/node/` (lobbyslot, signslot, fundslot); program tests `tests/program/` | — | Slice 1's done-when (met) | done |
| B2 | **Every way a factory ends**, including **the cooperative close** ("friendly close") | **merged**: `core/close/close.c`, `close_member.c` (#214), `core/node/closeslot.c`, `program/api_close.c`. The member's amount `b` is 0 while the balance gate holds | — | Slice 1.5's signet run | 1 |
| B3 | **Design-2 trees: every member is paid at the end date E**, the leaf kickoff's output included | **partly**: the builder and checks are in `core/tree/payout.c` and `checks.c`, and the kickoff payout is in (#215). A release member still refuses term 40 (switch S-A, `core/lobby/member.c`), so design 2 runs in test builds only. INTERIM trees are still built (`signslot.c`). **The payout cross-check G43 has no code** (the oracle is open #221) | B9b to B9d (`docs/notes/d2-open.md` 10) | **Gate (d)** before S-A turns; the balance gate | 1 |
| B4 | **Pay and be paid by another member through the host** | **partly**: the engines are merged (`core/channel/`, `core/payment/`; #200 to #202, #206; `core/node/chanpart.c`). Balances are held at zero three ways: S-A, the test-only opening (`GZ_TEST_KINDS`, `chanpart.c`), and the INTERIM gate. Pieces B9b to B9d are not merged; #286 is open | the balance gate, B0-1 to B0-19 (plan draft 5 3; `docs/SLICE-2-PLAN.md`) | Slice 2's done-when; no member balance above `UNPROTECTED_MAX` before the gate closes | 1 |
| B5 | **Protection while away**: a key-less tower answers a cheating host; the idle lock | **partly**: the tower is merged (`core/tower/`, `program/tower/`; #184, #196, #267), and so is the idle lock (#235). **The wallet does not send blobs yet** (`chanpart.c`: "the tower comes with SL2-B7") | SL2-B7 | B0-6; the tower acknowledges before the cap lifts | 1 |
| B6 | **Leave alone**, and **ask the host to close** (`close_request`) and be paid exactly | **partly**: leave alone is in `core/exit/exit_engine.c`, wired by `core/node/exitslot.c`. The host's answer is a pure core, `core/exit/exit_force.c` (S3-1 and S3-2, #266), run only by a regtest driver (MT-72). S3-3 and S3-4 are not started | S3-3, S3-4 (`docs/SLICE-3-PLAN.md` 7) | Slice 3's done-when | 1 |
| B7 | **Pay and be paid across the wider Lightning network** through the host's node; drain out, then walk away (early leave (a)) | **partly**: the quote and arithmetic are in `core/payment/pay_ext.c` (#273), and the host-node port and rules in `core/payment/include/gazpacho/host_node.h` (#279). The payment-engine wiring is open (#285). **No LND adapter** | #285; the adapter; Slices 2 and 3 | Slice 5's done-when | 2 |
| B8 | **Bigger factories**: up to 64 members in the signing engine | **partly**: the engine's ceiling is 64 members (`core/signing/include/gazpacho/sign_ceiling.h`). The node still caps at 32 participants and 64 items (`core/node/internal.h`), and payouts are counted in the size check (`core/tree/terms.c`, `gz_tree_item_count`), so about 10 members fit under design 2. Slice 2b pieces 1 to 3 are merged; #283 is open | Slice 2b's rest | Slice 2b's done-when; the member maximum held at the largest size proven on signet (MT-62) until Slice 7 | 2 |
| B9 | **Find hosts** without being given an address | **partly**: direct query is merged (`core/node/discovery.c`). **Nostr: none** (`program/api.c` reports it off) | `docs/full-scope/07-discovery.md`, design C | Track D; gates the public signet binary | 2 |
| B10 | **The wallet program never holds a signing key** (the separate signing process, S1) | **not built**: designed in `docs/notes/signer-process.md`, draft 4, not yet accepted. `signer/` is a static library linked into every build, release included (MT-67). Section 6 (a) has the details | the note's two reviews; S1-0 to S1-13 | **Gate (a)**; "S1 lands" (2027-04-10 at the latest, quoted from the note) | 2 |
| B11 | **Lobby completeness**: signed seat receipts and removals, signing modes A to C, understudies, invitation-only lobbies, lobby limits, many strangers connecting at once | **not surveyed piece by piece for this file**; owner decisions 16c to 16e, `PLAN.md` | track L (plan draft 5 5) | gates the public signet binary | 2 |
| B12 | **Chain sources and privacy**: Electrum servers, one's own node, compact block filters; one Tor setting | **partly**: two Esplora servers compared (today) | tracks S2 and S3 | S2a, S2b and S3 before the public signet binary; S2c before the main network (`PLAN.md`, "Chain sources") | 2 |

### 2.2 The rest of 1.0

| # | What the person gets | Status | Needs first | Gate | Order |
|---|---|---|---|---|---|
| F1 | **Renewal: rotation and laddering.** The factory is renewed into the next one on a fixed cadence, the member's balance carried over at a stated fee, without going on chain | **designed**: `docs/full-scope/04-rotation-laddering.md`, `docs/design-2026-12/LADDERING-DESIGN.md` draft 2 (unreviewed), with `spec/close.md` reused for tier 2. **Code: none** (only the imported `core/superscalar/src/ladder.c`, which wallet code does not call). Quoted estimate: about 71 builder-days (full-scope README 1) | Slices 1.5 and 3; S1's message set; owner answers on cadence (README 4 Q5) and exit open point 11 (Q6) | 4a: zero balance only, under its guard; 4b: carried balances, after "S1 lands" | 3 |
| F2 | **Leave early, cooperatively**: (a) drain over Lightning and walk away; (c1) `close_request` answered; (c2) a departing output at rotation; (b′) a drained member co-signs a release, so the host need not pay that seat at E | **partly**: (a) in-host and (c1) are B6; (a) to the wider network is B7. (b′) and (c2) are **designed** (`docs/full-scope/01-early-leave.md` 4.3, 4.4), and (b′) still needs its spec. Key handover (b): **out** until revisited at rotation (Q17 (a)). Quoted estimate: about 25 builder-days | (b′): the BIP 327 `DeterministicSign` primitive (4a), the spec (two SAFE reviews) | 4b's regtest set; (b′) refused in K > 1 leaves (6a) | 3 |
| F3 | **Fair warning before the host forces**, and life-cycle notices (kinds 256 to 319) | **partly**: only the `force_notice` encoding (kind 257) exists, in `exit_force.c`, and it is not wired. **No `force_warning`** | `docs/full-scope/09-host-notices.md` spec; PR #205's H6 | B0-11 (the forcing notice) before the cap lifts; the rest with 4b. The lead never delays forcing a failed channel (N-10) | 1 (B0-11), 3 (rest) |
| F4 | **The host side of waking**: the host serves wake-up registrations so that a phone client can follow | **designed**: `docs/full-scope/08-phone-wake.md`. **Code: none.** Quoted estimate: about 10 builder-days | owner: confirm Q16 (a), desktop first | Slice 7 | 5 |
| F5 | **Shared leaves (K > 1)**: several members share one leaf and the host's liquidity stock, each sees a covered amount and may hold several channels | **designed**: `docs/full-scope/02-liquidity-sales.md` 4; `REAL-PAYOUT.md` I1 and I2. **Code: none**: every check fixes K = 1 (MT-14 and its group) | the 6a spec: `spec/sale.md`, and `spec/close.md` and LADDERING amended for K > 1; C-1, C-15, C-16; OD-40 | **Gate (c)**; 6a's done-when (a K = 2 close paying each member to the satoshi) | 4 |
| F6 | **Buy receiving room (liquidity sales)**: a member buys inbound room from the host's stock, and it appears as a new channel | **designed**: `docs/full-scope/02-liquidity-sales.md`. **Code: none.** Quoted estimate: about 68 builder-days for 02 (F5 and F6 together) | F5; F1's carried-balance check (4b); OD-40 | **Gate (c)**; 6b's done-when | 4 |
| F7 | **A replaceable leaf (one timed layer)**: the leaf's state can be replaced in place, so sales can go on between renewals when the stock runs short | **designed**: `docs/full-scope/03-timed-levels.md`, with `REAL-PAYOUT.md`'s rows. **Code: none** beyond the imported `dw_state.c`. Quoted estimate: about 64 builder-days. In 1.0 **only conditionally** (README 1.1); plan draft 5 recommends it out; this file recommends it in, built after 6b, for the owner to decide (D-roadmap-4) | F5, F6; TLV-3, TLV-8 specified; owner answers A, C, D (`REAL-PAYOUT.md` 10) | **Gate (b)** | 5 |
| F8 | **Many factories at once, rolling forward**: a member holds factories with several hosts, and a standing rule moves its balance out of an ending factory, over Lightning, before the end | **designed**: `docs/full-scope/12-many-factories.md` draft 1 (9a in full; 9b placed); `docs/MULTI-FACTORY.md` draft 1. **Code: none** (`sim/` has no F12 invariants yet). The README's quoted totals exclude it; its own estimate is quoted there as about 65 to 90 builder-days | 9a: nothing outside it. 9b: 9a, 4b and Slice 5 | 9a: F12's simulator run; 9b: its signet run | 9a in 2; 9b in 5 |
| F9 | **Payouts to a fresh address per factory** (derived payout addresses, owner decision 6) | **not designed** (MT-34: "not yet designed, not scheduled"). Plan draft 5 places it in 4b as F11 | a design note | 4b's test: two factories' payouts go to two addresses | 3 (D-roadmap-9) |
| F10 | **64 members on signet** | **partly** (B8). 127 members: after 1.0 | 2b, 3, 6a, 4b | Slice 7's signet run; it lifts the interim maximum | 5 |
| F11 | **Fees as the host's terms**: per payment, an optional joining fee, a move fee at renewal, a sale price | **partly**: per-payment fee terms exist (`spec/terms.md` types 66, 68; 0 on signet). The move fee is in `LADDERING-DESIGN.md` 9 and 12's terms; the sale price in 02 C-7 | owner: the sale price (README 4 Q9) | with F1, F6 and track L | 3, 4 |
| F12 | **The release gate**: an outside audit, reproducible and signed builds, a bug bounty, legal advice before anyone hosts on the main network, the watch-interval disclosure and a default tower | **partly**: mainnet is refused (`program/options.c`, `pchain.c`). Release engineering is draft #40. Quoted estimate: about 92 to 102 builder-days (README 1) | all of the above | `docs/full-scope/11-release.md` 5.3 (RG1 to RG20) and **gate (a)** | alongside, from now |

**Out of 1.0 by the owner's or the designer's word** (unchanged here):
- covenant backends (the designer: "covenants will not achieve consensus in practice", 1143/1);
- key handover (until revisited at rotation);
- one-member sales ("pointless", 1242/1);
- the 127-member stage, the phone client, the discovery overlay, built-in Tor and watchtower services (mode D), all after 1.0.

## 3. Placed nowhere

These are things the designer describes, or that our own gap tables raise (`docs/LIFECYCLE.md` 5, `docs/MILESTONE-TEMPORARY.md`). None has a slice, a gate, or a decision that rules it out. Each needs one line from the coordinator: a place, or "out, because ...".

| # | Item | Source | Why it matters | Proposed place |
|---|---|---|---|---|
| G1 | **Grouping members by the hours they are online**, so that leaf partners are online together | 1242/1 ("group clients by typical online hours"; high-uptime clients in higher-arity nodes) | In K > 1 leaves a sale needs the leaf's partners online; mixing time zones makes sales stall | 6a's spec, where the tree's placement order is set (`docs/DESIGN.md` 7: "members are placed in an agreed order, host first") |
| G2 | **Splicing inside a factory**: `PLAN.md`'s old 1.1.0 row listed "splicing and channels opened on demand" | the designer: "it is not safe to use internal splicing inside offchain mechanisms" (1143/16) | Plan text that contradicts the designer | Take it out of 1.0 (D-roadmap-6). Each sale opens a new channel instead (`docs/DESIGN.md` 7) |
| G3 | **The burn transaction on the stock** (1143/16's wide leaf) | MT-49 marks "no burn" as first-milestone only, but names nothing that replaces it | 1242/1's pseudo-Spilman leaf supersedes it. 02 C-1 (no host-alone path on the stock) removes the race it answered | Record "superseded by 02 C-1" in 6a's spec; no build |
| G4 | **The host's design-2 recovery**: sweeping its commitment outputs and the spare before E | `docs/LIFECYCLE.md` gap E5; `spec/exit.md` open point 40 | It is how a host gets its coins back under design 2; INTERIM's P5 must not survive | A piece beside `d2:H2`, before INTERIM is retired (MT-09) |
| G5 | **The restore gap scan** (`spec/exit.md` 3.4), so RD2-12 can run | `docs/LIFECYCLE.md` gap 14 | A restored wallet finds its coins | The balance gate's restore item (row 165), or Slice 3 |
| G6 | **Per-member capacities** | `spec/terms.md` open point 6; `SPARE-LIQUIDITY.md` ("not scheduled") | Different members want different room | 6a's spec (decide in or out) |
| G7 | **Derived payout addresses** (F9) | MT-34: "not yet designed, not scheduled" | Privacy across factories | Design note; build in 4b, as plan draft 5 has it |
| G8 | **Local multipath across one member's channels** | MT-71 says removed at 6a; `full-scope/README.md` 1.1 says "later" | The two documents disagree | D-roadmap-5 |
| G9 | **A monthly subscription and a charge at each move** | 1242/1 ("a fixed monthly subscription fee"; "including charges for the transfer") | The designer's business model for the host | Kept out by decision (seats free; `docs/LIFECYCLE.md` 5, "Fee"); the move fee (`LADDERING-DESIGN.md` 9) is where it would sit. Confirm at 4a's spec |
| G10 | **Swap-out, and the swap-based mutual exit** | 1242/1 (mutual exit by swap); owner decision 4 | A member leaves to its own coins without on-chain help from the host | OD-11 in plan draft 5: an outside service in 1.0. Not in any repository document as a decision: record it |
| G11 | **Moving a member to another host's factory** at the end | 1242/1 ("to another LSP") | Part of rolling forward | 9b (paths across hosts): placed, listed here only to confirm |
| G12 | **PTLCs in place of HTLCs** | 1242/1 ("and in the future, PTLCs") | A future upgrade | After 1.0; record it in `PLAN.md`'s after-1.0 list |
| G13 | **`channel_factory_identifier` in `open_channel`**, the designer's BOLT extension | 1242/1 | The road to a Lightning standard | `PLAN.md`, "Towards a Lightning standard": after 1.0 |
| G14 | **`docs/TESTING.md` is out of date** ("no regtest") | `docs/LIFECYCLE.md` 5 | Readers are misled | A docs PR |

The private gaps register (G1 to G47) is not copied into the repository. Plan draft 5's appendix B places its items.

## 4. The order

### 4.1 What is fixed whatever the order

- **Finish the base first** (section 2.1): Slice 2 with its balance gate, Slice 3, then Slices 2b and 5. Payments and leaving alone carry no K > 1 assumption that later work has to undo, so finishing them first throws nothing away.
- **Planned throw-away, in every option.** These were always temporary. Each is marked in `docs/MILESTONE-TEMPORARY.md`, and none is "built twice" by choice:
  - INTERIM trees, their host-only timeouts and recovery (P5);
  - the signer's INTERIM sweep range (MT-68);
  - the zero-balance gate's INTERIM branch;
  - the stand-in tree hold (MT-54) and the stand-in payment stop (MT-58);
  - spare rule 0 (MT-55).
- **Renewal before sales is an economic order, not a safety one** (plan draft 5 6). Rotation needs the close and Slice 3's fallback exit. Sales need rotation's carried-balance check only for K > 1 rotation with balances (6b).
- **The signer gates the late slices.** 4b and 6a wait for "S1 lands" in every option, because both add round purposes or items the signer must check (`docs/notes/signer-process.md` 5.10, P-1: an unchecked purpose is refused).

### 4.2 The options

**Option A: milestone first, then 1.0 features one by one** (plan draft 5's order). 2 → 3 → 2b → 4a (zero balance) → 4b → 6a (in parallel with 4b) → 6b → the timed layer, if it is in, after 6b → 7 → 9b. Slice 5 runs beside 4a; 9a runs from March.
- **Reworked:**
  - rotation's member checks and the signer's purpose-5 check (P-1c) are written for one-member leaves, then extended for stock outputs (6a: K > 1 close and zero-balance rotation; 6b: K > 1 rotation with balances);
  - the exit and payment engines' one-channel-per-member assumption (MT-57, MT-71) is reopened in 6a;
  - #215's payout invariant is replaced by I1 + I2 (OD-40);
  - SIGNING-64's counts are redone for K > 1 (MT-61).
  - **If the timed layer comes after 6b,** the sale steps, the stock payouts (nSequence 1 → W under a timed leaf), coverage over every version and the member's checks are specified twice and audited twice. Plan draft 5 says this itself (its section 4, "The timed layer").
- **Thrown away:** only the planned throw-away above.
- **Risk:**
  - lowest near-term risk;
  - the full experience arrives last, and the replaceable leaf, last in line, is the item most likely to be cut;
  - the extensions to rotation are SAFE changes to code already audited, so audit B must re-check them.

**Option B: shared leaves before renewal.** 2 → 3 → 2b → 6a (shared leaves, no sales) → 4a/4b (rotation built for K ≥ 1) → 6b → the timed layer.
- **Reworked:** less of rotation, which is born K ≥ 1. But 6a's tree-builder work overlaps 2b's signing-engine rewrite in the same files (`core/tree`, `core/signing`), so 6a in effect waits for 2b to finish.
- **Thrown away:** nothing beyond the planned set.
- **Risk:**
  - **renewal, which the designer makes the heart of SuperScalar (laddering, 1242/1), comes later**, and so does the host's cheapest way to keep a factory going;
  - OD-40 (and OD-41 if it applies) must be answered before rotation can start;
  - 6a waits for "S1 lands" anyway, so rotation slips behind S1 too;
  - more SAFE code before the first audit phase, so audit A grows.

**Option C, recommended: specify the whole once, then build in milestone order** (D-roadmap-3).
- Write and review, **before 4a's spec is accepted**:
  - `spec/sale.md` (6a, 6b);
  - `spec/close.md` and LADDERING amended for K > 1;
  - the (b′) release;
  - the timed layer's spec (03, with REAL-PAYOUT's rows) **if the owner takes it in**;
  - 12's planner.
- Rotation's spec, the signer's purpose table and the exit engine's interfaces are then designed for K ≥ 1 and one timed layer from the start. Build in option A's order.
- **Reworked:** little. K > 1 and the timed layer are additions to interfaces that already expect them, not changes to audited checks. Plan draft 5 itself recommends moving the timed layer's spec next to 6a's and 6b's ("moved, not added", its option (c)).
- **Thrown away:** only the planned set.
- **Risk:**
  - spec work comes before code that would teach us something: rotation lessons at K = 1 may force a re-review of the K > 1 specs;
  - three owner answers are needed sooner: the timed layer in or out (D-roadmap-4), OD-40, and REAL-PAYOUT question A if the layer is in;
  - more SAFE spec reviews at once.

**Option D: the replaceable leaf early, before sales** (plan draft 5's option (d)).
- **Reworked:** least, in theory.
- **Risk:**
  - plan draft 5 estimates it moves 6b, 7, 9b and audit B by about two to three months (quoted);
  - it shares 6b's files, so the two cannot run in parallel;
  - its trigger (stock running out) cannot be measured on signet first;
  - it needs four owner answers (OD-4; A, C and D of `REAL-PAYOUT.md` 10) before it can start.
- **Not recommended.**

### 4.3 The recommended order, step by step

| Step | Build | Specify alongside | Gate at the end of the step |
|---|---|---|---|
| 1 | Slice 2 with the balance gate (B0-1 to B0-19), B9b to B9d, SL2-B7 (the tower's blobs), Slice 3 (S3-3, S3-4) | the K > 1, sale, (b′), notices and timed-layer specs (option C); `docs/notes/signer-process.md` accepted | **(d)** before B9b; the balance gate before the cap lifts |
| 2 | Slices 2b and 5; S1 (the separate signer); tracks D, L, S2, S3; 9a (planner and simulator) | 4a's spec (LADDERING PR 1 to 4, `move.md`), written for K ≥ 1 | "S1 lands", with S1-9a and S1-9b; the public signet binary's gates |
| 3 | 4a (rotation at zero balance), 4b (carried balances, (b′), (c2), notices, F9) | — | **(a)** ready; 4b's signet set |
| 4 | 6a (shared leaves, no sales), 6b (sales) | — | **(c)** before 6b signs a K ≥ 2 sale |
| 5 | The timed layer, if it is in; Slice 7 (64 members, host-side waking); 9b (live moves) | — | **(b)** before any timed leaf is signed |
| 6 | Release gate: audit B, the G17 soak, Guix, RG1 to RG20 | — | **(a)** and 11's gate; the owner's switch to the main network |

## 5. What can be built now, in parallel, without conflict

"Without conflict" means no file that open work is rewriting. Today's hot files are:
- `core/signing` (2b, #283);
- `core/node/chanpart.c` and `core/tree` (B9b to B9d, #286);
- `core/payment` (#285);
- `core/node/lobbyslot.c` (2b, track L).

| Work | Lane | Files | Conflict to watch |
|---|---|---|---|
| **Specifications for option C:** `spec/sale.md`, `close.md` and LADDERING for K > 1, the (b′) release, 09's notices and `force_warning`, the timed layer (if in), F9's design note | SAFE (specs touching money; two reviews each) | `spec/`, `docs/` | none in code; settle G1, G3 and G6 at the same time |
| **S1, the pieces with new files:** the codec (S1-4), the process (S1-5), state (S1-7) | SAFE | `signer/client/`, new codec files | S1-1 and S1-2 touch `core/signing` and `program/keys.c`; order S1-2 before 2b's engine rewrite (D-s1design-24) |
| **9a: the planner and F12 in the simulator** | SAFE | new planner files; `sim/` invariants | none; keyless and pure |
| **Track D: Nostr listings** | FAST (SAFE where it changes the pre-join checks) | `ports/net`, the discovery API | lobby files: wait for 2b's lobby part |
| **The LND adapter for Slice 5** | SAFE | a new port | #285 for the engine side |
| **Track S2: Electrum, own node, compact filters** | SAFE | `ports/chain` | none known |
| **Release track:** #40, SC-1, the disclosure process, Guix | FAST | `tools/`, CI, `spec/release.md` | none |
| **BIP 327 `DeterministicSign` in `signer/`**, with vectors | SAFE | a new signer file | write it to the S1 message set (`signer-process.md` 5.4) |

## 6. The gates

### 6.1 Gate (a): before any real money, the signing process repeats the creation checks itself

**The rule.** No coin of real value is placed in a factory until a separate signing process holds every key and itself repeats the creation checks. Then a hacked wallet program cannot get a bad factory signed. This is S1-9a and S1-9b of `docs/notes/signer-process.md` (11), the purpose table and P-1a of its 5.10, and the removal of MT-69 and MT-70.

**What runs where today** (`main` at `e0c39c5e`, read in code):

| Item | Today |
|---|---|
| Processes | **One.** `signer/` is a static library (`gazpacho_signer`), linked by `program/CMakeLists.txt` into every build, the release build included (MT-67). There is no client library, no socket and no `--gz-signer` mode. The only fork is the key-derivation helper (`ports/storage/crypto/sc_kdf.c`) |
| Creation-round signatures | Made by `core/signing/signing.c`, in the wallet program, with the engine's own factory key pair. The signer's `gz_sg_round_open`, `gz_sg_nonce` and `gz_sg_partial` answer `GZ_SG_E_NOT_YET` (`signer/signer.c`) |
| The creation checks C1 to C11 (`spec/safety-rule.md`) | **All in the wallet program:** `core/tree/checks.c` (C1, C2, C5 to C8a, C10), `core/signing/signing.c` (C6, C7, C10), `core/node/fundslot.c` and `zbgate.c` (C4, C11), and the payout check in `core/tree/gate.c` |
| What the signer library does check | `gz_sg_tree_hold` (`signer/hold.c`; #259, #282) rebuilds the design-2 tree and payouts itself and checks the terms' and proposal's signatures and its own key, **but only to guard a channel bind after creation**, not the creation signatures. It takes the signed `round_id` from the node (MT-69). The host signer signs any well-formed `round_propose` (`signer/policy.c`; MT-70) |
| Consequence | A compromised wallet program can sign a creation round, or have the host sign a proposal, for a tree the member never agreed to. Every check that would stop it lives in the same process as the compromise |

**What must pass, all of it:**
- S1-0 to S1-13 merged, with S1-9a (INTERIM creation, the close, record decoding) and **S1-9b** (the design-2 creation rebuild inside the signer, on #243's TH-1 builder);
- MT-69 removed: the signer records the `round_id` it signed;
- MT-70 removed: the host signer signs only a proposal it rebuilt from its own terms;
- MT-67 removed: the release build links only the client, and `program_release_build` asserts it;
- MT-66 removed for host servers: the signer service;
- tests SP-1 to SP-23 run both ways (`signer-process.md` 10). SP-10 is the outcome test: a program that hands the signer a tree whose leaf pays the host gets no nonce or partial signature, and the member's output is unchanged to the satoshi;
- the mutants of 10.4 (`sg-c1-skip`, `sg-purpose-default-allow`, …) killed;
- audit phase A covering `signer/`.

**Earlier than real money.** The documents already make S1-9b and the host's steps balance-gate items (MT-69, MT-70: "allowed only while the zero-balance gate keeps every member at zero"). So no signet member balance above zero is allowed before them either. Gate (a) adds the rest of S1 before the main network.

### 6.2 Gate (b): before a replaceable leaf, the owner decides how a member with no coin gets through a stalled leaf

**The problem.** In a timed leaf, a host can publish the leaf kickoff and stop. A member with no on-chain coin then cannot push the newest state in a fee spike (`REAL-PAYOUT.md` 2, 10).

**The designer's answer is deterrence only:** the stall must gain the host nothing (1143/13:40; the burn, 1143/16). The two ideas that also get a coinless member paid **are ours, not the designer's:**
1. a **member-keyed bump output** on every leaf version, with a higher fee on each newer version and a relative lock W on the payouts below. It costs host stock (question C, `key_bump_rate`);
2. a **floor payout** on the kickoff output, valid d_max + W after it. This departs from 1242/1:692, which puts no end-date branch on a kickoff output.

**The gate:** the owner answers `REAL-PAYOUT.md` 10 question A (plan draft 5's OD-42), with C (`key_bump_rate`) and D (W). Until then **no timed leaf is signed** (fail closed). Draft PR #290 ("get unstuck") is related work, for today's tree.

### 6.3 Gate (c): before sales in shared leaves (K > 1), coverage for a member with no coin

- **E (OD-40):** may #215's payout invariant be replaced, for 1.0 only, by I1 (no credit above coverage without the member's own coin) plus I2 (no payout valid before the state it competes with)? As written, the invariant refuses every K ≥ 2 sale (`REAL-PAYOUT.md` F-1).
- **B (F-2, OD-41):** may coverage leave out a frontier that pays nothing by E but that nothing else can spend? This matters only without gate (b)'s floor. The default until answered is no: coverage is counted by E, so every sale to a coinless member needs the member's own reserve coin.
- **C-1 and C-15 in `spec/sale.md`:** no host-alone path on any stock output; one successor txid per stock output for life.

**Tests:** RP-11, R-SA-6, and a member refusing credit above its coverage, with amounts asserted.

**Until the gate passes,** 6b signs no K ≥ 2 sale.

### 6.4 Gate (d): before design 2 leaves the test builds, the owner's final go-ahead

**Today** a release member refuses term 40, design 2's terms record (switch S-A, `core/lobby/member.c`; `docs/notes/d2-open.md` 10). Design-2 lobbies form only in test builds.

**B9b turns that switch.** Design 2, its payouts, the kickoff payout and the exit-fee rule all rest on the tentative decisions of 2026-12-07 and after.

**The gate:** before the B9b PR that lets a release member accept term 40 merges, the owner confirms those decisions as final in writing, and the B9b PR body cites that confirmation. Without it, S-A stays as it is.

### 6.5 Gates already in force (not changed here)

- the balance gate, before `UNPROTECTED_MAX` lifts in any run (`docs/SLICE-2-PLAN.md`; plan draft 5 3);
- the public signet binary's gates (plan draft 5 5, track R);
- `docs/full-scope/11-release.md` 5.3, RG1 to RG20, before the main network, with legal advice before anyone hosts there (`PLAN.md`, "Steps towards real funds").

## 7. Old labels

**The rule applied in this PR** (D-roadmap-2):
- In plain documents, "1.0.0", "the first release" and "1.0" meaning today's scope become **"the first milestone"**.
- "1.1.0" becomes **"1.0"** (or "the real 1.0" where a reader could confuse it).
- "1.2.0" and "after 1.2.0" become **"after 1.0"**.

The neutral words do not presume the owner's choice of name. When the owner chooses, one search and replace of "the first milestone" finishes the job.

**Not touched:**
- the specifications, which are normative (section 7.2);
- `docs/KNOWLEDGE-BASE.md` and `docs/design-2026-12/KICKOFF-PAYOUT.md`, which job kbsources is editing;
- historical records (`docs/RECORD.md`, `docs/history/`, `docs/specs-history/`, `docs/reviews/`, `docs/handoff/`), which quote what was said at the time;
- the generated and HTML pages (`docs/handbook.html`, `design.html`, `questions-*.html`).

### 7.1 Fixed in this PR (plain documents)

The full list, file by file, is in the PR body. The `[MILESTONE-ONLY]` markers MT-35 (`docs/DESIGN.md` 16), MT-38 (`docs/SLICES.md`) and MT-39 (`docs/PLAN.md`) marked the old release names in those places. The names are gone, so the three markers and their rows in `docs/MILESTONE-TEMPORARY.md` are retired. MT-03 and MT-28 stay: they mark the specifications.

### 7.2 Proposed for the specifications (normative; not edited here)

`spec/PROTOCOL.md` 14 already says that "1.0.0" in the specifications means the first milestone. The proposal: in each specification's next reviewed pass, replace the labels by the same rule, keeping MT-03 and MT-28 until then. The places are listed in the PR body, by file and line.

## 8. Decisions

- D-roadmap-1 [OPTIONS] The name of today's milestone — designer: his first version was "just laddered timeout trees" (1143/29); `full-scope/README.md` 5 offers 0.x numbering, two names, or a codename, and recommends 0.x with "0.9 Timeout tree" — options: (a) 0.9 "Timeout tree", 1.0 for the whole; (b) 1.0-core and 1.0-full; (c) a codename — choice: (a), because version numbers then mean what users expect and 1.0 is the first release fit for real money; documents use "the first milestone" until the owner chooses — revisit when the owner answers.
- D-roadmap-2 [OPTIONS] How to fix plain documents before the owner picks the name — options: write "0.9" now; write the neutral "the first milestone" and "1.0"; wait — choice: the neutral words, since the owner has already said 1.0 is the whole (2026-12-09, 2026-12-17) and the neutral words do not presume the name; MT-35, MT-38 and MT-39 are retired with the labels they marked — revisit if the owner prefers to keep "1.0.0" until the renaming.
- D-roadmap-3 [OPTIONS] The build order — plan draft 5: milestone first, the timed layer recommended out, its spec moved earlier only if it is taken in — options: A milestone first; B shared leaves before renewal; C specify the whole once, build in milestone order; D the replaceable leaf before sales — choice: C, because it keeps payments and leaving first, avoids specifying and auditing the sale steps twice, and leaves renewal where the designer's economics put it — revisit if the K > 1 specs cannot be accepted before 4a's spec is due, or if the owner wants shared leaves in the first public signet binary.
- D-roadmap-4 [UNCLEAR] The replaceable leaf (one timed layer) in 1.0 — owner Q21 (a): "at most one timed layer"; full-scope README 1.1: conditional, if signet shows stock running out; plan draft 5: recommended out; the owner, 2026-12-17: "the full superscalar experience by v1.0" — options: (a) out; (b) in, specified with 6a and 6b, built after 6b; (c) in, built before 6b — choice: recommend (b), because the owner's 2026-12-17 words ask for the full experience and (b) costs no extra specification under option C, while (c) puts about two to three months on the critical path (plan draft 5's estimate, quoted); the decision is the owner's (question 2 of the summary). Until answered, option C specifies it and gate (b) keeps it unsigned — revisit at the owner's answer, or if signet shows the stock never runs short between renewals.
- D-roadmap-5 [UNCLEAR] Local multipath — MT-71 says it is removed at Slice 6a (sales give a member several channels); `full-scope/README.md` 1.1 says "later"; the designer: needed once a member holds several channels (1242/1, as `spec/payment.md` PW-D8 cites) — options: in 1.0 with 6a; after 1.0 — choice: none here; listed as gap G8 for the 6a spec step to settle. Fail closed until then: one channel per payment, with the limit shown — revisit at 6a's spec.
- D-roadmap-6 [DEVIATION] Splicing inside a factory — the designer: "it is not safe to use internal splicing inside offchain mechanisms" (1143/16); `PLAN.md`'s old 1.1.0 row listed splicing — options: keep it in 1.0; drop it — choice: proposed out of 1.0 (the `PLAN.md` row now says so and points here); sales open new channels instead (`DESIGN.md` 7) — revisit if a splice design is found that a sockpuppeted party cannot invalidate.
- D-roadmap-7 [OPTIONS] What "design 2 leaves the test builds" means for gate (d) — options: B9b's switch S-A (a release member accepts term 40); B9d's switch (balances on); the public signet binary — choice: S-A at B9b, the first point at which a release program can join a design-2 factory, so the owner's confirmation comes before any release user meets design 2 — revisit if the owner names another point.
- D-roadmap-8 [UNCLEAR] Grouping members by online hours (1242/1) is placed nowhere — options: 6a's spec; after 1.0; out — choice: proposed for 6a's spec (gap G1), because K > 1 sales depend on leaf partners being online — revisit at 6a's spec.
- D-roadmap-9 [UNCLEAR] Derived payout addresses are "not yet designed, not scheduled" (MT-34), while plan draft 5 places them in 4b — options: 1.0 (4b); after 1.0 — choice: 1.0, in 4b, as owner decision 6 staged them right after the first milestone; a design note is needed first (gap G7) — revisit if the owner keeps one payout address for 1.0.
