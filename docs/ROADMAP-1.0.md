# Roadmap to 1.0: the whole of SuperScalar

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Docs only, 2026-12-17 (job roadmap); refreshed 2026-12-18. **SAFE lane, docs only: it changes no spec rule, amount or check.** It orders work and names gates. The specifications in `spec/` govern; where this file and a specification differ, the specification wins and this file is corrected.

**Why this file exists.** The owner, 2026-12-09: "the real 1.0 is all the features honestly". The owner, 2026-12-17: "i hate that we are not doing the full superscalar experience by v1.0 ... think in terms of building the whole of this all out properly for v1.0". The old labels "1.0.0" and "1.1.0" kept putting half of SuperScalar in a later release, and they confused readers, the coordinator included. From here on:

- **1.0** means the whole of SuperScalar, as listed in section 2. Nothing smaller is called 1.0.
- **Today's build** is a milestone on the way. This file proposes one name for it (section 1).

**Sources.** The designer's posts are the authority: delvingbitcoin.org topic 1143 posts 1, 16 and 26, and topic 1242 post 1, read first-hand for this file (cited as `1143/n`, `1242/1`). Then our own specifications and design notes: `docs/full-scope/` (all files), `docs/MILESTONE-TEMPORARY.md`, `docs/SLICES.md`, `docs/PLAN.md`, `docs/DESIGN.md` 7 and 16, `docs/MULTI-FACTORY.md`, `docs/SLICE-2-PLAN.md`, `docs/SLICE-3-PLAN.md`, `docs/LIFECYCLE.md`, `docs/design-2026-12/SPARE-LIQUIDITY.md`, `INVERSION-PLACEMENT.md`, `REAL-PAYOUT.md` and `docs/notes/signer-process.md`. superscalar.win and upstream are evidence only.

**Status is read from the code** on `main` at `e0c39c5e` (2026-12-17), re-checked at `4bcea43b` (the same day, after #283 merged). **Refreshed 2026-12-18** against `main` at `c70275c8` (after #324 merged) and the open pull requests of that day: status lines only, plus the owner's milestone name and build order. It is not taken from the documents. **Refreshed 2026-12-21** against `main` at `8e787166` (after #221 merged), with every pull request's state checked on GitHub. That pass covers the status lines, the balance gate's list (now `docs/SLICE-2-PLAN.md` 0.1), SN-5, 0.9's done-when (1.1), the placement of every open item (3 and 4.6) and the status by phase (4.0). It acts on the 2026-12-21 plan audit (decisions D-planfix-1 to D-planfix-13, section 8). **Owner decisions of 2026-12-17** (the build order, solo leaves as the first stage of shared leaves, and the ten-step plan to Slice 2 on signet) are in section 4. Section 2.3 lists what rests on pull requests not yet merged. Slice names after Slice 3 (2b, 4a, 4b, 5, 6a, 6b, 7, 9a, 9b) come from the re-slicing proposal, plan draft 5. That proposal is **not in force** past Slice 3 (`docs/SLICES.md`, "The spare"); the names are used because the specifications already use them. **Slice-audit pass, 2026-12-23** (job slicehomes, against `main` at `87e131e0`; `docs/MILESTONE-PLAN.md` 27): Slice 1's "(met)" is corrected to "partly" (section 1.1 item 1, B1), and S2a, S2b, S2c and S3 are defined (B12). The two PROPOSED rows of 4.6 are OPEN rulings 107 and 108 of the milestone plan.

**Time.** This file adds no estimate. Builder-day figures are quoted from `docs/full-scope/README.md` 1, and are marked as quotes. The one date quoted is the "S1 lands" checkpoint of `docs/notes/signer-process.md`.

## Contents

0. In one screen
1. Names
2. Every feature of 1.0: status, needs, gate, place in the order
3. What the designer describes that we have placed nowhere
4. The order: decided by the owner on 2026-12-17, the ten-step plan to Slice 2 on signet, and what is still a proposal
5. What can be built now, in parallel, without conflict
6. The gates
7. Old labels: where they were, what this PR fixed, what is proposed for the specifications
8. Decisions

## 0. In one screen

- **1.0 is the whole of SuperScalar.** Today's build is a milestone, named by the owner **0.9 "Timeout tree"** (section 1). There is no "1.1".
- **Where the code stands (`main`, 2026-12-18).**
  - Creating a factory works end to end.
  - The cooperative close is merged.
  - The design-2 tree and its end-date payouts are merged, but **switched off in release builds**.
  - The channel and payment engines are merged, but **every member balance is still held at zero**.
  - The tower is merged. The exit engine is merged in core; the forced exit is not yet wired into the program.
  - Payments to the wider Lightning network are merged in the payment engine (#285); there is no LND adapter yet.
  - Solo leaves: the spec is merged (#309), and so are pieces 1 to 3 (#320, #332). The regtests of piece 3 are open (#334).
  - The separate signing process: its note's draft 5 is merged (#305), and so is A1a part 1 (#316). Part 2 is open (#329).
  - Not started: renewal (rotation and laddering); shared leaves; sales; the replaceable leaf; the planner for many factories.
- **The build order is decided** (owner, 2026-12-17): **payments, safe exits, renewal, then receiving room, with JIT channels a rare fallback, then shared leaves and liquidity sales.** After renewal comes **one receiving-room phase: JIT channels first, then shared leaves and sales** (owner, 2026-12-17). Every wallet and host supports JIT and the wallet shows it, but it stays a rare fallback that only adds receiving room (it does nothing for a stuck exit step or payout); shared-leaf balances are meant to replace it. One part of this file is still a proposal: write the specifications for shared leaves, sales and (if the owner takes it in) the replaceable leaf before rotation's specification is accepted, so that rotation is designed for shared leaves from the start (D-roadmap-3).
- **Solo leaves are the first stage of shared leaves, not a separate mode** (owner, 2026-12-17). A solo leaf holds one member, its channel directly on the tree's last transaction; a shared leaf holds several members and a real spare (a pot of the host's money) that the host sells receiving room from. 1.0 is shared leaves with a real spare, and every leaf slot in the tree must be able to hold either kind. **The owner took the solo leaf on 2026-12-17** (question 1, as #309 records it): the study is merged (#295), and so is the solo tree's spec (#309), with a slot's kind fixed at creation.
- **The owner approved a ten-step plan to Slice 2 on signet** (section 4.2): the solo decision; experiment E1; the tree's spec, then its code; the payment-rescue decision; the safety checks; the separate signer's own creation checks before any signet member holds a balance; finish design 2; unlock balances in test builds with a full regtest run; the owner's final OK for design 2 to leave test builds; the signet run.
- **Four gates are written in here** (section 6):
  - (a) **before any real money**, the separate signing process repeats the creation checks itself. Its creation checks come earlier still, before any signet member holds a balance (step 6 of the plan). Today the signer is a library inside the wallet program, and every creation check runs in the program.
  - (b) **before a replaceable leaf**, the owner decides how a member with no coin gets through a stalled leaf. Both ideas on the table are ours, not the designer's.
  - (c) **before any shared leaf (two or more members in one leaf)**, coverage for a member with no coin is decided. "Coverage" is how much of a member's balance the tree guarantees to pay it without the member's own on-chain coin.
  - (d) **before design 2 leaves the test builds**, the owner gives a final go-ahead.
- **Status by phase** (4.0): payments, in progress (P-3 to P-10); safe exits, partly built; renewal, receiving room, and shared leaves and sales, not started; release, alongside.
- **Gaps:** section 3 lists 15 things the designer describes, or our own gap tables raise, that no slice or gate yet holds. Other ways to get receiving room, including an on-chain channel opened on demand ("JIT"), are compared in `docs/full-scope/13-receiving-room.md` (#296, merged 2026-12-18). The owner decided JIT's place on 2026-12-17: first in the receiving-room phase, after renewal and before shared leaves.

**Codes used below, glossed once.** *B0-n*: the items of the balance gate, which must all close before any member balance rises above `UNPROTECTED_MAX`, the small amount allowed unprotected. The list is `docs/SLICE-2-PLAN.md` 0.1 (restored 2026-12-21; B0-12, B0-18 and B0-19 are [UNCLEAR] there, treated as open). *OD-n*: an open owner decision in plan draft 5. *MT-n*: a `[MILESTONE-ONLY]` marker, a measure that exists only because of today's build (`docs/MILESTONE-TEMPORARY.md`). *S3-n*, *SL2-Bn*, *S1-n*: numbered pieces of Slice 3, of Slice 2 and of the separate signer. *K*: the number of members in one leaf.

## 1. Names

**Decided by the owner (D-roadmap-1):**

| Name | What it means | Replaces |
|---|---|---|
| **0.9 "Timeout tree"** | Today's milestone: the advanceless tree, one member per leaf (K = 1), no sales, end-date payouts on the creation round's outputs, payments inside the factory and to the wider network, leaving alone, the cooperative close. Its public signet binaries are 0.9.x. It is what the designer calls his first version: "The initial SuperScalar was lousy --- it was just laddered timeout trees" (1143/29, as `docs/full-scope/README.md` 5 quotes it). It is sound and safe, but it is not SuperScalar-complete | "1.0.0", "the first release", "1.0" when it meant today's scope |
| **1.0** | The whole of SuperScalar: every row marked "1.0" in section 2, through the release gate of `docs/full-scope/11-release.md` | "1.1.0" (its features are now 1.0), and "1.0.0 + 1.1.0" |
| **After 1.0** | What the owner has placed later: the 127-member stage, the phone client, local multipath (unless section 8, D-roadmap-5, puts it in), the discovery overlay, built-in Tor, watchtower services (mode D), covenant backends | "1.2.0", "later", "after 1.2.0" |

**Why 0.9.** Version numbers then mean what users expect, and 1.0 is the first release fit for real money (`docs/full-scope/README.md` 5, option (a), recommended there). The other options were two names (1.0-core, 1.0-full) and a codename. They are kept in README 5 as history. The owner chose 0.9 "Timeout tree"; nothing is called "1.1". Plain documents say **"the first milestone"** (that is, 0.9) for today's scope and **"1.0"** or **"the real 1.0"** for the whole. Section 7 explains how this PR applies that rule.

Builds between 0.9 and 1.0 that carry 1.0 features are signet test releases. `spec/release.md` (PR #40) names their tags; this file uses only the names above.

**What 0.9 contains (C5 of the 2026-12-21 audit).** 0.9 is build-order steps 1 and 2 (4.4): payments and safe exits, with Slices 2b and 5, the separate signer's creation checks, and the public signet binary's tracks. **Renewal (4a, 4b; `PLAN.md` M4) is not in 0.9.** `docs/PLAN.md`'s first-milestone row and `docs/full-scope/README.md` 5 follow this. [UNCLEAR] D-planfix-3: the name quotes the designer's "just laddered timeout trees", which includes laddering. The name is the owner's, and the scope here follows the owner's 0.9 row above, which has no renewal.

### 1.1 0.9's done-when (written 2026-12-21)

0.9 had no done-when (C6 of the audit). It is written here from the 0.9 row above and the slices it contains. It adds no rule; each line points to a done-when or gate already written. **0.9 is done when all of these hold, on signet, through the interface (walkthrough) and through the local API (automated):**

1. **Form a factory and the idle lock:** Slice 1's done-when and the idle lock's (`docs/SLICES.md`). **Slice 1's done-when is partly met, not met** (corrected 2026-12-23 by the slice audit, D-slicehomes-1; brought up to date with `docs/notes/integration.md` 11, 2026-12-23; G1 and G3 closed 2026-12-24). What was run: two signet runs that formed a factory with one host and three members, on 2026-11-25 and 2026-12-01 (`docs/notes/integration.md` 6 and 8). Both drove `gazpacho-test` through `--test-commands` on standard input. In the second, a member whose conditions failed refused and was never seated, and this was seen in the logs. In CI, a browser test drives four `gazpacho-test` processes through their own interfaces as far as the ready check, with no chain, and the host is seen to show a member's refusal (`tests/web/multiprocess.spec.mjs`). Then, on regtest (`docs/notes/integration.md` 11): through the local API alone, a host and three members form two factories in a row on the same processes and a fourth member is refused with the API's reason (`program_slice1_life`), and every process shows each live factory, its funding confirmations and its tree through the API, before and after a restart (`GET /factories`, 16.1; G1 and G3 closed 2026-12-24). The same walkthrough clicked in the interface on regtest forms both factories, shows both refusals on screen, and every seated party's screen shows the lobby, the tree and the confirmation, also after a restart (`program_slice1_walkthrough`). What was not run: a factory formed on signet **by following the walkthrough in the interface**, twice in a row; the **automated run of the same steps through the local API** on signet; and a member's refusal **seen on the screen** in such a run on signet. Signet runs through the API or the interface are still to do; the earlier signet runs used test commands. No walkthrough document exists either. `integration.md` 8 names the run through the local API as the next milestone (owner decision, 2026-12-01); `integration.md` 11 records it on regtest only. The missing run is a DONE-WHEN line of `docs/MILESTONE-PLAN.md` M7a.
2. **Every way a factory ends, on design 2:** Slice 1.5's signet milestone set re-run on design-2 trees (S1, S2, S3 and S12 as their design-2 counterparts, plus S5 and a full life; `docs/SLICE-1.5-PLAN.md` 6.3), with every txid published (B2's gate).
3. **Payments:** Slice 2's done-when, the signet set SN-1 to SN-5 (`docs/SLICE-2-PLAN.md` 4.4), at P-10.
4. **Safe exits:** Slice 3's done-when (`docs/SLICE-3-PLAN.md` 10: S3-T1 to S3-T13, S37, S38, the screens), relying on SN-5 for the exit with the host gone.
5. **Bigger factories:** Slice 2b's done-when, with the member maximum held at the largest size proven on signet (B8, MT-62).
6. **The wider network:** Slice 5's done-when (B7): pay and be paid across Lightning through the host's node, by the LND adapter; drain out, then walk away.
7. **Safety gates passed:** the balance gate closed (`docs/SLICE-2-PLAN.md` 0.1), or every signet member held at or below `UNPROTECTED_MAX` as the owner's answer to the signet cap condition allows; P-6's creation checks in the separate signer; gate (d) given.
8. **The public signet binary's gates:** discovery (B9, track D); lobby completeness (B11, track L); chain sources S2a, S2b and S3 (B12); and `PLAN.md` M6's host service, full local web interface and our public host (4.6). [UNCLEAR] D-planfix-3: the binary's own criteria ("plan draft 5 5, track R") are not in the repository. Until they are written here, the binary also needs release engineering's verification spec (#40, open).
9. **Every walkthrough written** (slice rule 5), the Slice 1.5 scenarios S1 to S13 included.

0.9 holds no renewal, shared leaf, sale or JIT channel, and the main network stays refused (`program/options.c`).

## 2. Every feature of 1.0

**Status words:**
- **merged**: on `main`, wired into the program and tested.
- **partly**: some code on `main`; the cell says what is missing.
- **designed**: a design or specification exists, but there is no code.
- **not designed**: neither.

**"Gate"** is what must pass before the feature counts as done. Each feature's own tests (amounts, txids, who can spend) are part of its gate and are not repeated here. Section 6 has the cross-cutting gates. **Order** is the step of section 4.4's table (the decided order); "P-n" is step n of the ten-step plan to Slice 2 on signet (section 4.2).

### 2.1 The base: today's milestone, finished

| # | What the person gets | Status on `main` (evidence) | Needs first | Gate | Order |
|---|---|---|---|---|---|
| B1 | **Form a factory**: a host opens a lobby, members join, everyone signs, the host funds last | **merged**: `core/lobby/`, `core/signing/signing.c`, `core/funding/funding.c`, wired by `core/node/` (lobbyslot, signslot, fundslot); program tests `tests/program/` | — | Slice 1's done-when: **partly met**. Two signet runs used the command line (`--test-commands`). Formed through the local API on regtest, twice, with a refusal, and every process shows each factory, its funding and its tree, also after a restart (`program_slice1_life`); through the interface on regtest with both refusals on screen and the factory on every seated party's screen (`program_slice1_walkthrough`); G1 and G3 closed 2026-12-24 (`docs/notes/integration.md` 11). The walkthrough in the interface, the automated run through the local API, both twice, and a refusal seen on the screen were not run on signet (0.9's done-when, item 1; D-slicehomes-1) | the run: `docs/MILESTONE-PLAN.md` M7a |
| B2 | **Every way a factory ends**, including **the cooperative close** ("friendly close") | **merged**: `core/close/close.c`, `close_member.c` (#214), `core/node/closeslot.c`, `program/api_close.c`. The member's amount `b` is 0 while the balance gate holds | — | Slice 1.5's signet run | 1 (P-5: closing with a balance) |
| B3 | **Design-2 trees: every member is paid at the end date E**, the leaf kickoff's output included | **partly**: the builder and checks are in `core/tree/payout.c` and `checks.c`, and the kickoff payout is in (#215); B9b's first pieces merged (#286, 2026-12-17). A release member still refuses term 40 (switch S-A, `core/lobby/member.c`), so design 2 runs in test builds only. INTERIM trees are still built (`signslot.c`). The payout cross-check G43 is in the wallet for today's terms (rule 180, `core/tree/crosscheck.c`), and its test oracle is merged (#221, 2026-12-20) | B9b's rest to B9d (`docs/notes/d2-open.md` 10). **The solo leaf (B13) is adopted,** so the leaf kickoff, the leaf spare and the kickoff payout (#215) leave new design-2 trees (saved leaf-pair factories keep them, MT-78), and balance gate B0-3's condition ("rule 1 and #215 built") is read for the new leaf in `docs/SLICE-2-PLAN.md` 0.1 ("Leaf pair and solo tree") | **Gate (d)** before S-A turns; the balance gate | P-3, P-7 |
| B4 | **Pay and be paid by another member through the host** | **partly**: the engines are merged (`core/channel/`, `core/payment/`; #200 to #202, #206; `core/node/chanpart.c`). Balances are held at zero three ways: S-A, the test-only opening (`GZ_TEST_KINDS`, `chanpart.c`), and the INTERIM gate. B9b's first pieces are merged (#286); the rest of B9b to B9d is not | the balance gate, B0-1 to B0-19 and its unnumbered conditions (`docs/SLICE-2-PLAN.md` 0.1, restored 2026-12-21 from plan draft 5 3 and the pull requests) | Slice 2's done-when (`docs/SLICE-2-PLAN.md` 4.4, SN-1 to SN-5); no member balance above `UNPROTECTED_MAX` before the gate closes | P-8, P-10 |
| B5 | **Protection while away**: a key-less tower answers a cheating host; the idle lock | **partly**: the tower is merged (`core/tower/`, `program/tower/`; #184, #196, #267), and so is the idle lock's code (#235; its R-B0-5 regtests are owed, B0-4). Penalty ladders that fit today's storage are merged (SL2-B6c, #306). **The wallet does not send blobs yet**: the blob library is merged (SL2-B7, `core/tower/chan.c`, #327, 2026-12-19); the program's sending and acknowledgement handling are owed, with #327's owed vectors V-CH-8 and V-CH-11 | The program's sending of SL2-B7's blobs. With the solo leaf (B13) adopted, the tower's blob changes with the leaf (no leaf kickoff to answer) | B0-6; the tower acknowledges before the cap lifts | P-5 |
| B6 | **Leave alone**, and **ask the host to close** (`close_request`) and be paid exactly | **partly**: leave alone is in `core/exit/exit_engine.c`, wired by `core/node/exitslot.c`. The host's answer is a pure core, `core/exit/exit_force.c` (S3-1 and S3-2, #266), run only by a regtest driver (MT-72). S3-3 and S3-4 are not started | S3-3, S3-4 (`docs/SLICE-3-PLAN.md` 7) | Slice 3's done-when as narrowed (`docs/SLICE-3-PLAN.md` 10), **plus SN-5**: the exit with the host gone, paid exactly what was owed, on signet (`docs/SLICE-2-PLAN.md` 4.4; D-s3spec-11). The first done-when (`docs/SLICES.md`, Slice 3) is not dropped: it moved to SN-5 | 2 (safe exits) |
| B7 | **Pay and be paid across the wider Lightning network** through the host's node; drain out, then walk away (early leave (a)) | **partly**: the quote and arithmetic are in `core/payment/pay_ext.c` (#273), and the host-node port and rules in `core/payment/include/gazpacho/host_node.h` (#279). The payment-engine wiring is merged (#285). **No LND adapter** | the adapter; Slices 2 and 3 | Slice 5's done-when | 2 |
| B8 | **Bigger factories**: up to 64 members in the signing engine | **partly**: the engine's ceiling is 64 members (`core/signing/include/gazpacho/sign_ceiling.h`). The node still caps at 32 participants and 64 items (`core/node/internal.h`), and payouts are counted in the size check (`core/tree/terms.c`, `gz_tree_item_count`), so about 10 members fit under design 2. Slice 2b pieces 1 to 3 are merged, and #283 (the signing engine's item reads and writes moved to the transaction pool) merged on 2026-12-17 | Slice 2b's rest | Slice 2b's done-when; the member maximum held at the largest size proven on signet (MT-62) until Slice 7 | 2 |
| B9 | **Find hosts** without being given an address | **partly**: direct query is merged (`core/node/discovery.c`). **Nostr: none** (`program/api.c` reports it off) | `docs/full-scope/07-discovery.md`, design C | Track D; gates the public signet binary | 2 |
| B10 | **The wallet program never holds a signing key** (the separate signing process, S1) | **not built**: designed in `docs/notes/signer-process.md`; draft 5 (the creation checks first) is merged (#305). Piece A1a comes in two parts: #316, the library, is merged (2026-12-20); #329, the program signs through the signer, is open. `signer/` is a static library linked into every build, release included (MT-67). Section 6 (a) has the details | the note's two reviews; S1-0 to S1-13 | **Gate (a)**; its creation checks (S1-9a, S1-9b) before any signet member holds a balance; "S1 lands" (2027-04-10 at the latest, quoted from the note) | P-6; the rest in 2 |
| B11 | **Lobby completeness**: signed seat receipts and removals, signing modes A to C, understudies, invitation-only lobbies, lobby limits, many strangers connecting at once | **not surveyed piece by piece for this file**; owner decisions 16c to 16e, `PLAN.md` | track L (plan draft 5 5) | gates the public signet binary | 2 |
| B12 | **Chain sources and privacy**: Electrum servers, one's own node, compact block filters; one Tor setting | **partly**: two Esplora servers compared (today) | tracks S2 and S3 | S2a, S2b and S3 before the public signet binary; S2c before the main network (`PLAN.md`, "Chain sources"). The labels, defined 2026-12-23 (D-slicehomes-9) in `PLAN.md`'s order, are: **S2a**, Electrum-protocol servers; **S2b**, the person's own node over RPC, pruned included; **S2c**, compact block filters; **S3**, the one Tor setting (`PLAN.md`, "Privacy") | 2 |
| B13 | **The solo leaf: a one-member leaf whose channel sits on the tree's last transaction** (study candidate S). The owner, 2026-12-17: solo leaves are the **first stage** of shared leaves, not a separate mode; a leaf slot must be able to hold a solo or a shared leaf | **designed and decided; code open**: the study `docs/notes/solo-leaf.md` (#295, merged 2026-12-18) and the spec (#309, merged 2026-12-18: `spec/terms.md` 4.2b, `docs/design-2026-12/SOLO-TREE.md`). **Code: mostly merged**: pieces 1-2, format and builder (#320, merged 2026-12-19), and piece 3, the channel and the signer (#332, merged 2026-12-20; `core/tree/solo.c`). Piece 3's regtests are open (#334). The leaf pair (leaf kickoff, spare, kickoff payout) is still on `main` for saved factories (MT-78) | P-1 decided (owner, 2026-12-17); P-2, E1, passed (#295 6.1); P-3's spec merged (#309), its code merged (#320, #332) but for the regtests (#334, open). #295's D-sololeaf-6 was put to the owner, who answered (a slot's kind fixed at creation; #309) (D-roadmap-10) | E1 identical, or stop and re-decide (#295 8); the tree's regtest set | P-1 to P-3 |

### 2.2 The rest of 1.0

| # | What the person gets | Status | Needs first | Gate | Order |
|---|---|---|---|---|---|
| F1 | **Renewal: rotation and laddering.** The factory is renewed into the next one on a fixed cadence, the member's balance carried over at a stated fee, without going on chain | **designed**: `docs/full-scope/04-rotation-laddering.md`, `docs/design-2026-12/LADDERING-DESIGN.md` draft 2 (unreviewed), with `spec/close.md` reused for tier 2. **Code: none** (only the imported `core/superscalar/src/ladder.c`, which wallet code does not call). Quoted estimate: about 71 builder-days (full-scope README 1) | Slices 1.5 and 3; S1's message set; owner answers on cadence (README 4 Q5) and exit open point 11 (Q6) | 4a: zero balance only, under its guard; 4b: carried balances, after "S1 lands" | 3 |
| F2 | **Leave early, cooperatively**: (a) drain over Lightning and walk away; (c1) `close_request` answered; (c2) a departing output at rotation; (b′) a drained member co-signs a release, so the host need not pay that seat at E | **partly**: (a) in-host and (c1) are B6; (a) to the wider network is B7. (b′) and (c2) are **designed** (`docs/full-scope/01-early-leave.md` 4.3, 4.4), and (b′) still needs its spec. Key handover (b): **out** until revisited at rotation (Q17 (a)). Quoted estimate: about 25 builder-days | (b′): the BIP 327 `DeterministicSign` primitive (4a), the spec (two SAFE reviews) | 4b's regtest set; (b′) refused in K > 1 leaves (6a) | 3 |
| F3 | **Fair warning before the host forces**, and life-cycle notices (kinds 256 to 319) | **partly**: only the `force_notice` encoding (kind 257) exists, in `exit_force.c`, and it is not wired. **No `force_warning`** | `docs/full-scope/09-host-notices.md` spec; PR #205's H6 | B0-11 (the forcing notice) before the cap lifts; the rest with 4b. The lead never delays forcing a failed channel (N-10) | 1 (B0-11), 3 (rest) |
| F4 | **The host side of waking**: the host serves wake-up registrations so that a phone client can follow | **designed**: `docs/full-scope/08-phone-wake.md`. **Code: none.** Quoted estimate: about 10 builder-days | owner: confirm Q16 (a), desktop first | Slice 7 | 5 |
| F5 | **Shared leaves (K > 1)**: several members share one leaf and a real spare, the host's liquidity stock, from which the host sells; each sees a covered amount and may hold several channels. **Built as the next stage on top of solo leaves (B13), not as a separate kind chosen in the lobby** (owner, 2026-12-17): a leaf slot holds either a solo or a shared leaf | **designed**: `docs/full-scope/02-liquidity-sales.md` 4; `REAL-PAYOUT.md` I1 and I2. **Code: none**: every check fixes K = 1 (MT-14 and its group) | B13 (the solo leaf); the 6a spec: `spec/sale.md`, and `spec/close.md` and LADDERING amended for K > 1, with the leaf slot able to hold either kind; C-1, C-15, C-16; OD-40 | **Gate (c) before 6a signs any K ≥ 2 tree**; 6a's done-when (a K = 2 close paying each member to the satoshi) | 4 |
| F6 | **Buy receiving room (liquidity sales)**: a member buys inbound room from the host's stock, and it appears as a new channel | **designed**: `docs/full-scope/02-liquidity-sales.md`. **Code: none.** Quoted estimate: about 68 builder-days for 02 (F5 and F6 together) | F5; F1's carried-balance check (4b); OD-40 | **Gate (c)**; 6b's done-when | 4 |
| F7 | **A replaceable leaf (one timed layer)**: the leaf's state can be replaced in place, so sales can go on between renewals when the stock runs short | **designed**: `docs/full-scope/03-timed-levels.md`, with `REAL-PAYOUT.md`'s rows. **Code: none** beyond the imported `dw_state.c`. Quoted estimate: about 64 builder-days. In 1.0 **only conditionally** (README 1.1); plan draft 5 recommends it out; this file recommends it in, built after 6b, for the owner to decide (D-roadmap-4) | F5, F6; TLV-3, TLV-8 specified; owner answers A, C, D (`REAL-PAYOUT.md` 10) | **Gate (b)** | 5 |
| F8 | **Many factories at once, rolling forward**: a member holds factories with several hosts, and a standing rule moves its balance out of an ending factory, over Lightning, before the end | **designed**: `docs/full-scope/12-many-factories.md` draft 1 (9a in full; 9b placed); `docs/MULTI-FACTORY.md` draft 1. **Code: none** (`sim/` has no F12 invariants yet). The README's quoted totals exclude it; its own estimate is quoted there as about 65 to 90 builder-days | 9a: nothing outside it to start, but 12's planner has auto-renew as its first rule and uses 4a's move-fee terms, so **9a stays preview-only until 4a**, and renewal stays ahead of any second factory. 9b: 9a, 4b and Slice 5 | 9a: F12's simulator run; 9b: its signet run | 9a in 2 (preview), live with renewal in 3; 9b in 5. `docs/SLICES.md` and `docs/PLAN.md` put "many factories and rolling forward" with renewal (step 3): [OPTIONS] D-planfix-4 |
| F9 | **Payouts to a fresh address per factory** (derived payout addresses, owner decision 6) | **not designed** (MT-34: not yet designed; now scheduled for 4b, 2026-12-21). Plan draft 5 places it in 4b as F11 | a design note | 4b's test: two factories' payouts go to two addresses | 3 (D-roadmap-9) |
| F10 | **64 members on signet** | **partly** (B8). 127 members: after 1.0 | 2b, 3, 6a, 4b | Slice 7's signet run; it lifts the interim maximum | 5 |
| F11 | **Fees as the host's terms**: per payment, an optional joining fee, a move fee at renewal, a sale price | **partly**: per-payment fee terms exist (`spec/terms.md` types 66, 68; 0 on signet). The move fee is in `LADDERING-DESIGN.md` 9 and 12's terms; the sale price in 02 C-7 | owner: the sale price (README 4 Q9) | with F1, F6 and track L | 3, 4 |
| F12 | **The release gate**: an outside audit, reproducible and signed builds, a bug bounty, legal advice before anyone hosts on the main network, the watch-interval disclosure and a default tower | **partly**: mainnet is refused (`program/options.c`, `pchain.c`). Release engineering is draft #40. Quoted estimate: about 92 to 102 builder-days (README 1) | all of the above | `docs/full-scope/11-release.md` 5.3 (RG1 to RG20) and **gate (a)** | alongside, from now |
| F13 | **Receiving room when the factory's is used up: an on-chain channel the host opens on demand ("JIT")**, from the host's own coins, credited only once buried, folded into the member's next factory at renewal. **Supported by every wallet and host, shown in the wallet, kept a rare fallback** (owner, 2026-12-17) | **designed (sketch)**: `docs/full-scope/13-receiving-room.md` 3.4 (#296, merged 2026-12-18), which compares seven ways to get receiving room. **Code: none.** Its estimate there: about 30 to 45 builder-days (quoted, marked [I] there) | 4b (the fold is a rotation input); Slice 5; the channel engine, funding guard, exit engine and tower on a stand-alone channel; local multipath; owner: the JIT price (D-liqplan-4) | its slice's regtest set: open, pay into it, fold at rotation, and the end-date payout when not folded | **Decided** (owner, 2026-12-17; D-roadmap-11): 4, first in the receiving-room phase, after renewal and before shared leaves |

**Out of 1.0 by the owner's or the designer's word** (unchanged here):
- covenant backends (the designer: "covenants will not achieve consensus in practice", 1143/1);
- key handover (until revisited at rotation);
- one-member sales ("pointless", 1242/1);
- the 127-member stage, the phone client, the discovery overlay, built-in Tor and watchtower services (mode D), all after 1.0;
- **proposed, not decided:** splicing an on-chain (JIT) channel, after 1.0 (`13-receiving-room.md` 3.7, D-liqplan-9; #296);
- **proposed, not decided:** splicing inside a factory (the designer: "it is not safe to use internal splicing inside offchain mechanisms", 1143/16; D-roadmap-6; `PLAN.md`'s 1.0 row, restored 2026-12-21);
- the assisted account closure, after 1.0, with an outside swap service in 1.0 (OD-11; `docs/SLICES.md`, "The spare"). The owner may pull it in;
- **proposed, not decided:** PTLCs in place of HTLCs, after 1.0 (G12).

### 2.3 What rests on pull requests not yet merged

These parts of the file describe work whose document or code is in an open pull request (refreshed 2026-12-21, each state checked on GitHub). If the pull request changes or closes, the part named changes with it.

**Merged since 2026-12-17**, and now read from `main`: #285 (B7's engine wiring), #286 (B9b's first pieces), #290 ("get unstuck"), #295 (the solo-leaf study), #296 (`13-receiving-room.md`), #297 (the shared-leaf slot study), #301 (B0-3's spare rule 1), #302 (journal compaction, a design note), #306 (penalty ladders, SL2-B6c), #309 (the solo tree's spec), #324 (1.0 is the whole of SuperScalar; the build order), and CI-only changes (#313, #314, #317, #322). **Merged 2026-12-18 to 2026-12-20** (listed as open here until the 2026-12-21 refresh): #320 and #332 (the solo tree's pieces 1 to 3), #305 (`signer-process.md` draft 5), #316 (A1a part 1), #327 (SL2-B7), #260 (B0-14, B0-15 reworked), #310 (claim safety, design study), #333 (replacement cycling, the direction), #330 and #331 (compatibility and versioning), #221 (the payout oracle), #343 (SL2-E4, SL2-E5) and #294 (this file).

| PR | What it holds | What here rests on it |
|---|---|---|
| #334 | the solo tree, piece 3's regtests RS-2, RS-2b, RS-2c | B13; P-3's code |
| #329 | the separate signer, A1a part 2: the program signs through the signer | B10; P-6 |
| #319 | the locked watcher in release builds on a version mismatch (SL2-D1's release side) | the balance gate's unnumbered conditions (`docs/SLICE-2-PLAN.md` 0.1) |
| #315 | journal step 1: sparse snapshots, `version_mismatch` | storage, under P-5 |
| #344 | the payout fee setting, from fee history (a study) | P-4, P-5 |
| #40 | release engineering | F12, step 6; 0.9's binary (1.1, item 8) |

Other open pull requests (journal, CI, mutation runners, diagnostics) change no row here.

## 3. Placed nowhere

These are things the designer describes, or that our own gap tables raise (`docs/LIFECYCLE.md` 5, `docs/MILESTONE-TEMPORARY.md`). Each needs one line from the coordinator: a place, or "out, because ...". **Since 2026-12-21** each row carries the plan audit's proposed place. A choice that is the owner's is tagged [OPTIONS]. Each is a proposal until the coordinator or the owner confirms it.

| # | Item | Source | Why it matters | Proposed place (2026-12-21) |
|---|---|---|---|---|
| G1 | **Grouping members by the hours they are online**, so that leaf partners are online together | 1143/1 ("bin them according to what time of a 24-hour day they are most likely to be online"); 1242/1 (high-uptime clients in higher-arity nodes) | In K > 1 leaves a sale needs the leaf's partners online; mixing time zones makes sales stall | [OPTIONS] D-planfix-5. Options: (a) 6a's spec; (b) the record of observed hours specified in 4a's spec, used at 6a; (c) after 1.0. **Proposed: (b).** Rotation windows (4a, 4b) already need the same uptime data, and 6a only consumes it. Phase: renewal (the record), shared leaves and sales (its use). `13-receiving-room.md` 3.5 (D-liqplan-6) has the host group by observed connection hours |
| G2 | **Splicing inside a factory**: `PLAN.md`'s old 1.1.0 row listed "splicing and channels opened on demand" | the designer: "it is not safe to use internal splicing inside offchain mechanisms" (1143/16) | Plan text that contradicts the designer | [OPTIONS] **Proposed: out of 1.0** (D-roadmap-6). `PLAN.md`'s 1.0 row says so again since 2026-12-21; the merge 6b9f27d5 had brought back the old row. Each sale opens a new channel instead (`docs/DESIGN.md` 7). The owner confirms |
| G3 | **The burn transaction on the stock** (1143/16's wide leaf) | MT-49 marks "no burn" as first-milestone only, but names nothing that replaces it | It deters a host stall. 1242/1's pseudo-Spilman leaf supersedes it for unreplaced stock (02 C-1) | [OPTIONS] Options: (a) record "superseded by 02 C-1" in 6a's spec, no build; (b) keep it as a candidate answer under gate (b) if the timed layer (F7) is taken in. **Proposed: (a) for shared leaves, plus (b).** The burn answers a stall in a replaceable leaf, which is gate (b)'s problem; C-1 removes the stall only for unreplaced stock. Phase: shared leaves and sales |
| G4 | **The host's design-2 recovery**: sweeping its commitment outputs and the spare before E | `docs/LIFECYCLE.md` gap E5; `spec/exit.md` open point 40; the designer: the LSP "can immediately reclaim the funds in the factory, even before the timeout" (1143/16) | It is how a host gets its coins back under design 2; INTERIM's P5 must not survive (MT-09) | [OPTIONS] Options: (a) a piece beside `d2:H2`; (b) in P-7, "finish design 2". **Proposed: (b),** with a regtest that accounts for every satoshi, so that the signet coins come back before P-10. Phase: payments |
| G5 | **The restore gap scan** (`spec/exit.md` 3.4), so RD2-12 can run | `docs/LIFECYCLE.md` gap 14 | A restored wallet finds its coins | [OPTIONS] D-planfix-6. Options: (a) the balance gate (P-5); (b) Slice 3. **Proposed: (a).** A restored wallet that holds a balance must find its coins before any balance is held. Listed among the gate's unnumbered conditions (`docs/SLICE-2-PLAN.md` 0.1) for the owner to confirm. Phase: payments |
| G6 | **Per-member capacities** | `spec/terms.md` open point 6; `SPARE-LIQUIDITY.md` ("not scheduled"). The designer is silent on unequal capacities; 1143/26 does not address them (read first-hand) | Different members want different room | [OPTIONS] Options: (a) 6a's spec decides; (b) a priced join choice with F13 (D-liqplan-5); (c) out. **Proposed: (a),** failing closed at equal capacities until then. Phase: shared leaves and sales |
| G7 | **Derived payout addresses** (F9) | MT-34 (now: 4b, not designed); owner decision 6 | Privacy across factories | [OPTIONS] Options: (a) 4b, as plan draft 5 has it; (b) earlier, with track L before the public signet binary, since it is wallet-only. **Proposed: (a),** with a design note first. MT-34's "not scheduled" now says 4b (C8 of the audit; `docs/MILESTONE-TEMPORARY.md`). Phase: renewal |
| G8 | **Local multipath across one member's channels** | the designer: forwarded HTLCs "may need to be split at that hop (i.e. local multipath)" (1143/16); MT-71 says removed at 6a; `full-scope/README.md` 1.1 says "later" | The two documents disagree | [OPTIONS] D-roadmap-5. Options: (a) with F13, where a member first holds a second channel (the JIT channel); (b) with 6b; (c) after 1.0. **Proposed: (a)** (as `13-receiving-room.md`, D-liqplan-10). F13 comes before 6a and is the first point with two channels. README 1.1's "later" is to be fixed either way. Phase: receiving room |
| G9 | **A monthly subscription and a charge at each move** | 1242/1:42 ("a fixed monthly subscription fee": passing on a hedged on-chain fee schedule, not a seat fee); transfer charges 1143/1 | The designer's business model for the host | [OPTIONS] **Proposed:** the move fee in F11 at 4a, in 1.0. A subscription stays out by decision (seats free; `docs/LIFECYCLE.md` 5, "Fee"), to revisit only with fee hedging. Phase: renewal |
| G10 | **Swap-out, and the swap-based mutual exit** | the designer: "a mutual exit where the client swaps funds inside the mechanism for onchain funds using standard HTLCs" (1143/1); owner decision 4 | A member leaves to its own coins without on-chain help from the host | [OPTIONS] **Proposed:** in 1.0 as early leave (a) to an outside swap service over B7 (step 2); a built-in swap after 1.0. OD-11 is now written in 2.2 ("Out of 1.0") as the decision of record. Phase: payments (B7) |
| G11 | **Moving a member to another host's factory** at the end | 1143/1 ("or to another LSP") | Part of rolling forward | [OPTIONS] **Proposed: placed,** in 9b (paths across hosts). 9b's own step is D-planfix-4 (step 5, or step 3 with renewal). Phase: renewal |
| G12 | **PTLCs in place of HTLCs** | 1242/1 ("HTLCs (and in the future, PTLCs)") | A future upgrade | [OPTIONS] **Proposed: after 1.0,** because Lightning has no PTLC deployment to interoperate with. Recorded in `PLAN.md`'s after-1.0 row and in 2.2 (2026-12-21) |
| G13 | **`channel_factory_identifier` in `open_channel`**, the designer's BOLT extension | 1242/1 | The road to a Lightning standard | [OPTIONS] Options: (a) after 1.0, under `PLAN.md` "Towards a Lightning standard"; (b) reserve the TLV number now in `spec/messages.md` under the compatibility rules of #330 and #331, and build after 1.0. **Proposed: (b).** Reserving a number costs nothing and avoids a breaking change. Phase: release |
| G14 | **`docs/TESTING.md` is out of date** ("no regtest", `docs/TESTING.md` 99) | `docs/LIFECYCLE.md` 5 | Readers are misled | [OPTIONS] **Proposed:** a FAST docs PR now, outside the order; it is not a feature |
| G15 | **Other ways to get receiving room, besides sales** | 1143/1 ("the LSP does have to fall back to alternate methods, such as onchain"); 1143/7; 1143/9; 1242/2 | Without them, a member whose room runs out between renewals has no way in | [OPTIONS] **Proposed: remove from this section,** as now placed: F13 (JIT) and `13-receiving-room.md`. Its sub-items: a bigger channel at join, G6; more room at rotation, F1 (4b); a second factory, F8; swapping out, G10. JIT's place is decided (owner, 2026-12-17; D-roadmap-11). Phase: receiving room |

The private gaps register (G1 to G47) is not copied into the repository. Plan draft 5's appendix B places its items.

## 4. The order

### 4.0 Status by phase (2026-12-21)

The same status in phase terms, beside the slice names, which stay. The phases are the owner's build order (4.1), with receiving room and shared leaves and sales counted apart, plus the release track.

| Phase | Slices and steps | Status on `main` (2026-12-21) | Next gate |
|---|---|---|---|
| **Payments** | Slice 2 (P-1 to P-10), Slice 5 (B7), 2b (B8) | **In progress.** P-1 and P-2 done. P-3: spec and code merged, regtests open (#334). P-4: open, the owner's. P-5: the balance gate has 2 of 19 items merged (B0-2, B0-6), 10 partly done, 3 not started and 4 open and [UNCLEAR] (`docs/SLICE-2-PLAN.md` 0.1). P-6: A1a part 1 merged, part 2 open (#329). P-7 to P-10 not started. Every member balance is still held at zero | the balance gate; P-6; gate (d); SN-1 to SN-5 |
| **Safe exits** | Slice 3 (B6) | **Partly:** S3-1 and S3-2 merged (#244, #266); S3-3 and S3-4 not started; the exit with the host gone is SN-5 | Slice 3's done-when plus SN-5 |
| **Renewal** | 4a, 4b (F1, F2, F9, F11); 9a and 9b (F8) | **Not started** (designed: `04-rotation-laddering.md`, `LADDERING-DESIGN.md` draft 2) | gate (a) ready; 4b's signet set |
| **Receiving room** | F13 (JIT channels) | **Not started** (sketch: `13-receiving-room.md` 3.4) | its regtest set |
| **Shared leaves and sales** | 6a, 6b (F5, F6); the timed layer (F7), if in | **Not started** (designed: `02-liquidity-sales.md`, `03-timed-levels.md`) | gate (c); gate (b) |
| **Release** | F12; 0.9's public signet binary (1.1); 1.0's release gate | **Alongside:** mainnet refused in code; release engineering open (#40); 0.9's done-when written (1.1) | 0.9's done-when; `11-release.md` 5.3; gate (a) |

### 4.1 Decided by the owner, 2026-12-17

**The build order:** **payments, safe exits, renewal, then receiving room (JIT channels a rare fallback), then shared leaves and liquidity sales.**

**JIT channels** (owner, 2026-12-17): "build jit first but keep it a rare fallback, an option we all allow and are setup for and exhibit in the wallet but isn't necessarily the norm with shared leaf balances replacing it". So after renewal comes **one receiving-room phase: JIT channels first (F13), then shared leaves and sales**. Every wallet and host supports JIT, and the wallet shows it; it stays a rare fallback that only adds receiving room. It is not a way out of a stuck exit step or payout (for that, `docs/guides/get-unstuck.md`).

In slice names: Slice 2 (payments inside the factory, with its balance gate) and Slice 5 (the wider network); Slice 3 (safe exits: the host's answer to `close_request` and the forced exit); 4a and 4b (renewal by rotation and laddering); then the receiving-room phase: F13 (JIT), 6a and 6b (shared leaves and sales).

**Solo leaves first, as the first stage of shared leaves** (owner, 2026-12-17):
- 1.0 is shared leaves with a real spare the host sells from. Solo leaves are their first stage, **not a separate mode** and not a lobby choice between kinds.
- Every leaf slot in the tree must be able to hold either a solo leaf or a shared leaf. The tree's spec (step P-3) is written that way from the start, so that 6a adds the shared kind to a slot rather than a second tree shape.
- **The solo leaf is taken** (owner, 2026-12-17, question 1, as #309 records it): step P-1 is decided. The study (`docs/notes/solo-leaf.md`, #295) and the solo tree's spec (#309) are merged; a slot's kind is fixed at creation, and the format keeps a slot kind per member for the shared stage (D-roadmap-10).

**What is fixed by these decisions:**
- **Payments and safe exits first.** They carry no K > 1 assumption that later work has to undo.
- **Planned throw-away.** These were always temporary. Each is marked in `docs/MILESTONE-TEMPORARY.md`:
  - INTERIM trees, their host-only timeouts and recovery (P5);
  - the signer's INTERIM sweep range (MT-68);
  - the zero-balance gate's INTERIM branch;
  - the stand-in tree hold (MT-54) and the stand-in payment stop (MT-58);
  - spare rule 0 (MT-55).
- **Throw-away now that the solo leaf is adopted** (#295, #309). For new factories these merged or running pieces are removed, not kept (saved leaf-pair factories keep them, MT-78): the leaf kickoff, the leaf spare, the kickoff payout (#215) and its cap (job `kickcap`, whose rule becomes the solo leaf's general end-date cap, #295 3.2), with the tower blob, the B0-3 condition, vectors and regtest built on the leaf pair (#295 5.3, D-sololeaf-7). This is work built twice: the price of having built the leaf pair before the solo study. The ten-step plan puts the solo decision, E1 and the tree's spec and code (P-1 to P-3) **before** more is built on the leaf pair, so the loss stops growing.
- **The signer gates the late slices.** 4b and 6a wait for "S1 lands", because both add round purposes or items the signer must check (`docs/notes/signer-process.md` 5.10, P-1: an unchecked purpose is refused).

### 4.2 The ten-step plan to Slice 2 on signet (owner-approved, 2026-12-17)

| Step | What | Where it is written | Notes |
|---|---|---|---|
| P-1 | **The solo decision**: does the one-member leaf become the channel itself (candidate S)? | `docs/notes/solo-leaf.md` (#295, merged) | **decided**: yes (owner, 2026-12-17; #309) |
| P-2 | **Experiment E1**: the import, cut at the leaf pairs, compared byte for byte with the solo leaf's model | `docs/notes/solo-leaf.md` 6.1 | **passed** (job soloe1, 2026-12-17: all byte-identical); its branch is not yet pushed, as the study notes |
| P-3 | **The tree: spec, then code** | spec merged (#309); code merged (#320, #332); regtests open (#334) | a leaf slot holds either kind (4.1) |
| P-4 | **The payment-rescue decision**: how much a wallet may spend to rescue an incoming payment caught in flight | the coordinator's private study "rescuelimit" (not in the repository), with balance-gate item B0-17 (when an incoming payment's claim counts as protected) and PR #260 (merged 2026-12-20 as the host's defence, not wired, and the fresh-txid push in the engine; B0-14 and B0-15 are partly done). Since then the owner rejected a trust allowance; the claim-safety design study (#310) and the replacement-cycling direction (#333) are merged as designs, and their member pieces are not built. The payout fee study is open (#344) | the owner's; still open (D-roadmap-12) |
| P-5 | **The safety checks**: penalty levels, tower backups (SL2-B7, B5), closing with a balance (B2), **keys for one lobby only** (B0-5, owner 2026-11-26: "before Slice 2"), and the rest of the balance gate | `docs/SLICE-2-PLAN.md` 0.1, the balance gate B0-1 to B0-19 and its unnumbered conditions | penalty ladders merged (SL2-B6c, #306); only B0-2 and B0-6 merged. **Partly done** (merged X; owed Y, `docs/SLICE-2-PLAN.md` 0.1): B0-1 (merged #247, #261 for leaf-pair factories; owed D-b012-11, RD2-15d, RD2-15g, and the solo-tree payout under #334); B0-3 (merged #301; owed `terms.md` 12 tests 26, 27, 30 to 39, and the solo tree under #334); B0-4 (merged #235; owed the R-B0-5 regtests); B0-14 (the host's defence merged, not wired, #260; owed the member side, #310's pieces, D-cycle-3); B0-15 (the push merged in the engine, #260; owed the program's wallet child port); B0-5 (#241; D-lobbykeys-1 open for the owner, due before P-10); B0-9, B0-10, B0-13 (owed B0-13b and the R-B0-5 regtests) and B0-16. SL2-B7's blob library merged (#327), and the wallet does not send blobs yet. B0-11 open with two readings; B0-12, B0-18 and B0-19 defined nowhere and open, for the coordinator to define or withdraw (O-1) |
| P-6 | **The separate signer's own creation checks**, before any signet member holds a balance | S1-9a, S1-9b of `docs/notes/signer-process.md`; draft 5 merged (#305); A1a part 1 merged (#316), part 2 open (#329); then A3, A4, A5 (`docs/SLICE-2-PLAN.md` 0, "P-6 creation-checks condition"); removes MT-69 and MT-70 | the first part of gate (a) (6.1) |
| P-7 | **Finish design 2** | B9b to B9d (`docs/notes/d2-open.md` 10); B9b's first pieces merged (#286) | S-A still refuses term 40 in release builds |
| P-8 | **Unlock balances in test builds**, with a full regtest run | the balance gate (`docs/SLICE-2-PLAN.md` 0.1); `UNPROTECTED_MAX`; R2-1 to R2-16 and the kill matrix (`docs/SLICE-2-PLAN.md` 4.1 to 4.3) | test builds only. The regtest suite as a required check on `main` is owed here (4.6): **the CI change is pending**, not made |
| P-9 | **The owner's final OK for design 2 to leave test builds** | gate (d), 6.4 | S-A turns only after this |
| P-10 | **The signet run** | Slice 2's done-when: the signet set SN-1 to SN-5 (`docs/SLICE-2-PLAN.md` 4.4), through the interface (SL2-E2, SL2-E3), twice. **SN-5** is the exit with the host gone, paid exactly what was owed, on signet (Slice 3's original done-when; D-s3spec-11). Before it, Slice 1.5's signet set re-run on design 2 (4.6) | **Signet cap, pending the owner** (C3 of the audit; `docs/SLICE-2-PLAN.md` 0, options (i), (ii), (iii)): until the owner answers, every signet member stays at or below `UNPROTECTED_MAX`, so SN-1 to SN-5 run at the cap. At the cap SN-1 and SN-3 can pass only in part: their above-cap assertions (a balance rising above the cap after the tower acknowledges) are owed until the balance gate closes and the owner answers, so P-10 stays partly done until then (`docs/SLICE-2-PLAN.md` 4.4, "A run at the cap"). B0-5 (keys for one lobby only) must be closed before it |

### 4.3 Still a proposal

- **Specify the whole once, before rotation's spec is accepted** (D-roadmap-3). Write and review, before 4a's spec is accepted: `spec/sale.md` (6a, 6b); `spec/close.md` and LADDERING amended for K > 1; the (b′) release; the timed layer's spec (03, with REAL-PAYOUT's rows) **if the owner takes it in**; 12's planner. Rotation's spec, the signer's purpose table and the exit engine's interfaces are then designed for K ≥ 1 from the start. *What it reworks:* little; K > 1 is an addition to interfaces that already expect it. *Risk:* spec work comes before code that would teach us something, and three owner answers are needed sooner (D-roadmap-4, OD-40, and REAL-PAYOUT question A if the timed layer is in).
- **The replaceable leaf** (one timed layer): in or out of 1.0 is the owner's (D-roadmap-4). If in, it is built after 6b.

### 4.4 The order, step by step

| Step | Phase (4.0) | Build | Specify alongside | Gate at the end of the step |
|---|---|---|---|---|
| 1 | payments | **Payments**: the ten-step plan (4.2), ending with Slice 2 on signet | the tree's spec (P-3); `docs/notes/signer-process.md` accepted; the specs of 4.3, if that proposal is taken | **(a)**'s creation checks (P-6) before any signet balance; **(d)** at P-9; the balance gate before the cap lifts |
| 2 | safe exits (and payments: 2b, 5) | **Safe exits**: Slice 3 (S3-3, S3-4); then Slices 2b and 5; S1 (the separate signer); tracks D, L, S2, S3; 9a, preview only (planner and simulator) | 4a's spec (LADDERING PR 1 to 4, `move.md`), written for K ≥ 1 | Slice 3's done-when plus SN-5; "S1 lands"; the public signet binary's gates; **0.9's done-when** (1.1) |
| 3 | renewal | **Renewal**: 4a (rotation at zero balance), 4b (carried balances, (b′), (c2), notices, F9) | — | **(a)** ready; 4b's signet set |
| 4 | receiving room, then shared leaves and sales | **Receiving room**: F13 (JIT channels, first), then 6a (shared leaves on the solo-leaf base, no sales) and 6b (sales) | — | **(c)** before 6a signs any K ≥ 2 tree |
| 5 | shared leaves and sales (timed layer); renewal (9b) | The timed layer, if it is in; Slice 7 (64 members, host-side waking); 9b (live moves) | — | **(b)** before any timed leaf is signed |
| 6 | release | Release gate: audit B, the G17 soak, Guix, RG1 to RG20 | — | **(a)** and 11's gate; the owner's switch to the main network |

### 4.5 The options weighed before the owner decided (kept for the record)

These were the options put to the owner. The decision of 2026-12-17 is option A's build order; option C's spec-first part is still proposed (4.3).

**Option A: milestone first, then 1.0 features one by one** (plan draft 5's order). 2 → 3 → 2b → 4a (zero balance) → 4b → 6a (in parallel with 4b) → 6b → the timed layer, if it is in, after 6b → 7 → 9b.
- **Reworked:**
  - shared leaves are built as the next stage on top of solo leaves (4.1), so 6a extends the leaf slot; it does not add a second leaf kind chosen in the lobby;
  - rotation's member checks and the signer's purpose-5 check (P-1c of the signer note) are written for one-member leaves, then extended for stock outputs (6a: K > 1 close and zero-balance rotation; 6b: K > 1 rotation with balances);
  - the exit and payment engines' one-channel-per-member assumption (MT-57, MT-71) is reopened in 6a;
  - #215's payout invariant is replaced by I1 + I2 (OD-40), or removed with the kickoff payout if the solo leaf is adopted;
  - SIGNING-64's counts are redone for K > 1 (MT-61).
  - **If the timed layer comes after 6b,** the sale steps, the stock payouts, coverage over every version and the member's checks are specified twice and audited twice.
- **Thrown away:** the planned throw-away, and the leaf pair if the solo leaf is adopted (4.1).
- **Risk:** lowest near-term risk; the full experience arrives last; the extensions to rotation are SAFE changes to code already audited, so audit B must re-check them.

**Option B: shared leaves before renewal.** Not taken. Renewal, the heart of SuperScalar for the designer (laddering, 1242/1), would have come later, and OD-40 would have had to be answered before rotation.

**Option C: specify the whole once, then build in option A's order.** Its build order is what the owner decided; its spec-first part is still a proposal (4.3).

**Option D: the replaceable leaf early, before sales.** Not taken. Plan draft 5 estimated it would move 6b, 7, 9b and audit B by about two to three months (quoted).

### 4.6 Owed items, each given a place (2026-12-21)

The plan audit of 2026-12-21 found items that were lost, or written only in an older document, with no row or step to show them slipping. Each now has a place. A place marked [OPTIONS] is a proposal for the owner or the coordinator.

| Item | Source | Place | Phase | Status |
|---|---|---|---|---|
| **The balance gate's list, B0-1 to B0-19** | ROADMAP B4, P-5 (cited, never written) | `docs/SLICE-2-PLAN.md` 0.1; P-5, P-8 | payments | restored; 2 of 19 merged; B0-12, B0-18 and B0-19 defined nowhere and open, owed O-1 (D-planfix-1, D-planfix-13) |
| **The exit with the host gone, paid exactly what was owed, on signet** (row 107) | `docs/SLICES.md` Slice 3 (first done-when); `docs/SLICE-3-PLAN.md` 3 ("SN-5", never defined) | SN-5, `docs/SLICE-2-PLAN.md` 4.4; P-10; B6's gate | payments, safe exits | defined; not run |
| **Keys for one lobby only, before Slice 2** (owner, 2026-11-26) | `docs/SLICES.md` "Key exposure" 1; G35 | B0-5; P-5, due before P-10 | payments | partly (#241); D-lobbykeys-1 open for the owner |
| **0.9's done-when** | ROADMAP 1 (none written) | 1.1 | release | written; track R's binary criteria [UNCLEAR] (D-planfix-3) |
| **`PLAN.md` M6: the host service, the full local web interface, our public host** | `docs/PLAN.md` Milestones | 0.9's done-when, item 8; built in step 2 beside tracks D and L. [OPTIONS] D-planfix-8: our public host runs from the first public signet binary, operated by the project, on signet only | release | not started |
| **Slice 1.5's signet set, re-run on design 2** (S1, S2, S3 and S12 as their design-2 counterparts, with S5 and a full life) | `docs/SLICE-1.5-PLAN.md` 6.3 | P-10, before SN-1; 0.9's done-when, item 2. Its trigger, "after the re-import of #508", is now our own design-2 build (owner, 2026-12-10; `docs/design-2026-12/DESIGN-2-BUILD.md` 2.4a). The Slice 1.5 set itself has never passed: it was stopped on 2026-12-09 and 2026-12-10 | payments | not started |
| **The regtest suite as a required check on `main`** after seven green runs in a row, with R1 and R2 in its required set (owner, 2026-11-26, Q3 A) | `docs/SLICE-1.5-PLAN.md` 1.3, 6.4 | owed at P-8, the full regtest run. **The CI change is pending:** `.github/workflows/deep-checks.yml` still says "never required for a merge", and this docs-only change does not touch CI or the repository's settings. The owner or the coordinator makes the change once seven runs in a row are green | payments | owed; CI change pending (D-planfix-9) |
| **Native Windows** | `docs/SLICES.md` "Where slices run" | [OPTIONS] D-planfix-7: step 6, the release phase (with MT-80's separated mode for Windows); or step 2, with the public signet binary, if the owner wants Windows testers on signet | release | not started |
| **Screen SC-18:** the watch interval told at joining and in the protection strip (LIFECYCLE gap W) | `docs/LIFECYCLE.md` 5 | SL2-E3's screens, checked at P-10 (SN-1's join screen); the release disclosure stays in F12 | payments | not started |
| **The onion differential's live regtest cross-check** (Q13 (a), B0-9) | `docs/full-scope/README.md` 7; D-oniondiff-5 | B0-9 under P-5; the gate owner decides at P-8 whether the nightly differential (#242) is enough | payments | differential merged; cross-check not built |
| **The `[MILESTONE-ONLY]` markers owed since #215** (MILESTONE-TEMPORARY 3, P-1 to P-8) | `docs/MILESTONE-TEMPORARY.md` 3 | the next reviewed pass of `spec/exit.md` 3.1, 3.3, 6.4, 6.5 and `spec/safety-rule.md` C5, C8, at the latest within P-7 (finish design 2), before P-9. Re-scoped under the solo tree: P-1, P-3, P-4 and P-8 concern the leaf kickoff's output, which new trees no longer have, so they mark saved leaf-pair factories (MT-78) | payments | owed |
| SL2-E2 (the API) and SL2-E3 (the screens: pay, receive, the protection strip) | `docs/SLICE-2-PLAN.md` Track E | P-10 ("through the interface"); built in P-7's window | payments | not started |
| SL2-F3: the commitment's cost, and row 186's join check | `docs/SLICE-2-PLAN.md` Track F | P-5 (SN-1 shows the cost) | payments | not started |
| G19: the test MuSig calls out of the signer allow list (S3-6) | `docs/SLICE-3-PLAN.md` 4 R10, 10 | B6, Slice 3's done-when | safe exits | open (6 lines in `tools/signer-boundary-allowed.txt`) |
| OD-33: the held set after an old host backup | `docs/SLICE-3-PLAN.md` 8, D-s3spec-10 | B6, Slice 3's done-when; the owner's (fail-closed default (b) stands) | safe exits | open |
| S3-5: the watch duty's end, and its return once drained | `docs/SLICE-3-PLAN.md` 7 | B6 | safe exits | not started |
| The opt-in host reserve and the exit-cost display (the spare, "Slice 2") | `docs/SLICES.md` "The spare"; `spec/terms.md` tests 33 to 39 | B0-3's owed tests, P-5; its size is reopened under the solo tree (D-solospec-6) | payments | partly in code |
| The join screen saying receiving room is fixed for the factory's life (gap 8c; MT-43) | `docs/LIFECYCLE.md` 5 | SL2-E3, P-10 | payments | not started |
| Slice 1.5's R1 to R8; walkthroughs of S1 to S13 | `docs/SLICE-1.5-PLAN.md` 2.14, 4 | P-8 (R1, R2 in the required set); 0.9's done-when, item 9 | payments | R6 in `regtest-mass-exit.yml`; the rest untracked |
| The payout-at-E slice label in `spec/exit.md` (verification G5; LIFECYCLE L-5) | `docs/SLICES.md` "Independent verification" | the next reviewed `spec/exit.md` pass, within P-7 | payments | owed |
| `PLAN.md` M5: hardening of storage, transport and chain view | `docs/PLAN.md` Milestones | B12 (chain view, tracks S2, S3) and the journal work (#315), step 2 | payments, safe exits | partly |
| Rule profiles beyond Standard; proof of control for public-lobby seats | `docs/SLICES.md` Slice 1; `docs/PLAN.md` "Seats" | B11, track L (step 2) | release (public signet binary) | not started |
| The work list's dedication, interface concept H, the UI/UX review pass (16f), watchtower-readiness requirements (16h) | `docs/PLAN.md` work list | track L and SL2-E3 (concept H, dedication); 16f after 0.9; 16h checked at B5 | release | open |
| README Q11 (the demo wallet after wider Lightning) and Q12 (proof of work against a Tor flood) | `docs/full-scope/README.md` 4 | Q11 after B7 (step 2); Q12 with B12's Tor setting (step 2) | release | open |
| MT-80: the separated mode on other platforms | `docs/MILESTONE-TEMPORARY.md` | with native Windows (D-planfix-7), and macOS in step 6 | release | not started |
| **PROPOSED: a host-funded claim allowance as a factory term** (B2, round 1: on the host's commitment a small incoming payment's output also holds the host's allowance F, spent only through host-signed claim rungs that pay the member today's amount and return the rest to the host, so its claim is protected like a p_min payment; removes the refused band for a member with nothing; leaves the host exposed to a miner-colluding member up to F + 330 per seat and factory, D-claimfuture-12) | `docs/design-2026-12/CLAIM-FUTURE.md` 3, D-claimfuture-5 to -9, -11, -12 | With the claim-safety pieces (#310 9.7, part 1 in #354; B0-17 under P-5): a SAFE spec pass after CE-2. Built before P-9 if the signet run should carry it, else later as a term for new factories | payments | **proposal, owner to decide**: OPEN ruling 107 of `docs/MILESTONE-PLAN.md` 22 (2026-12-23) |
| **PROPOSED: a withheld-release enforcement fund** (A: a fee-paying tower pool that pays a claim's fee through the hooked top-rung twin only when a released payment is on a confirmed, unrevoked host commitment; its trigger cannot prove fraud; a deterrent, never counted toward p_min) | `docs/design-2026-12/CLAIM-FUTURE.md` 2, D-claimfuture-2 to -4 | With the fee-paying tower's pieces (`TOWER-FEE.md` 13, after P-10, safe exits), and only after D-wayout-3's regtest | safe exits | **proposal, owner to decide**: OPEN ruling 108 of `docs/MILESTONE-PLAN.md` 22 (2026-12-23) |

## 5. What can be built now, in parallel, without conflict

"Without conflict" means no file that open work is rewriting. Today's hot files are:
- `core/signing` and `signer/` (2b; the separate signer's A1a, #316 and #329);
- `core/tree`, the channel and the signer's tree hold (the solo tree's code, #320, #332, #334);
- `core/node/chanpart.c` and `core/tree` (the rest of B9b to B9d);
- `core/tower` (SL2-B7, #327);
- `core/node/lobbyslot.c` (2b, track L).

| Work | Lane | Files | Conflict to watch |
|---|---|---|---|
| **Specifications of 4.3's proposal:** `spec/sale.md`, `close.md` and LADDERING for K > 1, the (b′) release, 09's notices and `force_warning`, the timed layer (if in), F9's design note | SAFE (specs touching money; two reviews each) | `spec/`, `docs/` | none in code; settle G1, G3 and G6 at the same time |
| **S1, the pieces with new files:** the codec (S1-4), the process (S1-5), state (S1-7) | SAFE | `signer/client/`, new codec files | S1-1 and S1-2 touch `core/signing` and `program/keys.c`; order S1-2 before 2b's engine rewrite (D-s1design-24) |
| **9a: the planner and F12 in the simulator** | SAFE | new planner files; `sim/` invariants | none; keyless and pure |
| **Track D: Nostr listings** | FAST (SAFE where it changes the pre-join checks) | `ports/net`, the discovery API | lobby files: wait for 2b's lobby part |
| **The LND adapter for Slice 5** | SAFE | a new port | none; the engine side merged (#285) |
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

**Earlier than real money.** The documents already make S1-9b and the host's steps balance-gate items (MT-69, MT-70: "allowed only while the zero-balance gate keeps every member at zero"). The owner's ten-step plan (2026-12-17) says the same: the separate signer's own creation checks come **before any signet member holds a balance** (step P-6). Gate (a) adds the rest of S1 before the main network.

**The owner's earlier words.** On 2026-11-26 the owner put "a separate signer process, before 1.0.0" among the follow-ons of the idle lock (`docs/SLICES.md`, "Key exposure"; `docs/PLAN.md`). On that date "1.0.0" meant the first release. Those lines keep the owner's words, with a bracketed note pointing here. Gate (a) is "before any real money", and its creation checks come before any signet balance; whether the owner meant the whole of S1 before the first public release is for the coordinator to confirm (D-roadmap-13).

### 6.2 Gate (b): before a replaceable leaf, the owner decides how a member with no coin gets through a stalled leaf

**The problem.** In a timed leaf, a host can publish the leaf kickoff and stop. A member with no on-chain coin then cannot push the newest state in a fee spike (`REAL-PAYOUT.md` 2, 10).

**The designer's answer is deterrence only:** the stall must gain the host nothing (1143/13:40; the burn, 1143/16). The two ideas that also get a coinless member paid **are ours, not the designer's:**
1. a **member-keyed bump output** on every leaf version, with a higher fee on each newer version and a relative lock W on the payouts below. It costs host stock (question C, `key_bump_rate`);
2. a **floor payout** on the kickoff output, valid d_max + W after it. This departs from 1242/1:692, which puts no end-date branch on a kickoff output.

**The gate:** the owner answers `REAL-PAYOUT.md` 10 question A (plan draft 5's OD-42), with C (`key_bump_rate`) and D (W). Until then **no timed leaf is signed** (fail closed). "Get unstuck" (#290, merged 2026-12-18) is related work, for today's tree.

### 6.3 Gate (c): before any shared leaf (K ≥ 2), coverage for a member with no coin

**Why before any shared leaf, not only before sales.** OD-40 (whether #215's invariant may be replaced by I1 + I2) and F-2/OD-41 (the uncovered frontier) already bite when a tree with two members in one leaf is created, with or without a sale. Solo leaves (K = 1) are not held by this gate.


- **E (OD-40):** may #215's payout invariant be replaced, for 1.0 only, by I1 (no credit above coverage without the member's own coin) plus I2 (no payout valid before the state it competes with)? As written, the invariant refuses every K ≥ 2 sale (`REAL-PAYOUT.md` F-1).
- **B (F-2, OD-41):** may coverage leave out a frontier that pays nothing by E but that nothing else can spend? This matters only without gate (b)'s floor. The default until answered is no: coverage is counted by E, so every sale to a coinless member needs the member's own reserve coin.
- **C-1 and C-15 in `spec/sale.md`:** no host-alone path on any stock output; one successor txid per stock output for life.

**Tests:** RP-11, R-SA-6, and a member refusing credit above its coverage, with amounts asserted.

**Until the gate passes,** 6a signs no tree with a K ≥ 2 leaf, and 6b signs no sale.

### 6.4 Gate (d): before design 2 leaves the test builds, the owner's final go-ahead

**Today** a release member refuses term 40, design 2's terms record (switch S-A, `core/lobby/member.c`; `docs/notes/d2-open.md` 10). Design-2 lobbies form only in test builds.

**B9b turns that switch.** Design 2, its payouts, the kickoff payout and the exit-fee rule all rest on the tentative decisions of 2026-12-07 and after.

**The gate:** before the B9b PR that lets a release member accept term 40 merges, the owner confirms those decisions as final in writing, and the B9b PR body cites that confirmation. Without it, S-A stays as it is.

### 6.5 Gates already in force (not changed here)

- the balance gate, before `UNPROTECTED_MAX` lifts in any run (`docs/SLICE-2-PLAN.md` 0.1, rebuilt 2026-12-21 from plan draft 5 3 and the pull requests);
- the signet cap condition, pending the owner: until the owner chooses (i), (ii) or (iii), every signet member stays at or below `UNPROTECTED_MAX` even after the balance gate closes (`docs/SLICE-2-PLAN.md` 0; C3 of the audit). Gate (a)'s "the rest before the main network" (6.1) does not decide it;
- the public signet binary's gates (plan draft 5 5, track R; the parts in the repository are listed in 0.9's done-when, 1.1);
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

The full list, file by file, is in the PR body. The `[MILESTONE-ONLY]` markers MT-35 (`docs/DESIGN.md` 16), MT-38 (`docs/SLICES.md`) and MT-39 (`docs/PLAN.md`) mark the old release names in those places. This PR first retired them; #324 (merged 2026-12-18) kept them, reworded for the owner's build order, and this PR now keeps `main`'s wording. MT-03 and MT-28 also stay: they mark the specifications.

### 7.2 Proposed for the specifications (normative; not edited here)

`spec/PROTOCOL.md` 14 already says that "1.0.0" in the specifications means the first milestone. The proposal: in each specification's next reviewed pass, replace the labels by the same rule, keeping MT-03 and MT-28 until then. The places are listed in the PR body, by file and line.

## 8. Decisions

- D-roadmap-1 [OPTIONS] The name of today's milestone — designer: his first version was "just laddered timeout trees" (1143/29); `full-scope/README.md` 5 offers 0.x numbering, two names, or a codename, and recommends 0.x with "0.9 Timeout tree" — options: (a) 0.9 "Timeout tree", 1.0 for the whole; (b) 1.0-core and 1.0-full; (c) a codename — choice: (a), because version numbers then mean what users expect and 1.0 is the first release fit for real money — **decided by the owner: (a), 0.9 "Timeout tree"; never "1.1"** — revisit: closed.
- D-roadmap-2 [OPTIONS] How to fix plain documents before the owner picks the name — options: write "0.9" now; write the neutral "the first milestone" and "1.0"; wait — choice: the neutral words, since the owner has already said 1.0 is the whole (2026-12-09, 2026-12-17) and the neutral words do not presume the name; the owner has since chosen 0.9 "Timeout tree", and "the first milestone" means 0.9; MT-35, MT-38 and MT-39 stay as #324 reworded them on `main` (7.1) — revisit if the owner wants "0.9" written out in the plain documents.
- D-roadmap-3 [OPTIONS] The build order, and specifying the whole first — owner, 2026-12-17: the order is **decided**: payments, safe exits, renewal, then receiving room (JIT channels a rare fallback), then shared leaves and liquidity sales; plan draft 5: milestone first, the timed layer's spec moved earlier only if it is taken in — options still open: specify the K > 1, sale, (b′) and timed-layer specs before 4a's spec is accepted, or specify each with its slice — choice: proposed, specify first (4.3), because it avoids specifying and auditing the sale steps twice and keeps rotation designed for K ≥ 1; the build order itself is the owner's decision and is not reopened here — revisit if the K > 1 specs cannot be accepted before 4a's spec is due.
- D-roadmap-4 [UNCLEAR] The replaceable leaf (one timed layer) in 1.0 — owner Q21 (a): "at most one timed layer"; full-scope README 1.1: conditional, if signet shows stock running out; plan draft 5: recommended out; the owner, 2026-12-17: "the full superscalar experience by v1.0" — options: (a) out; (b) in, specified with 6a and 6b, built after 6b; (c) in, built before 6b — choice: recommend (b), because the owner's 2026-12-17 words ask for the full experience and (b) costs no extra specification under option C, while (c) puts about two to three months on the critical path (plan draft 5's estimate, quoted); the decision is the owner's (question 2 of the summary). Until answered, option C specifies it and gate (b) keeps it unsigned — revisit at the owner's answer, or if signet shows the stock never runs short between renewals.
- D-roadmap-5 [UNCLEAR] Local multipath — MT-71 says it is removed at Slice 6a (sales give a member several channels); `full-scope/README.md` 1.1 says "later"; the designer: needed once a member holds several channels (1242/1, as `spec/payment.md` PW-D8 cites) — options: in 1.0 with 6a; after 1.0 — choice: none here; listed as gap G8 for the 6a spec step to settle. Fail closed until then: one channel per payment, with the limit shown — revisit at 6a's spec.
- D-roadmap-6 [DEVIATION] Splicing inside a factory — the designer: "it is not safe to use internal splicing inside offchain mechanisms" (1143/16); `PLAN.md`'s old 1.1.0 row listed "splicing and channels opened on demand" — options: keep splicing in 1.0; drop it — choice: proposed out of 1.0 (the `PLAN.md` row says so and points here); sales open new channels instead (`DESIGN.md` 7). Channels opened on demand (JIT) are **not** proposed out here: they are in 1.0, first in the receiving-room phase after renewal (owner, 2026-12-17; D-roadmap-11) — revisit if a splice design is found that a sockpuppeted party cannot invalidate.
- D-roadmap-7 [OPTIONS] What "design 2 leaves the test builds" means for gate (d) — options: B9b's switch S-A (a release member accepts term 40); B9d's switch (balances on); the public signet binary — choice: S-A at B9b, the first point at which a release program can join a design-2 factory, so the owner's confirmation comes before any release user meets design 2 — revisit if the owner names another point.
- D-roadmap-8 [UNCLEAR] Grouping members by online hours (1242/1) is placed nowhere — options: 6a's spec; after 1.0; out — choice: proposed for 6a's spec (gap G1), because K > 1 sales depend on leaf partners being online — revisit at 6a's spec.
- D-roadmap-9 [UNCLEAR] Derived payout addresses are "not yet designed, not scheduled" (MT-34), while plan draft 5 places them in 4b — options: 1.0 (4b); after 1.0 — choice: 1.0, in 4b, as owner decision 6 staged them right after the first milestone; a design note is needed first (gap G7) — revisit if the owner keeps one payout address for 1.0.
- D-roadmap-10 [CRITICAL] Solo and shared leaves are one leaf slot, not two modes — owner, 2026-12-17: solo leaves are the first stage of shared leaves, not a separate mode, and a leaf slot must hold either; PR #295's D-sololeaf-6 chooses "a per-factory lobby term (solo or shared(K))", record 52 values, with a mix inside one tree later — options: revise #295 so the tree's spec (P-3) defines a leaf slot that holds a solo or a shared leaf from the start; keep #295's per-factory term — choice: revise #295 (the owner's words rule) — **status 2026-12-18:** #295 was revised to put the question to the owner neutrally; the owner took the solo leaf (question 1), and the merged spec (#309) fixes a slot's kind at creation, with a per-member slot kind kept in the format for the shared stage — revisit at 6a's spec, where the shared kind is added to a slot.
- D-roadmap-11 [OPTIONS] Where JIT channels sit — **decided by the owner, 2026-12-17**: "build jit first but keep it a rare fallback, an option we all allow and are setup for and exhibit in the wallet but isn't necessarily the norm with shared leaf balances replacing it"; the designer makes the on-chain JIT channel the universal fallback (1143/7, 1143/9, 1242/2); `13-receiving-room.md` (PR #296, D-liqplan-1) proposed the same place — options were: after renewal, before shared leaves; with shared leaves; after 1.0 — choice: the owner's: one receiving-room phase after renewal, JIT first (F13), then shared leaves and sales; every wallet and host supports JIT, the wallet shows it, and it stays a rare fallback — revisit only if the owner reopens it.
- D-roadmap-12 [UNCLEAR] Step P-4, "the payment-rescue decision" — named by the coordinator: the private study "rescuelimit" (how much a wallet may spend to rescue an incoming payment; not in the repository), balance-gate item B0-17 and PR #260; since then the owner rejected a trust allowance, and the claim-safety study (#310) and the replacement-cycling direction (#333) are open — options: those, as named — choice: P-4 cites them; the money rule itself (the rescue limit) is the owner's and still open — revisit when the study is finished and the owner answers.
- D-roadmap-13 [UNCLEAR] What the owner meant on 2026-11-26 by "a separate signer process, before 1.0.0" — then "1.0.0" meant the first release; this file's gate (a) is "before any real money", with the creation checks before any signet balance (P-6) — options: the whole of S1 before the first public signet binary; before any real money; the creation checks before signet balances and the rest before real money — choice: the owner's words are kept as dated quotes with a bracketed note, and gate (a) is kept unchanged; the coordinator to ask which point was meant — revisit at the answer.

**Added 2026-12-21 (the plan audit's fixes; docs only, no rule changed):**

- D-planfix-1 [UNCLEAR] B0-12, B0-18 and B0-19 are defined nowhere — evidence: no commit on any branch, no pull request body or review, no file under `spec/` or `docs/`; only the range "B0-1 to B0-19" (#294) — options: (a) treat each as open, so the gate cannot close until each is defined or withdrawn; (b) renumber the list to what is known; (c) guess their contents — choice: (a), fail closed, never invent; the list keeps its numbers, and owed item O-1 (`docs/SLICE-2-PLAN.md` 0.1) asks the coordinator to define or withdraw each — revisit when plan draft 5 section 3 is put in the repository or the owner withdraws the numbers.
- D-planfix-2 [UNCLEAR] B0-7 and B0-11 have readings, not definitions — B0-7: `spec/local-api.md` 4.10 and D-235-3 point to "the rung comparison", while "T-B0-7" names B0-10's tests; B0-11: #205 reads "the failed-channel test asserts amounts" (met), and F3 reads "the forcing notice" (not started) — options: pick one reading each; keep both open — choice: B0-7 as the rung comparison (the only item-level citation); for B0-11 both readings are kept, and the item stays open until the notice is wired or the plan's wording shows it is not part of B0-11 — revisit with the plan's wording.
- D-planfix-3 [UNCLEAR] What 0.9 contains, and its binary criteria — ROADMAP 1's 0.9 row has no renewal, `PLAN.md`'s first-milestone row put M4 in it, README 5 option (a) puts renewal at 0.5, and the name quotes "just laddered timeout trees" — options: renewal in or out of 0.9 — choice: out, as the owner's 0.9 row and build order read (steps 1 and 2 only); 0.9's done-when (1.1) is written from the documents, and track R's binary criteria are not in the repository, so #40 stands in — revisit when the owner reads 1.1, or when track R is written down.
- D-planfix-4 [OPTIONS] Where many factories and rolling forward sit (C4) — `SLICES.md` and `PLAN.md`: with renewal (step 3); 4.4: 9a in step 2, 9b in step 5 — options: (a) 9b in step 3; (b) 9b in step 5, with 9a's planner live in step 3 — choice: (b), tentatively, since 9b needs 4b and Slice 5 and the owner's order names only "renewal" for step 3; both documents now say so with this tag — revisit at the owner's answer.
- D-planfix-5 [OPTIONS] G1, grouping by online hours — options: 6a's spec; the observed-hours record in 4a's spec, used at 6a; after 1.0 — choice: the record in 4a's spec (proposed) — revisit at 4a's spec.
- D-planfix-6 [OPTIONS] G5, the restore gap scan — options: a balance-gate condition (P-5); Slice 3 — choice: the balance gate (proposed; listed in `SLICE-2-PLAN.md` 0.1's second table for confirmation) — revisit if the owner keeps it in Slice 3.
- D-planfix-7 [OPTIONS] Native Windows — options: step 2 with the public signet binary; step 6, the release phase — choice: step 6 (proposed), because the separated mode (MT-80) and packaging are release work — revisit if the owner wants Windows testers on signet.
- D-planfix-8 [OPTIONS] `PLAN.md` M6's "our public host" — options: run by the project from the first public signet binary; left to outside hosts — choice: the project runs one, on signet only, as M6 wrote it — revisit with the owner and the legal step before any main network host.
- D-planfix-9 [UNCLEAR] The regtest suite as a required check (owner Q3 A) — `deep-checks.yml` says "never required for a merge" and no later decision was found — options: record it as owed; make the CI change now — choice: record it as owed at P-8, with the CI change pending; no CI file or setting is touched by a docs change — revisit when seven runs in a row are green, or if the owner changed the decision.
- D-planfix-10 [OPTIONS] What SN-5's "paid exactly what was owed" means with the host gone (amended in fix round 1) — options: (a) owed from an independent ledger (the payments harness's ledger, #343: opening balance, plus received, less sent, plus released payments m1 holds the secret for, plus outgoing refunds by timeout), the commitment checked against it, received measured over every script m1 controls (wallet coins included), less only fees that are on chain, recorded, shown before sending (re-priced fees shown again) and within the preset's fee limits and the absolute fee cap or approved when asked (`SLICE-3-PLAN.md` S3-T4 (a), S3-T12 (ii)); (b) owed read from m1's last signed commitment, as first written, which cannot catch a payment lost in both m1's record and its commitment; (c) the whole balance at no cost to the member, as for an answered `close_request` — choice: (a), since with the host gone nobody else pays above what is pre-paid, (b) trusts the state under test, and (c) is S37's case; the wait-for-E branch asserts "at least owed"; SN-5 runs at or below the cap until the gate and the signet cap answer allow more — revisit at the Slice 3 reviews, or if the preset's fee limits change shape.
- D-planfix-11 [DEVIATION] `PLAN.md`'s 1.0 and After-1.0 rows restored with updates — the rows dropped by the merge 6b9f27d5 (#294's text) — options: restore verbatim; restore with the facts merged since — choice: restore with updates. The solo leaf is now taken (#309). F9 is placed in 4b. The 127-member stage, PTLCs (proposed) and splicing a JIT channel (proposed) are added to After 1.0. The first-milestone row no longer counts M4. Main's newer build-order paragraph is kept — revisit if the coordinator wants #294's exact wording.
- D-planfix-12 [UNCLEAR] A signet run at the cap and SN-1, SN-3 — position: SN-1 and SN-3 each assert a balance rising above the cap once the tower acknowledges, which a run held at the cap cannot do (and the wallet sends no blobs yet) — options: (a) a run at the cap passes their cap-holding parts only, and records them partly passed, their above-cap assertions owed; (b) count a capped run as passing them; (c) drop the above-cap assertions — choice: (a): (b) closes Slice 2's done-when early and (c) loosens a check — revisit when the owner answers the signet cap condition.
- D-planfix-13 [DEVIATION] "Partly" for any gate item with an owed part — position: the first draft marked B0-1, B0-3, B0-4 and B0-15 merged and B0-14 merged in two places while parts tied to the gate were owed — options: (a) "Partly: merged X; owed Y", only merged counts as closed; (b) "Merged (Y owed)" — choice: (a), so no status word closes the gate early; owed items O-1 to O-3 ask the coordinator to define or withdraw B0-12, B0-18, B0-19 and to confirm B0-7's and B0-11's readings — revisit when the list's original wording is found.
