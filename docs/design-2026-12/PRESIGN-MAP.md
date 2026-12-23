# Pre-signing map: every pre-signed transaction, its fee handling, and the tower's procedure

Study note, 2026-12-22, job `presign`; fix round 1 the same day (job `fix373`, after the two NACK reviews rev373a and rev373b); fix round 2 the same day (job `fix373b`, after both re-checks NACKed the late ladder and the tower procedure of round 1); fix round 3 the same day (job `fix373c`, after both second re-checks NACKed the interplay of claim and late ladders and the tip rule); fix round 4 the same day (job `fix373d`, after both third re-checks NACKed the height rule's delay direction and PSM-3's floor); fix round 5 the same day (job `fix373e`, after both fourth re-checks NACKed the clock's trigger, backed rungs counted from the high tip, and decisions resting on one server's mempool answers); fix round 6 the same day (job `fix373f`, after the fifth re-checks found two more inputs the rule did not cover, fee readings and the own node's `node_lag` drop: round 6 lists **every** external input and checks both invariants against one lying source per input, by exhaustive search). Sections 8 to 13 map each finding. **SAFE lane, documents only.** It changes no spec, code or test of the product. It adds one arithmetic script (`tools/presign/model.py`) and its CTest (`presign_model`). Every choice here is **PROPOSED** and labelled D-presign-11 onwards (D-presign-1 to -10 are `docs/notes/presigned-safety.md`'s, on main).

**The owner's ask (2026-12-22).** After approving automatic pre-signed spends as a labelled exception (A16): "we need to study where pre-signing is safe and appropriate, and where we can sign at different fee levels without making it a nightmare, and then the watchtower can pick based on conditions or follow its P2A instructions; do we have all that planned too? get it all taken care of."

**The owner's approval (2026-12-22, decision A16, register row D-chat-24).** Automatic pre-signed spends are APPROVED as a labelled exception, on four conditions: **confirmed once at join; limited to winning the member's own claim or payout; within the member's caps; every spend logged and shown.** This map registers the claim, backed and coin rung family under that exception (section 2.4). "A16" here is the owner's decision, not act A16 of `docs/ux/SLICE-1.5-2-UX.md` 1.2 (the host forcing a silent member out); D-presign-25 records the clash of names. The register row is the coordinator's to write; this note cites it as the brief gives it.

**Built on.** These are the sources. Open branches are cited at the head commit read.
- On main (`89e2fb8c`):
  - `spec/channel.md`, `spec/exit.md`, `spec/safety-rule.md`, `spec/watchtower.md`;
  - `CLAIM-SAFETY.md` (#310) and `CLAIM-FUTURE.md` (#356);
  - `TOWER-BUILD.md`, `WATCHTOWER.md`, `THREAT-MODEL-2.md`, `EXIT-FEES.md`, `LADDERING-DESIGN.md`, `SOLO-TREE.md`, `DESIGN-2-BUILD.md`, `KICKOFF-PAYOUT.md`, `REAL-PAYOUT.md`;
  - `docs/full-scope/02-liquidity-sales.md` and `03-timed-levels.md`;
  - `docs/ROADMAP-1.0.md`;
  - `docs/notes/presigned-safety.md`, the earlier note on what runs while the wallet is locked;
  - the signer: `signer/policy.c`, `signer/sweep.c`, `signer/tower.c` and the headers in `signer/include/gazpacho/`; the tower: `core/tower/blob.c`, `member.c` (#327).
- Open branches:
  - `CLAIM-WAYOUT.md` (#347, `262f0219`);
  - `TOWER-FEE.md` (#348, `8cd70d5c`);
  - `NO-REFUSALS.md` (#359, `b4812289`);
  - `LH1-STUDY.md` (#360, `bc3b694c`);
  - **the LH-1 spec** (#374, branch `lh1-spec`, `8b6f18d3`; re-read at `14e170f9` for fix round 3: the drop rule "until done", D-lh1spec-30): `exit.md` 4.4b (LHR-1 to LHR-14, 4.4b.5b), `channel.md` 4.7, `watchtower.md` 2.2 and 2.7, vectors LH-1 to LH-9 (`tools/spec-vectors.py` run at that head: LH-7's signed last rung is 300 bytes serialized, 146 vB);
  - `R-RECONCILE.md` (#363, `bd93f908`);
  - `PAYOUT-FEE-SETTING.md` (#344, `08f8ab91`);
  - `FEE-TIMING.md` (#368, `6f0a1eda`);
  - `COVER-1.0.md` (#369; asked at `bff58fd6`, read at `5953a9fa`, see D-presign-18);
  - `CLAIM-FLOOR.md` (#355);
  - `GRIEFING-AUDIT.md` (#370);
  - `HOST-ECONOMICS.md` (#367);
  - `AFTER-1.0.md` (#371, `77d5f45e`).

**Names.** "LH-1" below is LH-1 option (b), the member-only late leaf, as #374 specifies it; "the late ladder" is its LHR-4 ladder, whose shape waits on rulings 3 and 4 (D-lh1spec-3, D-lh1spec-4).

**Marks:**
- [C]: a spec or merged design on main.
- [PR n]: an open pull request.
- [B]: built on main.
- [R]: reasoned here.
- [A]: an assumption, named in the model.

## Contents

- 0. In one screen
- 1. Inventory
- 2. Safe and appropriate: the rules, and every transaction that breaks one
- 3. Fee levels without a nightmare: sizes, counts, and one standard scheme
- 4. The tower's choice: a decision procedure
- 5. Planned or not
- 6. Measurements and hostile cases owed
- 7. Decisions
- 8. Fix round 1: each review finding
- 9. Fix round 2: each re-check finding
- 10. Fix round 3: each second re-check finding
- 11. Fix round 4: each third re-check finding
- 12. Fix round 5: each fourth re-check finding
- 13. Fix round 6: each fifth re-check finding

---

## 0. In one screen

### What the map finds

- **There are 30 rows in the inventory. 24 of them are pre-signed transaction classes** (23 signed, and row 6, the anchor-only child, prebuilt with no signature).
  - Six rows are not pre-signed and are listed only so nothing is missed:
    - the host's timeout leaf on the member's copy (row 11);
    - the host's penalties (row 13);
    - the cover refund, an output of the cover rungs (row 19);
    - sweeps (row 24);
    - the locked watcher's actions (row 25);
    - live children (row 26).
  - Of the 24 pre-signed classes:
    - 8 are built on main;
    - 3 are specified, or built only on an open branch (the distribution, the host's timeout at D, the claim ladder);
    - 13 are specified elsewhere, designs or ideas (rows 4, 15 to 18, 20 to 23 and 27 to 30).
- **Three fee mechanisms cover every class:**
  - **one rate R plus a P2A anchor**: the tree, the distribution, the payouts, the commitments, the renewal transaction, the sale steps and the poisons (owner decision 3);
  - **the penalty profile**: 10, 20, 50 and 200 sat/vB, the owner's exception of 2026-12-17;
  - **value-capped ladders** under the owner's exception of 2026-12-22 (A16): the claim schedule (×1.5 from 0.11 sat/vB up to the value less 330) for claim, backed, coin and cover rungs; and LH-1's late ladder on its own LHR-4 schedule (10·2^j sat/vB, cut at half the value, last rung V − 330), which still needs rulings 3 and 4.
  - Everything above a pre-signed rate is paid live by a child: from the member's wallet, the host's wallet, or a fee-paying tower's coin.

### Rule breakers (section 2)

- **The claim, backed and coin rungs are now an approved exception** (A16, D-chat-24) to "one pre-signed rate", under its four conditions. What remains owed for them is the register row per class with its bound, the join confirmation, the log, and one [UNCLEAR]: what "within the member's caps" means for a claim ladder (D-presign-24).
- **Still needing an owner ruling:**
  - **Cover rungs (#369):** host money, and a member who mines takes F + 330 per seat. A16 covers the member's own spends; it does not reach host-signed rungs. D-cover10-6, [CRITICAL] there.
  - **LH-1's late ladder (#374):** it takes the host's side, so it is neither the member's own claim nor its payout. Its last rung pays above the half-value cut (ruling 3) and its several rates need ruling 4.
  - **The hooked twin (#347):** pinnable once a helper stops; its v2/v3 replacement is unverified. Not in the default.
- **Breaking a rule without a ruling to ask:** the renewal transaction's stale tier 2 (`LADDERING-DESIGN` 8.6) and the withheld co-signed close (row 29) are R5 residuals; the destroying timeout (N) relies on the relay of a value-carrying OP_RETURN, doubtful only where `-datacarrier=0`.
- **Under a condition:** the kickoff payout at K ≥ 2 (kept for saved K = 1 leaf pairs only); the tower's pre-signed child ladder (#348 (c), bounded by the operator's daily cap); the host's pre-signed sweep ladder (LHR-9 ruling 5 (c), only if chosen).
- **Policy-exposed but not breaking:** every R-rate parent relies on 1p1c package relay whenever the mempool floor is above R, and at R = 0.1 its anchor-only package (0.69 sat/vB) is below a 1 sat/vB floor, so it needs a funded child. The 240-sat P2A sits exactly at its dust value; 330-sat keyed outputs sit exactly at P2TR dust.

### Storage per update (section 3, `tools/presign/model.py`)

- **Today (built), each counting tower:**
  - receives and keeps **10,272 bytes per channel update**: the 9,232-byte padded state blob and the 1,040-byte backup blob;
  - that is 20,544 bytes for the required two towers.
- **The phone:**
  - signs 12 signatures and keeps about 2 kB of penalty rungs for a typical state;
  - signs 54 signatures and keeps 7.7 kB at the fullest state.
- **LH-1 in 1.0 adds, per update and per tower, about 18 kB received** (one late blob padded to `late_blob_size`, #374 `watchtower.md` 2.7, which says "about 18 kB" and pins no figure; the model takes 18,432 [A]: 60 records of 305 bytes and the 54-byte point record, 18,354, padded to 1,024 as `state_blob_size` is, D-presign-33): **28,720 bytes received per update** instead of 10,272.
  - If the member deletes each late blob once it holds the revocation secret (LHR-5), a tower keeps 10,272 bytes per update plus at most two standing late blobs, 36,896 bytes per channel.
  - If the member keeps revoked commitments' late blobs to their `retain_until` (D-lh1spec-11's MAY; at 14e170f9 #374 keeps a late blob until it is done by 2.7's drop rule: T revoked, X spent by anything but T, or T's claimed outputs spent, all buried; a tower keeps a confirmed T's blob past `retain_until` until its claims settle), a tower keeps all 28,720 bytes per update.
  - Templated late blobs (about 6 kB, 16,348 bytes received) are after 1.0 (PSM-7).
  - The member: 33 bytes of backup per update (plus 44 per host-offered payment, at most 418 bytes held), 24 more signatures in a typical state, 60 at the fullest; its journal holds the ladders of at most two unrevoked commitments (up to 2 × 18 kB, dropped at revocation).
- **At 1, 10 and 100 updates a day**, a tower keeps 0.31, 3.1 and 30.8 MB per channel after 30 days today; with LH-1's blobs left to expire, 0.86, 8.6 and 86.2 MB. After a year at 100 a day that is 375 MB today and 1.05 GB with expiring late blobs.
- **A received payment adds** 4.2 to 11 kB of claim rungs (13 to 34 rungs). Unpadded, the blob's size tells the tower p; padded to one `claim_blob_size` of 13,312 bytes it tells nothing (PSM-10, a gap with options).
- **Signing time is measured nowhere in the repository.** The model assumes 0.25 ms per signature: 3 ms a typical update, 28.5 ms at the fullest with LH-1. PSM-M3 measures it.

### The tower's choice (section 4)

- **Two pre-signed transactions conflict exactly when they spend a common outpoint** (fix round 3, 4.6 TR-6). A tower only ever sends **its own scheduled rung** of a ladder it holds; whether that replaces a conflicting spend is the node's decision (BIP 125: at least the incremental fee × its size more). It never adopts, re-sends or climbs from a transaction it does not hold, and **never yields to, or waits on, a rung it does not hold**. The claim ladder and the late ladder of one host-offered output are two independent schedules on two paths of one outpoint: each holder runs its own, and the mempool keeps at most the higher of the two scheduled rungs.
- **Two invariants, every input** (fix rounds 6 and 7, TR-7 (c)). No single dishonest or stale source, the own node included, whatever it lies about, can **(i)** cause the loss of the payment (or of a penalty), or **(ii)** cause a spend of the member's balance (a backed or coin rung) or an expensive rung (the last late rung) earlier than with honest sources; **everything else it can cause is an overpayment of at most one schedule step, or an alert.** TR-7 (c) lists every external input the procedure reads (headers and heights, the commitment's confirmation, liveness and lag, mempool acceptance, refusals and their reasons, fee readings, transactions seen, the spend status, time), each with its rule and its worst case per direction, and checks every fact the procedure names against those rows (the completeness list); the model runs every input's lies, from a server and from the own node, against every source set and scenario and checks both invariants mechanically (table I). They hold with a **full source set**: three counted sources answering (the own node and two servers, or three servers). With two sources one cannot be outvoted; the wallet shows the standing alert `sources_short`, and the named residuals stay (4.6c).
- **The commitment's confirmation** (fix round 7, 4.1 item 10). c, the height every schedule counts from (and s for an HTLC transaction, and a parent's confirmation), counts only from a **proven** inclusion: a Merkle proof, or the block itself, checked against a header the tower holds. A report without one counts for nothing. The **confirmed c** is a proven inclusion in a block two counted sources hold, on the confirmed chain; it alone sets the expensive steps, the step-down floor and G-2's anchor. The **ordinary c** is the confirmed c with a full source set, and otherwise the **earliest** proven inclusion on any checked chain, so no ordinary step and no penalty starts late. One source reporting c late, early or not at all then moves nothing with a full source set (model: one server's unproven report 20 blocks late lost the late output, 40 early sent V − 330 at c + 92).
- **Height: two tips, one per direction** (TR-7, fix rounds 4 to 7). **Ordinary steps follow the ordinary tip**: with a full source set the confirmed tip (fix round 6: one lying-high source then hastens nothing, and one stale source holds nothing back); with two servers and no own node the high tip, the highest checked height any one counted source reports. Either way a clock fallback starts only when the tip has not risen for **100 minutes** of monotonic time (a gap 10-minute blocks leave about once in 22,000 intervals) and then adds **one block per 20 minutes**, half the target rate, and a jump of several blocks moves a climb **one** rung (fix round 6, catch-up: a jump is a wake, TR-8). They are every claim rung, every late rung below the last, and G-6's wake. Being early costs at most a higher rung of a ladder consensus already caps; being late loses the payment. **Expensive, irreversible steps run on the confirmed tip alone** (any two counted sources agreeing on the header, the own node counting as one source, like a server; fix round 7: the own node alone confirms nothing), never on the high tip: the last late rung (V − 330) and every backed or coin rung, whose G-2 count starts from facts no one server moves (fix round 5). Unconfirmed, the holder sends the highest ordinary rung and alerts.
- **Mempool answers decide nothing alone** (TR-4, fix round 5). Every block the scheduled rung goes to **every** counted server and the own node, whatever any of them says is already there; a non-final refusal steps down only on the path that gave it; a rung counts as **placed** only on the own node's acceptance or two counted servers'. The own node is **never** dropped as a submit path or as a height source because another source disagrees (fix round 6, rev373a M-16): a disagreement raises an alert and both are used. **The own node is one source, not a judge** (fix round 7): it is taken as right only about what it validates itself (its headers are valid on the branch it follows; what it accepts or refuses as non-final is right on that branch); its fee estimate, its view of which branch is the network's, its relay and its spend report can be stale or wrong, and the model searches its lies on every input as it does a server's. **Fee readings** (G-1's start, its risen-reading step, paid live children) are the **lowest** current reading of the own node and the counted servers, and only when at least two give one; otherwise none (fix rounds 6 and 7, rev373b R5-M1, R6-M2); one high reading, the own node's included, moves nothing. The output's spend stops a holder only on two counted sources' report. **The whole rule is one table (TR-7 (c)): every input, what one dishonest or stale source can cause in each direction, the bound and its hostile case.** With a full source set no single source, the own node included, makes any rung reach a mempool earlier than with honest sources (model table I).
- **Penalties:** every matured rung, every block, from the first proven confirmation of the revoked commitment (or its HTLC transaction).
- **Claim ladders (TR-2):** #359 G-1's start (the lowest matured rung that clears the holder's reading), then one rung per new block of the ordinary tip left unmined, **never above the height schedule** (the highest rung matured at the ordinary tip; a rung not matured on the real chain is refused, and the holder steps down on that path). Backed and coin rungs **only under G-2 as written, on the confirmed tip alone**: once this holder's coinless top is placed (own node, or two servers), counted from max(the confirmed tip then, the top's maturity height c + 2·top), 2 confirmed blocks unmined; never first. A holder never reads another holder's rung (TR-5). Never against a revoked commitment (G-4).
- **Late ladders (TR-1):** one rung per k = 12 blocks from max(L, c), as LHR-4's lock times step, whatever the market; **a fee spike never causes a jump**; **the last rung (V − 330) only from tip max(b0 + (R − 1)k, O − k − 1), c + 132 at signet values: the final 12 blocks before the host's own path opens at O (mined alone in 11 of them, racing the host in block O)**, and only on the confirmed tip; the rungs below it step on the ordinary tip. For c ≤ L this is exactly #374 2.7's "each rung as it becomes valid"; for c > L it is a proposed change to #374 (D-presign-29), which #374 could make a consensus rule with relative locks (D-presign-31).
- **A holder that wakes late** (TR-8) sends the rung its schedule gives for the current tip, never above: the late ladder's TR-1 rung, the claim ladder's G-1 start. Never a backed rung or the last late rung first.
- **Payouts and the member's own tree steps** go only through a fee-paying tower's live P2A child, inside the member's signed bump order (#348 8.2) and the tower's signer caps; never for the host's transactions; billed only for a child mined with its parent.
- **Roles (primary, backup after CLIMB = 2) apply only to paid live children**, with #348 6.2's condition word for word. Replacement: claim rungs are v3 (TRUC), late rungs v2 signalling BIP 125 (nSequence 0xFFFFFFFD), penalty rungs signal through their BIP 68 locks; every rung of a send set pays at least the 0.1 sat/vB incremental fee × its size more than the one before (Core 29.1's default, the owner's low point; **the old 1 sat/vB is an observation, never a floor**, D-presign-27).
- **The #368 monitor levels** never change a pre-signed ladder or the presets; they move only optional host work and what is shown.

### Top gaps, with their tags (section 5)

1. **PSM-1 (1.0, register; SAFE):** one register row per class under A16 (claim, backed, coin), each with its bound, its chooser and its join confirmation; and the owner rulings A16 does not settle: cover rungs, the late ladder (rulings 3 and 4), the meaning of "the member's caps".
2. **PSM-2 (1.0, spec; SAFE):** one tower procedure in `spec/watchtower.md` for every blob kind, the conflict rule, the two tips (high and confirmed) and the ladder schedules (TR-1 to TR-8), and every sentence of sections 3.2, 10 and 12 that the procedure contradicts. The changes it needs in the LH-1 spec are PSM-12, those in #359 and CLAIM-SAFETY PSM-13.
3. **PSM-3 (1.0, build; SAFE):** a relay-policy guard that tests each held rung for relay alone or as 1p1c, for replacing the rung below at the incremental fee, for the package rate with the child actually available, and for dust. **For pre-signed ladders it only alerts**: it never removes a rung from the send set (TR-3, fixed at 0.1 sat/vB), and an unknown server policy is reported as unknown, not assumed to be 1 sat/vB.
4. **PSM-10 (1.0, spec + build; SAFE):** the claim blob's size: CLAIM-SAFETY 6.4 pads it to `state_blob_size`, which the fullest ladder does not fit; unpadded it leaks the payment's size.
5. **PSM-11 (1.0 if LH-1 ships in 1.0; SAFE):** the locked watcher carries the late ladders, or the residual "locked and towers silent: no late sweep" is shown.

After 1.0: PSM-7 (templated late blobs), PSM-9's re-sign path beyond renewal, PSM-4 if fee-paying towers leave 1.0. **Spec changes asked of other branches** (rows, not made here): PSM-12 to #374 (D-presign-29, -30, -31, -33, the LH-1 spec changes); PSM-13 to #359 and CLAIM-SAFETY (D-presign-32); PSM-2 for `watchtower.md` as a whole (D-presign-34, the tip).

---

## 1. Inventory

### Column key

- **Signs / when:**
  - J: at join, in the creation round;
  - U: per channel update;
  - Rel: at the release of an incoming payment;
  - Arm: when a tower arms an incident;
  - Sale: at each liquidity sale;
  - Live: signed and sent at once (not pre-signed).
- **Holds:**
  - Ph: the member's phone or wallet (journal);
  - LW: the locked watcher's bundle (`watch.gzw`) or penalty file (`watch.gzp`);
  - T: counting towers (two or more, never the host's);
  - H: the host.
- **Fee:**
  - R: one pre-signed rate R. R is a lobby term: 0.1 sat/vB on signet; #344/#363 propose 2 to 5 sat/vB for the main network.
  - P2A: a keyless 240-sat anchor.
  - KA: a 330-sat keyed anchor.
  - CS: the claim schedule (×1.5 from 0.11 sat/vB, top = value − 330, BIP 68 lock 1 + 2j).
  - PP: the penalty profile (10, 20, 50 and 200 sat/vB, locks ⌊k·(W−26)/3⌋, half-value cut).
  - LL: the late ladder (#374 LHR-4: 12 rungs, nLockTime L + 12j, min(10·2^j sat/vB × 146 vB, ⌊V/2⌋), last rung V − 330).
- **Status:**
  - built: code on main;
  - branch: code on an open PR;
  - specified: in a spec on main or on an open spec PR;
  - designed: in a design document;
  - idea: named only.
- **Auto act:** the act class of `docs/ux/SLICE-1.5-2-UX.md` 1.2, for a spend the app makes without a click.

### 1.1 The table

| # | Transaction | Signs / when | Holds | Pays to (fixed?) | Fee mechanism | Worst a holder can do | Status | Sources |
|---|---|---|---|---|---|---|---|---|
| 1 | **Tree transactions** (root, kickoff, leaf kickoff; design-2 solo tree) | every member and the host, MuSig2, J | Ph, LW (exit path), H; a tower keeps an encrypted factory backup only | the next tree outputs: fixed | R + P2A; v3, nSequence 1 (C8). Above R a TRUC child: anchor-only (keyless, about 1.1 to 1.34 sat/vB) or a funded one | Publish early: forces an exit at its own cost, steals nothing. Pin the anchor with about 234 sat (EXIT-FEES 2; HH-4m) | built (#320, #332); solo tree refused by the signer until its rows are in (S-A) | exit.md 3.1, 3.1a, 5.1, 5.9; safety-rule.md C8; SOLO-TREE 0 |
| 2 | **Distribution transaction** (spends the funding output at E, design 2) | as 1, J | Ph, LW (step kind 5) | one output per member's payout script: fixed | R + P2A; lock time E, nSequence 0xFFFFFFFE | None before E (lock time). After E: publish it, which is its purpose | specified; the signer holds it (`gz_sg_tree_hold`) | exit.md 3.1, 6.6 |
| 3 | **Leaf-pair state transactions** (leaf transaction, kickoff payout, spare payout; saved factories only, MT-78) | as 1, J | Ph, LW (kickoff payout, not the leaf, 6.6) | kickoff payout and spare payout to members' payout scripts | R + P2A; lock E, nSequence 1 | **K ≥ 2: a sockpuppet takes 75,639 sat** (KICKOFF-PAYOUT); safe only at K = 1 | built for saved leaf pairs (#215, #247); not for new trees | exit.md 3.1; KICKOFF-PAYOUT; ROADMAP-1.0 4.1 |
| 4 | **Timed-leaf state versions** (F7, the real 1.0's replaceable leaf) | the leaf's members and host, at each sale | Ph, H | the leaf's outputs | one pre-signed rate per version, each newer version strictly higher; decreasing nSequence 432/288/144/0 | Publish a stale version: the newer one's shorter delay beats it; old states are answered by the poisons (row 28) | designed (REAL-PAYOUT, PROPOSED) | REAL-PAYOUT; WATCHTOWER 4.2; ROADMAP F7 |
| 5 | **End-date payouts** (tree payouts and the channel payout, design 2) | as 1, J; one version per shared output, never re-signed (TM2 B-30) | Ph, LW (step kind 4, before `round_ack`); a tower holds an encrypted copy and publishes it (watchtower.md 2.6 on main: off by default; #374 at 8b6f18d3, owner decision A15 (D-chat-23): on by default, the member may opt out) | the member's payout script (exit.md 3.4): fixed | R + P2A, lock E, nSequence 1; above R a live child under the presets (Off/Low/Normal/High, #344), or a fee-paying tower's child (#348) | None before E. After E: a pin or free hold until fees fall. **B-28: a late host replaces the payout with its commitment** (LH-1 closes it) | built (`core/tree/payout.c`); engine wiring owed (D-solo4-1) | exit.md 3.1, 3.4, 6.4a, 6.6; SOLO-TREE 0; #344; #348 |
| 6 | **Anchor-only child** (keyless, 65 bytes, 0-sat OP_RETURN output) | nobody: no signature, **prebuilt** at J | Ph, LW | spends the P2A only | pays the 240 sat of the anchor | None; anyone can pin it, and it is no cycling defence (exit.md 5.3) | built for tree use | exit.md 5.1, 5.2 |
| 7 | **Host's commitment** (member's co-signature) | member co-signs at U | H (complete); Ph keeps it for penalties and claims | host and member outputs, payment outputs: fixed by state | `commit_feerate` ≥ R (CN-15), host's P2A, host-paid child | Publish a revoked state (penalised by 12). Publish the current state after E to beat a payout (B-28). Park value in a never-revoked state (LH-1's hole) | built | channel.md 4.1, 6.1, CN-15; exit.md H19 |
| 8 | **Member's own commitment** and its **anchor-only child** | host signs at U; member completes at broadcast; the child is signed at U | Ph only (never in a file outside the journal, never to a tower: W2) | as 7 | `commit_feerate`, KA (member-keyed, host-funded), the child pre-signed | Nothing for a holder: only the member holds it. A stale own copy published by the member is penalised | built | channel.md 4.1, 4.4; exit.md 6.6 W2 |
| 9 | **HTLC second stages** (HTLC-success and HTLC-timeout on both copies) | the counterparty at U (SIGHASH_ALL, fixed txid, CH-24) | Ph and H, each its own | the second-stage script: fixed | fee 0 + KA, v3, an anchor-only child signed at U. Proposed: "fee inside" 219 vB × R on the member's success, host-funded (D-claimsafe-3, D-cover10-40) | A zero-fee success confirms coinless only near 1.1 sat/vB | built (`chan_htlc.c`) | channel.md 5, CN-12, CN-13; CLAIM-SAFETY 1.3; COVER-1.0 0W.5 |
| 10 | **Host's HTLC-timeout on its own commitment** at nSequence D (CE-1) | member co-signs at U | H | host: fixed | fee 0, KA; host's live child | Wait D blocks, then outbid the member's ladder: costs it at least 2.18 × (p − 330) (COVER-1.0) | branch (#354); an LH-1 channel adopts it itself until then (#374 LC-2) | CLAIM-SAFETY 1.4; #354 |
| 11 | *Host's timeout on the member's copy* (direct leaf, `1 CSV` + CLTV) | **not pre-signed**: the host's own key | — | host | live | — | built; a D-block delay is proposed, still not pre-signed (D-cover10-40) | channel.md 4.3; COVER-1.0 0W.5 |
| 12 | **Penalty ladders** (targets 0, 1, 2) | member alone at each host revocation (`gz_sg_ch_penalties`) | Ph (journal S3), LW (`watch.gzp`), T (state blobs) | the factory's payout script: fixed | **PP**: targets 0 and 2: 4 rungs, 10/20/50/200 sat/vB, BIP 68 locks; target 1: 1 rung at 10; no anchor; never more than half the swept value; none below 0.1 sat/vB | A tower can only stay silent. It cannot skip a rung, redirect, or bump | built (SL2-B6c, #306); tower blobs built (SL2-B7, #327: `core/tower/blob.c`, `member.c`) | channel.md 10.3, 10.3a, 11.2; exit.md CH-17; watchtower.md 2.2 |
| 13 | *Host's penalties against the member* (H14) | the host, live | H | host | live | — | specified at a high level | exit.md 9 H14 |
| 14 | **Claim ladder** (success rungs on the host's commitment) | member alone at Rel, journaled and sealed before the fulfil | Ph, LW, T (claim blob; at least two counting towers acknowledge first, CS 6.1; #359 relaxes this to the first) | the member's key: fixed | **CS**: 13 to 34 rungs, 152 vB, nSequence 1 + 2j, anchorless, v3; top rung p − 330 | **The host picks the moment, so it picks the burn**: up to p − 330 to miners (CS 4.3: median 1,140, p90 19,380 sat in 2024–26). A host that mines and runs a host-run tower can confirm the matured top in its own block. A rung against a revoked commitment burns what the penalty would recover (G-4 forbids it) | designed and specified (#310); branch (#354 `chan_rungs.c`, #361) | CLAIM-SAFETY 5.1, 6.1, 6.6; NO-REFUSALS G-1..G-6 |
| 15 | **Backed rungs** (backing spends: the member's `to_remote` as a second input) | member at Rel, with the receive-chain key | Ph, LW, T (counting only, G-5) | the member: fixed | CS continued above the coinless top: at most 4 rungs, 210 vB, X = min(p, 50,000, ½ balance) (#359) | Burn up to X − 330 more. Never on a host-run tower (G-5); once an honest tower broadcasts one, any miner can confirm it | designed (#347, #359) | CLAIM-WAYOUT 4; NO-REFUSALS Q10, G-2, G-5 |
| 16 | **Coin-reserve rungs** (coin-reserve children: a named wallet coin as an input) | member at Rel | Ph, LW, T (counting only) | the member: fixed | CS, 210 vB; coin part at most min(coin, 4p) (D-norefuse-28). The live CPFP child form is never counted as protection | Burn up to the coin part | designed, opt-in (D-wayout-2, D-norefuse-18) | CLAIM-WAYOUT 4; NO-REFUSALS 4 |
| 17 | **Hooked TRUC twin of the top rung** | member at Rel, beside the plain top rung | named helpers only (a fee-paying tower, the member's other wallet) | the member, plus a P2A | p − 570, 165 vB, P2A; the helper adds a 1p1c child | **Once a helper stops, an occupant can hold the claim at (p − 570)/165.** Break-even for the helper is 1.09 × (p − 330) | idea/designed; not in the default (D-wayout-3, AF-9) | CLAIM-WAYOUT 5; TOWER-FEE 1.3, 2.4; CLAIM-FUTURE 2 |
| 18 | **Cover rungs** (B2 allowance F, host-signed, at release) | **host** at Rel (0W.6), for the one host commitment carrying the payment | Ph (checks every signature), T (claim blob), journal S4 | the member, with a refund of F − a to the host when ≥ 330 | CS-like, 19 rungs at F = 20,000 and p = 2,220 (about 1.2 kB of signatures per release; more rungs at larger p), SIGHASH_ALL | **A member who mines takes F + 330 per seat** (16 seats × 20,330 = 325,280 sat); "no pre-signed design removes this without a consensus change". Any member can burn up to 20,330 per seat of host money without mining | proposed for 1.0 (D-cover10-35); AF-1 on #371 still says not 1.0 | COVER-1.0 0W.6, 0R; CLAIM-FUTURE 3 |
| 19 | *Cover refund* | an output of each cover rung (18), not a transaction of its own; the host's timeout takes p + F | — | host | — | — | proposed | COVER-1.0 0W.6 |
| 20 | **LH-1 late ladders** (`to_local` and each host-offered payment output, late leaf `<late_key> CHECKSIGVERIFY <L> CLTV`) | member alone at U, journaled; a **soft gate**: the partial signature goes after a non-host tower acknowledges the late blob, **or after `LATE_ACK_TIMEOUT_S` (30 s) with "late-host protection off" journaled and shown** | Ph (journal S1 field 24, at most two unrevoked commitments), T (one late blob, `blob_kind` 3, per unrevoked host commitment, at most 2 per channel; deleted by the member after revocation, never replaced); **not LW today** (PSM-11); backup: 33-byte point per update | the member's payout script: fixed | **LL**: 12 rungs stepped by nLockTime, 146 vB, anchorless, v2 with nSequence 0xFFFFFFFD; last rung V − 330 | A slow but honest host whose sweep missed L loses its side. Its own late publication only is answered | specified, TENTATIVE (#374); rulings 3 and 4 open (D-lh1spec-3, D-lh1spec-4) | exit.md 4.4b LHR-2..LHR-5; channel.md 4.7; watchtower.md 2.7; LH1-STUDY 3.1a, 3.1f; TOWER-FEE 1.4 |
| 21 | **Renewal combined close-and-fund transaction** (F1) | all, in tier 2 after tier 1 is held | H broadcasts | departing members exactly; the next factory | R + P2A, v3, nSequence 1, about 165 vB + 43 per departing member | **A stale tier 2 completed later with sockpuppet signatures pauses the member until it is Dead** (8.6) | designed, draft 2, unreviewed | LADDERING-DESIGN 5.3, 7.2, 8.6 |
| 22 | **Destroying HTLC-timeout (N)** (pays a small value to OP_RETURN) | member co-signs at U | H | OP_RETURN + KA | fee 0, KA, 332-vB package | Relay of a value-carrying OP_RETURN fails only on nodes with `-datacarrier=0` (D-cover10-11) | designed, after 1.0 (AF-5) | COVER-1.0 N |
| 23 | **Tower P2A children** (#348 option (c): a short pre-signed ladder handed to the broadcaster at arming; live children above) | the tower's policy signer, Arm | the tower's broadcaster | tower change only | the tower's own coins; capped per incident, per member, per day | **A broadcaster breach burns the top rung of every armed incident at once** (bounded by the caps) | designed (#348, FT-0..FT-9) | TOWER-FEE 3.1–3.6, 5.1 |
| 24 | *Sweeps* (host INTERIM sweep; second-stage and `to_local` sweeps; spend-backs) | **not pre-signed**: live (`gz_sg_host_sweep`; the member at its own rate) | — | the signer's own wallet | live; INTERIM fee at most 5% of the amount swept | — | built (INTERIM, refused for design 2) | exit.md 3.2, 6.8; signer/sweep.c |
| 25 | *Locked watcher actions* | sends 1, 2, 5 (from E), 6, 12, 14 (and 15/16 when held), 27 when carried; **not 20 today** (PSM-11); never 7, 8 or anything needing a key | LW | as each row | as each row; no child above the anchor | — | built for INTERIM; design 2 per exit.md 6.6 | exit.md 6.6; presigned-safety.md 4.1 |
| 26 | *Live children* (own-output, wallet-coin, host-wallet) | **not pre-signed** | — | the payer | the payer's estimate, presets, caps | — | built in part | exit.md 5.3, 5.4, 6.4a |
| 27 | **Liquidity-sale step P_{k+1}** (a chained sale step spending the stock S_k) | every leaf signer, MuSig2, at each Sale | Ph, LW (the watcher bundle), T (a new blob kind "forward step", PS-12, number unassigned) | the buyer's channel, helper channels, the change stock: fixed | ≥ R exact for its size + P2A 240; v3, nSequence 1; anchor-only child at R (PS-12) | Publish its own chain early; a second spend of S_k is refused by the second-spend guard (PS-3) | designed (full scope 02; the real 1.0, after K > 1 sales) | full-scope 02 table 3, PS-3, PS-4, PS-12 |
| 28 | **Timed-layer poisons** (one single-input poison per output under a replaced version) | the signers of each output, when a version is replaced | Ph, T (state-blob record kind 3 `old_state_response`, reserved; WT-7) | channel outputs to their members; stock split equally among the sub-factory's members: fixed | ≥ R exact + P2A 240; v3, nSequence 1. The designer's own poison is fee-heavy ("effectively the entire value of the liquidity stock", 1143/16); Gazpacho's is not | Fires only if a replaced state confirmed (an ancestor is a replaced version); front-running saves the host one output only (TLV-8) | designed (full scope 03; at most one timed layer, only with K > 1 sales) | full-scope 03 TLV-3, TLV-8; watchtower.md 2.2, WT-7 |
| 29 | **Co-signed cooperative close and rotation tier 2** (withheld) | every member and the host, Live at the close (not pre-signed in advance, but complete and held by the host) | H | as signed: fixed | R + P2A | **Withhold it and publish after E**, against the payouts (the R5 shape of row 21) | specified (`close.md`, E-1); rotation close designed (E-3) | LH1-STUDY 4.9; #374 4.4b.4 residuals |
| 30 | **Host's pre-signed sweep ladder** (LHR-9 ruling 5 (c), only if chosen) | the host, at U | at least two keyless broadcasters of the host's, one outside its failure domain | the host's wallet | a host ladder; needs its own exception to decision 3 and set-aside coins (register row 365) | A broadcaster can only stay silent | option only (#374 LHR-9, D-lh1spec-6) | exit.md 4.4b LHR-9; LH1-STUDY amendment 8 |

**Not in 1.0:** the designer's assisted-exit PTLC claim, re-signed "at a different feerate" on demand (1143/26). It needs the counterparty online and is not a Gazpacho class.

### 1.2 The automatic acts

These rows run without a click: A9 (`payout`, rows 2, 5, 6), A10 and A11 (old state answered, row 12), A16 (the host forcing a silent member out, rows 1 and 7 on the host's side) and A17 (spare sweeps). The claim, backed and coin rungs (14 to 16) now run under the owner's 2026-12-22 approval (decision A16, D-chat-24; section 2.4); each needs its own act number in `SLICE-1.5-2-UX.md` 1.2 (PSM-1). The cover rungs (18) and the late ladders (20) are acts of the same kind, still waiting for their rulings.

### 1.2a The automatic set, as registered (added 2026-12-23, job lblexc)

An inventory row is **automatic** when a holder can broadcast it without the person's action at that moment: its Holds column names the locked watcher (LW), towers (T), helpers or broadcasters, or 1.2 names it as an act that runs without a click (row 7, the host forcing a silent member out, A16). Each automatic row is one family of `spec/safety-rule.md` 3b, which registers it with its label, bounds and state, and refuses every automatic spend not in that table (owner ruling 9). Rows 3 and 5 are one family (the end-date payouts). ctest `ax_register` reads the line below, checks it against table 1.1's Holds column and against 3b and the code's register, and fails when they differ.

**Automatic rows:** 1, 2, 3, 5, 6, 7, 12, 14, 15, 16, 17, 18, 20, 23, 27, 28, 30.

### 1.3 What is signed, and when

Pre-signed transactions fall into five groups by when they are signed:
- **At join, once:** rows 1 to 6. One version each, never revoked (TM2 B-30). A channel's size cannot change unless they are re-signed (owner decision 2a).
- **At every update:** rows 7 to 10, 12, 20, 22 and (if chosen) 30. These grow with use (section 3).
- **At release of an incoming payment:** rows 14 to 18. These grow with received payments.
- **At each sale or version change:** rows 4, 27 and 28 (the real 1.0's full scope).
- **At arming:** row 23. This sits on the tower's side and costs the member nothing.

---

## 2. Safe and appropriate: the rules, and every transaction that breaks one

### 2.1 When pre-signing is safe

A pre-signed transaction is safe to hand to a holder when all nine rules hold.

- **R1, fixed destination.** Every output is fixed to its owner (or to a burn) at signing. No holder can choose an output.
- **R2, bounded fee.** The largest fee any rung pays has a stated bound, and that bound is never more than the signer agreed to lose.
  - Penalties: half the swept value.
  - Claims: p − 330.
  - Backed rungs: X.
- **R3, no secret exposed.**
  - Holding the transaction teaches the holder nothing it can use against the signer: no preimage before release, and no key.
  - Nothing it holds can be completed into the member's own commitment (W2).
  - Sealed blobs open only at their trigger.
- **R4, sealed or timed until needed.** It cannot be used before its moment:
  - by lock time (E, L);
  - by a relative lock (penalty and claim rungs);
  - by needing a parent that does not exist yet;
  - or by encryption to a trigger.
  - A ladder's higher rungs cannot be reached before their locks, so no holder can skip to the top.
- **R5, no stale use.**
  - After an update, an old pre-signed transaction either cannot be valid (its parent is revoked and penalised) or is harmless if it is used.
  - Every holder drops it at the right moment, and no earlier.
  - Example: late blobs are kept until revocation, never replaced by slot.
- **R6, no profit from choosing the rung.**
  - A party who can mine, or who chooses the moment, must not profit by confirming a higher rung than the market needs.
  - The fee must come from that party's own money, or from money that is already forfeit, such as a cheater's.
- **R7, relayable under foreseeable policy.** Every rung must relay, alone or as a 1p1c package, under the relay policy of every supported node, **and must replace the rung before it**:
  - minimum relay fee and incremental relay fee (0.1 sat/vB from Core 29.1, 1 sat/vB before); a replacement must pay at least the incremental fee × its size more than the rung it replaces (BIP 125 rules 3 and 4);
  - the package rate with the child actually available (anchor-only or funded);
  - TRUC (v3: child at most 1,000 vB, parent at most 10,000 vB);
  - P2A (standard from Core 28);
  - dust (330 sat for keyed outputs, 240 for P2A, 546 per member for the spare).
  - It must not rely on ephemeral dust (0-value anchors) unless a child is always sent with it.
  - A rung that may not relay must have a higher one that does.
- **R8, no fee-burning of another party's money.** A pre-signed fee spends only:
  - the signer's own money;
  - a cheater's forfeited money;
  - or money a third party has capped and agreed to.
  - A party that chooses the moment must not be able to make someone else burn more than a stated cap.
- **R9, one rate unless excepted.** Owner decision 3 says "No multiple pre-signed fee rates". Several rates are allowed only under a labelled, owner-approved exception. Today there are two: penalties (2026-12-17) and the member's automatic pre-signed spends that win its own claim or payout (2026-12-22, A16, D-chat-24), under that approval's four conditions.

### 2.2 Where pre-signing is NOT appropriate

Pre-signing is the wrong tool in these cases:

- **The chooser can mine, or can choose the moment.**
  - A mining member confirming the top rung of host-paid rungs (cover rungs, row 18) breaks R6. No pre-signed shape fixes this without a consensus change (D-cover10-6).
  - A host choosing when to publish its commitment chooses the claim's burn (row 14). This breaks R8 inside the cap p − 330, and the cap is the only fix. A host that also mines and runs a host-run tower holding the coinless ladder can confirm the matured top in its own block (R6, bounded by its share of blocks while lower rungs stay unmined).
- **Fee-burning.** Any ladder whose top rung pays nearly the whole value burns it whenever the market sits between the second-highest and the top rung (claim: between 4L/3 and 2L, GRIEFING-AUDIT).
  - Acceptable only for the signer's own money under R2.
  - Never for shared or host money without a cap.
- **Stale pre-signed states after an update.**
  - A claim rung against a revoked commitment must give way to the penalty (G-4).
  - A late blob must survive until its commitment is revoked.
  - A tier-2 renewal, or a co-signed close, must not be completable or publishable after a round fails or after E (rows 21, 29).
  - Payouts must not be re-signed after a resize (owner 2a).
- **Relay-policy changes** (model table E, section 3.7).
  - **A change to the minimum relay fee and incremental fee:** at the old 1 sat/vB for both, claim rungs 0 to 5 cannot relay, and rung 7 cannot replace rung 6 (286 against 191 + 152), at every p. **That is an observation, not a floor** (fix round 3, D-presign-27): the send set is computed at Core 29.1's 0.1 sat/vB, where every claim rung relays and replaces the one below, so no claim rung is left out; a node still at 1 sat/vB refuses rungs 0 to 5 (and 7 over 6), that holder's send fails, the rung reaches miners through the servers and peers at current defaults, and PSM-3 alerts (it never skips a ladder rung). Late rungs all relay; at the cut their equal fees cannot replace one another, so only the lowest of them is sent. Penalties are unaffected: their steps are 2× or more.
  - Every R-rate parent at R < 1 relays only as a 1p1c package, and **with the anchor-only child alone it does not**: a 334-vB parent at R = 0.1 plus its 65-vB child pays 0.69 sat/vB as a package. Only a funded child gets it in; the locked watcher has none.
  - **TRUC or package-relay changes:** Core 31's cluster mempool removed the CPFP carve-out and added the feerate-diagram check. Same-size rungs pass it (CS 5.1).
  - **Ephemeral-anchor rules:** Gazpacho uses 240-sat P2A anchors, not 0-value ones. So a child is never required for the parent to be standard, and that is deliberate: a 0-value anchor would void re-sent children (TOWER-FEE 3.3).
  - **Dust:** the P2A's 240 sat is exactly its dust value, so a rise in `dustrelayfee` or in the P2A dust value makes every class-F parent non-standard even inside a package. The 330 sat that the claim top, the late last rung and the penalty floor leave the member sits exactly at P2TR dust, so a rise hits the **highest** rungs, where R7's "a higher one that does" cannot hold. The guard can only detect this; the exit path is a re-sign by renewal before E (PSM-9).
- **Anything that would need the member's own commitment** in a file outside the journal (W2). This is why a locked wallet cannot claim through its own copy (D-presign-4).

### 2.3 Every class against the rules

Key: ✓ holds; ✗ breaks; ~ holds only conditionally (the condition is in the last column). "—" means the rule does not apply. "✓ (A16)" means the owner's 2026-12-22 exception covers it, with its register row owed (PSM-1).

| # | Class | R1 | R2 | R3 | R4 | R5 | R6 | R7 | R8 | R9 | What breaks, and the bound or fix |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 1 | Tree transactions | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ~ | ✓ | ✓ | R7: a parent at R below the mempool floor relays only as a 1p1c package, and with the anchor-only child alone not at all below 0.69 sat/vB at R = 0.1; the P2A sits at its dust value |
| 2 | Distribution | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ~ | ✓ | ✓ | as 1 |
| 3 | Leaf-pair kickoff payout | ~ | ✓ | ✓ | ✓ | ✓ | ✓ | ~ | ✓ | ✓ | **R1 at K ≥ 2** (sockpuppet 75,639 sat); kept for K = 1 saved factories only [MILESTONE-ONLY: replaced by the solo tree's payouts and shared leaves] |
| 4 | Timed-leaf versions | ✓ | ✓ | ✓ | ✓ | ~ | ✓ | ~ | ✓ | ~ | R5 needs the old-state answer (row 28). R9: "each version a higher rate" is one rate per version, not a ladder (REAL-PAYOUT) |
| 5 | End-date payouts | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ~ | ✓ | ✓ | as 1; B-28 is a host race, not a property of the payout |
| 6 | Anchor-only child | ✓ | ✓ | ✓ | — | ✓ | ✓ | ~ | ✓ | ✓ | pinnable with about 234 sat (known; EXIT-FEES 2) |
| 7 | Host's commitment | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | — |
| 8 | Member's own commitment + child | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | — |
| 9 | HTLC second stages | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | — |
| 10 | Host's HTLC-timeout at D | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | — |
| 12 | Penalty ladders | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ (exception) | passes, also at the old 1 sat/vB policy. The top step is 4× (50 → 200), so a spike between 50 and 200 waits for the last lock |
| 14 | Claim ladder | ✓ | ✓ | ✓ | ✓ | ~ | ~ | ~ | **✗** | ✓ (A16) | **R8: the host chooses the moment**, bounded by p − 330. R6: a host that mines and holds the ladder on a host-run tower can confirm the matured top itself, bounded by its share of blocks while lower rungs stay out. R5 needs G-4 in the tower spec (PSM-2). R7: a node still at the old 1 sat/vB refuses rungs 0 to 5 and 7 over 6; none is skipped, the rung reaches miners through peers at current defaults, and PSM-3 alerts |
| 15 | Backed rungs | ✓ | ✓ | ✓ | ✓ | ~ | ~ | ~ | **✗** | ✓ (A16) | as 14, plus up to X more burnt. G-5 keeps them off host towers; once an honest tower broadcasts one, any miner can confirm it |
| 16 | Coin-reserve rungs | ✓ | ✓ | ✓ | ✓ | ~ | ~ | ~ | **✗** | ✓ (A16) | as 15, with up to min(coin, 4p) |
| 17 | Hooked twin | ✓ | ✓ | ✓ | ✓ | ~ | ✓ | **✗** | ✓ | ~ | **R7: pinnable** at (p − 570)/165 once a helper stops; v2/v3 replacement [U]; OD-35 asks for its own pinning analysis first. R9: inside A16 only if a helper's spend stays within the member's caps |
| 18 | Cover rungs | ✓ | ✓ | ✓ | ✓ | ✓ | **✗** | ~ | **✗** | **✗** | **R6: a member who mines takes F + 330 per seat** (D-cover10-6). **R8: any member can burn up to F + 330 per seat of host money**, bounded per seat. R9: host-signed, so outside A16; owner ruling owed |
| 20 | LH-1 late ladders | ✓ | **✗** | ✓ | ~ | ~ | ✓ | ✓ | ✓ | **✗** | **R2: the last rung pays V − 330**, above the half-value cut (ruling 3). **R9: ruling 4**; outside A16, because it takes the host's side. **R4: the gate is soft**: after 30 s the partial signature goes with "late-host protection off", so a host that stalls the towers' acknowledgements (or towers that are slow) gets that update signed without late protection (D-presign-21). R5: it also fires against a slow honest host |
| 21 | Renewal transaction | ✓ | ✓ | ✓ | ✓ | **✗** | ✓ | ~ | ✓ | ✓ | **R5: a stale tier 2** can be completed later (LADDERING-DESIGN 8.6; T-4, T-8) |
| 22 | Destroying timeout (N) | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ~ | ✓ | ✓ | R7: an OP_RETURN is never dust; its relay fails only where `-datacarrier=0` (PSM-M7) |
| 23 | Tower's pre-signed child ladder | ✓ | ~ | ✓ | ✓ | ✓ | ✓ | ✓ | ~ | ✓ (tower's own) | R2/R8: a breach of the broadcaster burns the top rung of every armed incident, bounded by the daily operator cap. The money is the tower's own, so decision 3 does not reach it (TOWER-FEE 5.5) |
| 27 | Liquidity-sale step | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ~ | ✓ | ✓ | as 1 (one rate R + P2A) |
| 28 | Timed-layer poisons | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ~ | ✓ | ✓ | as 1; the money split is a cheater's (a replaced version confirmed). Note the record-kind and blob-kind numbering (PSM-2) |
| 29 | Withheld co-signed close, rotation tier 2 | ✓ | ✓ | ✓ | ✓ | **✗** | ✓ | ~ | ✓ | ✓ | **R5: published after E** against the payouts; a named residual of #374 (4.4b.4) |
| 30 | Host's pre-signed sweep ladder (if chosen) | ✓ | ✓ | ✓ | ✓ | ✓ | ~ | ✓ | ✓ | **✗** | R9: needs its own exception (ruling 5 (c)); R6 as any ladder whose holder can mine |

**The rule-breakers:** rows 3 (at K ≥ 2), 14, 15, 16, 17, 18, 20, 21, 29 and 23 and 30 (bounded or conditional). R9 now fails only for 18, 20 and 30; 14 to 16 are under A16 with their rows owed (PSM-1).

### 2.4 The owner's exception of 2026-12-22, applied (A16, D-chat-24)

**Registered under it (proposed rows, the coordinator writes them):**

| Class | Bound (R2) | Chooser (R6, R8) | Confirmed at join as | Logged and shown as |
|---|---|---|---|---|
| Claim ladder (14) | p − 330 per claim | the host picks the moment; the climb by height (TR-2) | "If your host goes on chain while you are away, your watchtowers may pay up to the whole incoming payment in fees to win it for you" | each confirmed rung: payment, rung, fee; from the chain, not from the tower's word |
| Backed rungs (15) | X − 330 more, X = min(p, 50,000, ½ balance) | as 14; only after the coinless top is unmined 2 blocks (G-2) | the same screen, with X | as 14 |
| Coin rungs (16) | the coin part, at most min(coin, 4p) | as 14 | opt-in, naming the coin | as 14 |

**Each condition, and where it is met:**
- **Confirmed once at join:** one screen at join (an act number in `SLICE-1.5-2-UX.md` 1.2, PSM-1); a member who declines gets no claim ladder beyond what the default design gives a member without it, and is shown its exposure.
- **Limited to winning the member's own claim or payout:** each rung pays the member's own key or payout script (R1); the signer's rung rule refuses anything else (`chan_rungs.c`, #354).
- **Within the member's caps:** the bounds above are the caps today. Whether "the member's caps" also means a member-set fee cap that truncates the ladder is [UNCLEAR] (D-presign-24).
- **Every spend logged and shown:** the wallet reads the confirmed rung from the chain, journals it and shows it; a tower's report is never the source.

**Still needing an owner ruling (A16 does not settle these):**
1. **Cover rungs (18):** host-signed and host-funded; A16 is about the member's own spends. D-cover10-6 stays [CRITICAL].
2. **The late ladder (20):** it wins the host's side, not the member's own claim or payout. Rulings 3 (the last rung at V − 330) and 4 (several rates) stay open (D-lh1spec-3, D-lh1spec-4).
3. **The hooked twin (17):** only if a helper's spend is capped by the member's own caps; not in the default.
4. **The host's sweep ladder (30):** ruling 5 (c).
5. **The meaning of "the member's caps"** for a claim ladder (D-presign-24).

---

## 3. Fee levels without a nightmare: sizes, counts, and one standard scheme

The tables below are `tools/presign/model.py`'s output, verbatim. CTest `presign_model` fails if they drift. The model's self-checks reproduce the sources to the byte:
- `state_blob_size` 9,216;
- 18,464,000 and 20,544,000 bytes per 1,000 payments;
- claim rungs 17/29/34 at 10,000/1,000,000/10,000,000 sat, and fees 17 … 127;
- LH-1's 60 signatures, `late_blob_size` about 18 kB (#374 `watchtower.md` 2.7; 18,432 [A], from LH-7's 300-byte rung), about 6 kB templated, the 418-byte backup, and vector LH-7's ladders at V = 100,000, 15,000 and 500 and its "every rung leaves 330" for V = 345 to 1,999;
- cover rungs about 1.2 kB;
- the replacement chains at 0.1 and at 1 sat/vB, and the send set at the 0.1 reference (every claim rung kept);
- the tower's late schedule by height (TR-1): monotone in the tip, equal to #374 2.7 for c ≤ L, the last rung only in the final 12 blocks, rev373b's spike cases, D-presign-31's locks giving the same rung (table F), and D_late = 72;
- the claim schedule (TR-2, fix round 3): never above the highest matured rung, no backed rung first, the late waker of rev373a M-10;
- the two ladders of one output (TR-6): M-12's and R2-M1's cases confirm before O, the mempool never above the higher scheduled rung;
- the two tips (TR-7, fix round 4): one server's 132 forged headers trigger no expensive step and move no claim rung above the real matured one; one stale server of two no longer freezes a claim (rev373a M-13: p = 15,000 at 20 sat/vB confirms at c + 27, as with two honest servers); the clock fallback keeps a schedule ahead of 10-minute blocks with both servers down; "pays more" across the two ladders is fee and feerate (L-12).

Assumptions marked [A] in the model:
- 0.25 ms per signature;
- a typical revoked state carries one host-offered payment (conservative: a sent payment is member-offered and carries no late ladder);
- the backup blob stays at 1,024 bytes (channel.md 11.2: 2,048 from the 21st unacknowledged entry);
- the claim blob is sized for payments up to 10,000,000 sat;
- the cover rung count is the count at p = 2,220 (it grows with p).

### 3.1 Per channel update

| Case | Member signatures | Signing time | Phone bytes | Tower bytes received | Tower bytes kept |
|---|---:|---:|---:|---:|---:|
| Today (penalty ladders), typical state | 12 | 3 ms | 2,038 | 10,272 | 10,272 |
| Today, fullest state (4 + 4 pending) | 54 | 13.5 ms | 7,708 | 10,272 | 10,272 |
| + LH-1, 1.0 (complete blobs, deleted at revocation), typical | 36 | 9 ms | 2,115 | 28,720 | 10,272 |
| + LH-1, 1.0 (complete blobs, deleted at revocation), fullest | 114 | 28.5 ms | 7,917 | 28,720 | 10,272 |
| + LH-1, 1.0 (complete blobs, left to expire), typical | 36 | 9 ms | 2,115 | 28,720 | 28,720 |
| + LH-1, templated blobs (after 1.0, PSM-7), fullest | 114 | 28.5 ms | 7,917 | 16,348 | 10,272 |

**How to read it:**
- **1.0 is the complete-blob rows.** #374 pads every late blob to `late_blob_size`, five ladders of 12 complete rungs, so a blob reveals nothing about the number of payments. A rung is 300 bytes (vector LH-7's signed rung, not a hand count); as 2.2 records, 60 × 305 + 54 = 18,354 bytes, which the model pads to 18,432 [A] (#374 says "about 18 kB"; D-presign-33 asks it to pin the figure). Templates are PSM-7, after 1.0.
- **A late blob is deleted by the member once it holds the revocation secret, never replaced** (#374 2.7). Deleted, it adds at most two standing blobs per channel to a tower's store (36,896 bytes), not per update. Kept to its `retain_until` (D-lh1spec-11's MAY, for revoked commitments only; it hides the update pattern), it is kept like a state blob: 28,720 bytes per update.
- **The phone column** is what the phone keeps per update: penalty rungs, the 40-byte secret, LH-1's 33-byte point and 44 bytes per host-offered payment. Its journal also holds the late ladders of at most two unrevoked commitments (up to 2 × 18 kB at the fullest), dropped at revocation.
- **The state blob** is fixed at the fullest shape, so the tower learns nothing from its size.

### 3.2 Per received payment (released once)

| Payment p (sat) | Claim rungs | Claim bytes (phone) | Tower bytes, unpadded | Tower bytes, padded (PSM-10 (a)) | Signing time | Top rung rate (sat/vB) |
|---:|---:|---:|---:|---:|---:|---:|
| 2,220 | 13 | 4,225 | 4,241 | 13,328 | 3.2 ms | 12.4 |
| 10,000 | 17 | 5,525 | 5,541 | 13,328 | 4.2 ms | 63.6 |
| 50,000 | 21 | 6,825 | 6,841 | 13,328 | 5.2 ms | 326.8 |
| 150,000 | 24 | 7,800 | 7,816 | 13,328 | 6 ms | 984.7 |
| 1,000,000 | 29 | 9,425 | 9,441 | 13,328 | 7.2 ms | 6,576.8 |
| 10,000,000 | 34 | 11,050 | 11,066 | 13,328 | 8.5 ms | 65,787.3 |
| cover rungs at F = 20,000 (host signatures, [PR 369]) | 19 | 1,216 | 1,216 | inside the claim blob | host side | — |

**The claim blob's size is a gap (PSM-10, D-presign-20).** CLAIM-SAFETY 6.4 says one claim blob per released payment, "padded to the session's `state_blob_size`" (9,216 bytes). The fullest coinless ladder alone is 11,050 bytes, and backed or coin rungs add up to 1,720, so it does not fit. Unpadded, the blob's size tells the tower roughly log p, against the padding principle state blobs follow. Options:
- **(a)** one `claim_blob_size` per session: the fullest coinless ladder at the channel's `max_htlc_value_in_flight` plus 4 backed or coin rungs, rounded up to 1,024 (13,312 bytes at 10,000,000 sat). Leaks nothing; costs up to 3× the bytes of a small claim.
- **(b)** two `state_blob_size` parts for every claim (18,464 bytes): no new size, more bytes.
- **(c)** a few size buckets: leaks the bucket (p's order of magnitude).
- **(d)** unpadded: leaks p.
- Proposed: (a). Section 3.3 counts claim blobs at 13,328 bytes received.

**Where the extra rungs go:**
- Backed rungs add at most 4 rungs of about 430 bytes, so 0.4 to 1.7 kB (#359).
- Coin rungs add the same.
- One live claim blob per channel at a time (C2). Claim storage on a tower is bounded by the live claims, not the history.

### 3.3 Per day, one channel, one tower

| Updates a day | Scheme | Tower bytes received a day | Tower storage after 30 days | Tower storage after a year | Phone bytes a day | Member signatures a day |
|---:|---|---:|---:|---:|---:|---:|
| 1 | today | 13,604 | 308,160 | 3,749,280 | 3,419 | 16 |
| 1 | + LH-1, 1.0, deleted at revocation | 32,052 | 345,056 | 3,786,176 | 3,496 | 40 |
| 1 | + LH-1, 1.0, left to expire | 32,052 | 861,600 | 10,482,800 | 3,496 | 40 |
| 10 | today | 136,040 | 3,081,600 | 37,492,800 | 34,192 | 162 |
| 10 | + LH-1, 1.0, deleted at revocation | 320,520 | 3,118,496 | 37,529,696 | 34,962 | 402 |
| 10 | + LH-1, 1.0, left to expire | 320,520 | 8,616,000 | 104,828,000 | 34,962 | 402 |
| 100 | today | 1,360,400 | 30,816,000 | 374,928,000 | 341,925 | 1,625 |
| 100 | + LH-1, 1.0, deleted at revocation | 3,205,200 | 30,852,896 | 374,964,896 | 349,625 | 4,025 |
| 100 | + LH-1, 1.0, left to expire | 3,205,200 | 86,160,000 | 1,048,280,000 | 349,625 | 4,025 |

**The assumptions behind it:**
- U updates a day is U/2 payments a day; half of them are received, each with a 10,000-sat claim ladder whose blob is padded to 13,328 bytes received (PSM-10 (a)).
- A year is `watchtower.md` 11's retention of 52,560 blocks.
- "Deleted at revocation" keeps two standing late blobs (36,896 bytes) on top of today's store.
- "Left to expire" keeps revoked commitments' late blobs to their `retain_until`; "a year" is retention's 52,560 blocks from the last store, which the member extends until each blob is done by #374's drop rule (14e170f9: T revoked; X spent by anything but T; or T's claimed outputs spent), so a live channel's figure keeps growing past it.
- **100 updates a day is a point-of-sale channel.** At that rate a tower keeps 375 MB per channel-year, or 1.05 GB with late blobs left to expire. That is the strongest case for closing finished sessions early: the pensize study's option 12, already owed in channel.md 10.3a (PSM-8).

### 3.4 Rungs a schedule needs

| Schedule | From (sat/vB) | To (sat/vB) | Step | Rungs | Bytes a ladder | Most a forced moment overpays |
|---|---:|---:|---:|---:|---:|---|
| Penalty profile (channel.md 10.3a) | 10 | 200 | fixed | 4 | 1,188 | 4x (between 50 and 200) |
| Claim ladder (CLAIM-SAFETY 5.1), p = 1,000,000 | 0.11 | 6,576.8 | x1.5 | 29 | 9,425 | 1.5x |
| Late ladder (#374 LHR-4), V = 100,000 | 10 | 682.7 | x2, cut at V/2 | 12 | 3,600 | 2x below the cut; then V/2 to V − 330 (last rung) |
| x1.5 from 1 | 1 | 256 | x1.5 | 15 | 4,875 | 1.5x |
| x2 from 1 | 1 | 256 | x2.0 | 9 | 2,925 | 2.0x |
| x2 from 0.11 | 0.11 | 256 | x2.0 | 13 | 4,225 | 2.0x |
| x1.25 from 1 | 1 | 256 | x1.25 | 26 | 8,450 | 1.25x |
| One transaction + P2A anchor, child live | R | any | — | 1 | 338 | none: the child's payer sets the rate live |

### 3.5 Where a ladder is right, and where one transaction with a P2A anchor is better

**A ladder is right when all three hold:**
- (a) the transaction is deadline-bound;
- (b) its beneficiary may be away or coinless at the deadline;
- (c) its fee comes from the value it moves, so no one else's coin is needed.

That describes the penalties, the claim family and the late ladder. A ladder needs no coin and no live party. Its cost is bytes per signing (section 3.1, 3.2) and an overshoot of at most one step against a party that picks the moment.

**One transaction with a P2A anchor (one rate R, live child above) is right when any of these holds:**
- (a) the transaction has pre-signed descendants. Every rung has a different txid, so each descendant would need one version per rung: n² signatures for two levels. That is why the tree, the distribution, the payouts and the sale steps cannot be laddered: payouts spend tree outputs (the owner's 2026-12-07 note: "variants only where nothing pre-signed spends the transaction").
- (b) the transaction has no deadline, so waiting costs time, not money. Payouts after E are the example (#344).
- (c) the fee would come from someone else's money. Tree fees are host-paid; above R, "whoever has a real economic interest pays".
- (d) several parties sign it: every extra rung is an extra signing round for n members.

The P2A form costs a live payer with a coin, and it is pinnable. It is the right form exactly where a live payer exists or waiting is harmless.

**Wrong in both forms:**
- a ladder of host-funded rungs held by the member (row 18, R6);
- a P2A twin as a substitute for the ladder (row 17, R7).

### 3.6 A recommended standard scheme (D-presign-13)

**Three classes, nothing else pre-signed:**

| Class | Members | Schedule | Rungs | Unlock |
|---|---|---|---|---|
| **F, fixed** | tree, distribution, payouts, commitments, HTLC second stages, renewal transaction, timed-leaf versions, sale steps, poisons | one rate R (a lobby term) + P2A, or KA on keyed outputs | 1 | lock time or nSequence 1 |
| **P, penalty** | penalty ladders, targets 0 to 2 | the owner's profile: 10, 20, 50, 200 sat/vB, capped at half the value | 4 (target 1: 1) | ⌊k·(W−26)/3⌋ blocks |
| **C, claim** | claim ladder, backed rungs, coin rungs, cover rungs; and LH-1's late ladder for the tower's behaviour only | **claim, backed, coin and cover: one geometric schedule** from 0.11 sat/vB to the value less 330 sat, ×1.5, every 2 blocks. **The late ladder keeps #374's LHR-4 schedule** (10·2^j sat/vB × 146 vB, cut at ⌊V/2⌋, last rung V − 330) until rulings 3 and 4; this map proposes no change to it | as section 3.2; late: 12 | claim: nSequence 1 + 2j; late: nLockTime L + 12j |

**Why one C behaviour.**
- One rung-building routine with one vector set serves the claim, backed, coin and cover rungs. **Two signer rules over that one schedule:** the member's (claim, backed, coin) and the host's (cover rungs are host-signed and host-funded).
- One tower procedure (section 4.6) serves all of class C, the late ladder included: the conflict rule (TR-6), the two tips (TR-7), and two schedules capped by height (TR-1 for late rungs, TR-2 for claim rungs); the top only at the end of each.
- The overshoot bound is one step everywhere below a cut.
- Under ruling 4 (a-half) the late ladder moves to class P's profile; under (a′) it is one rung plus the live sweep. Either is a change of LHR-4 only.

**Live children** are the only fee mechanism above R and above the ladders. The #344 presets cover them, and so do the caps of #348 for a fee-paying tower.

**What changing it costs** [R]:
- **Changing R:** a lobby term, read at join. No code change. Old factories keep their R. Only the anchor-only child's reach (1.34 sat/vB at 0.1; 2.58 at 2) changes.
- **Changing the penalty profile:**
  - `state_blob_size` (9,216), `htlc_min` (2,220) and the opening terms (channel.md 8.2, 8.3, "neither side sends or accepts other terms") all change;
  - so do the vectors, the signer's rates (fixed in code) and the tower's blob bound;
  - running channels keep their old profile until a new factory.
  - About the size of SL2-B6c (#306).
- **Changing the claim schedule's step or start:**
  - member-only: the host never sees the rungs, and a tower checks only that the locks rise;
  - so it costs the signer rule, the vectors, `chan_rungs.c`, and `claim_blob_size` (PSM-10);
  - ×1.5 → ×2 saves about a third of the bytes (29 → about 20 rungs at 1,000,000 sat) and raises the overshoot to 2×.
- **Adding a fourth class** reopens section 2 for it.

### 3.7 Relay at the old 1 sat/vB policy

Model table E. "Cannot replace the rung below" applies BIP 125 rules 3 and 4 on equal sizes: a rung must pay at least the incremental fee × its size more than the rung it replaces. **The old 1 sat/vB policy is an observation here, not a floor** (fix round 3, rev373a M-11; the owner's "no 1 sat/vB floor on dated exit paths", 2026-12-10, register row 544). **The send set** (TR-3) is computed by every holder at one fixed reference, **Core 29.1's 0.1 sat/vB** for both fees, whatever its own node reads: bottom up, the first rung that relays, then each rung at least 0.1 sat/vB × its size above the last one kept (so of equal-fee rungs only the lowest, the earliest valid, is kept), and always the top rung.

| Ladder | Rungs | Below 1 sat/vB (cannot relay alone) | Cannot replace the rung below at 1 sat/vB incremental | Outside the send set (0.1 sat/vB reference) | Top rung's fee (sat) |
|---|---:|---|---|---|---:|
| claim, p = 2,220 | 13 | 0 to 5 | 1 to 8 | none | 1,890 |
| claim, p = 10,000 | 17 | 0 to 5 | 1 to 8 | none | 9,670 |
| claim, p = 1,000,000 | 29 | 0 to 5 | 1 to 8 | none | 999,670 |
| late (LHR-4), V = 15,000 | 12 | none | 4 to 10 (equal fees at the cut) | 4 to 10 | 14,670 |
| late (LHR-4), V = 100,000 | 12 | none | 7 to 10 (equal fees at the cut) | 7 to 10 | 99,670 |
| penalty, to_local (297 vB) | 4 | none | none | none | 59,400 |
| tree parent at R = 0.1 + anchor-only child (package) | 1 | package 0.69 sat/vB: below 1 | — | needs a funded child | — |

**How to read it:** every claim rung is in the send set, so a calm market's claim starts at rung 0 (17 sat at about 0.11 sat/vB) as the owner's low point intends. A node still at the old 1 sat/vB refuses rungs 0 to 5, and rung 7 after rung 6: that holder's send fails and is retried each block, the rung reaches miners through peers at current defaults, the holder's climb goes on by its own schedule (TR-2), and PSM-3 alerts; no rung is ever left out for it. Had the reference stayed at 1 sat/vB, the first claim rung would be rung 6 (191 sat, 11× rung 0's 17, from tip c + 12): the floor the owner removed. Of the equal-fee late rungs at the cut only the lowest is sent (rung 6 at V = 100,000; rung 3 at V = 15,000); the next is the last rung, in the final 12 blocks only (table F). Penalties lose nothing. A 0.1-rate parent needs a funded child wherever a 1 sat/vB floor holds; the locked watcher, which has none, cannot get it in there (a residual for PSM-3 to show).

---

## 4. The tower's choice: a decision procedure

This consolidates rules that today live in seven places, and adds what none of them says:
- `watchtower.md` 4, 7.1 and 10, and #374's 2.7;
- CLAIM-SAFETY 6.6;
- NO-REFUSALS G-1 to G-6;
- TOWER-FEE 3.2, 5.1 and 6.2;
- FEE-TIMING 4;
- COVER-1.0 D-cover10-28 and its late-precedence line;
- LH1-STUDY 4.5.

PSM-2 puts it into `spec/watchtower.md`.

### 4.1 Inputs, read every block

1. **The chain:** the ordinary tip, the high tip and the confirmed tip (TR-7, D-presign-34, D-presign-35, D-presign-40, D-presign-45), and each watched outpoint's spender and its depth (the median-time-past is read only for `clock_skew`, item 9; the commitment's confirmation is item 10).
   - **Counted sources:** the own node, if the tower runs one, and at least two non-host servers; **three recommended, so one liar is outvoted in both directions**, and the wallet warns at setup when a holder of claim or late blobs (the locked watcher included) has fewer than three counted sources. A server's headers count only if they connect to the tower's checked chain, pass the network's header rules (proof of work and retarget, testnet's minimum-difficulty rule; on signet, whose validity is the block's signet solution, only once the block itself is fetched and checked), and none is dated more than 2 hours ahead of max(the tower's wall clock, the confirmed tip's header time) (fix round 6, D-presign-43: a wall clock set back cannot stall every header; the own node applies its own rule).
   - **The ordinary tip** (fix round 6, D-presign-40) is the confirmed tip when the holder has a **full source set** (at least three counted sources answer: the own node and two servers, or three servers; fix round 7, D-presign-45), and the high tip otherwise (two sources: the wallet shows the standing alert `sources_short`); either way raised by the clock tip (TR-7: once the ordinary tip has not risen for 100 minutes of monotonic time, one block then and one more per 20 minutes). **Every ordinary step is computed from it:** every claim rung, climb step and "blocks unmined" count, G-6's wake, and every late rung below the last.
   - **The high tip** is the highest height any one counted source reports (and, without a full source set, the clock tip if higher). With a full source set it decides nothing: a lead over the confirmed tip is a log entry.
   - **The confirmed tip** is the higher of the highest height at which at least two counted sources report the same header, **any two of them; the own node counts as one source, like a server** (fix round 7, rev373a M-18, rev373b R6-L1, D-presign-45: round 6 let the own node's tip count alone and its chain win, so one own node eclipsed on a slower branch held every expensive step back and lost the late output, and one 6 high on a testnet minimum-difficulty branch sent V − 330 early; servers that extend a lagging own node still catch it up), and the last confirmed tip (it holds when only one source answers; a reorg those sources report is the only way down). **The expensive steps are computed from it alone, never from the high tip:** the last late rung (V − 330) and every backed or coin rung, with G-2's whole count (TR-2).
   - **Alerts** (fix round 5, rev373b R4-L1): a lead of the high tip over the confirmed tip is a log entry (`tip_unconfirmed`) and a fetch of further servers; only when an expensive step is **due** on the high tip and the confirmed tip has not reached it for 2 blocks or 30 minutes does the tower raise **`tip_stalled`**, the alert the member sees on a locked device, asking for a live sign (4.7). A one-block skew between servers, or the clock, raises nothing the member sees.
   - **The output's spend** is read on the confirmed tip: a holder stops only on a spend any two counted sources show, B deep (the own node counts as one source, like a server) (fix round 7, D-presign-45: round 6's own node alone stopped the holder, and its one false "spent" lost the claim). One source's "spent" stops nothing; one source's "unspent" costs only re-sends that nodes refuse.
   - **The own node is never dropped** (fix round 6, rev373a M-16, D-presign-40), as a submit path or as a height source, because another source disagrees: a tower whose own node lags the **confirmed** tip by more than one block raises `node_lag` and submits **also** through its servers (TR-4: every path, every block); the node's non-final refusals step down only its own path, and its acceptance still places. Two sources whose headers contradict each other raise `tip_disagree`; both stay in use, and the confirmed tip follows the header two sources agree on.
   - **What the own node is taken as right about** (fix round 7, rev373a M-18, rev373b R6-M2, R6-L1, D-presign-45): only what it validates itself. Its headers are valid on the branch it follows (proof of work and the network's header rules, or signet's block solution), and its "accepted" or non-final refusal is right for the tip of that branch, because it checks every transaction against it. That covers no input in full: whether its branch is the network's (an eclipsed node follows a minority branch, slower, or on testnet a minimum-difficulty branch up to 6 high), whether its tip is current, whether what it accepts reaches miners, its fee estimate (its own mempool, which its peers feed and nothing validates), its relay policy (its own settings), its spend report beyond its own branch, and its report of c. So the own node is one counted source on every row of TR-7 (c), outvoted like a server, and the model searches its lies on every input but time (table I; PS-H37).
2. **The mempool**, from at least two non-host servers or an own node. **No decision rests on one server's answer** (fix round 5, TR-4): presence never stops a send (every rung goes to every path every block), a refusal steps down only its own path (only a non-final one steps it down; any other reason moves nothing), and "placed" needs the own node or two servers.
   - is the parent there, is each sent rung or child there, is there a conflicting spend, and which rung of a held ladder is there (another holder's: logged, never acted on, TR-5);
   - `mempoolminfee`, which decides nothing: a fall re-sends the same scheduled rung (4.4), and a live child always goes with its parent as a 1p1c package (4.3), so no one source's value builds anything (fix round 7, rev373a L-18; round 6's `depth(X)`, which no decision read, is gone: rev373a N-13).
3. **Fee readings:** `next_block`, `L6`, `L72`. **The reading** (fix rounds 6 and 7, rev373b R5-M1, R6-M2, D-presign-41, D-presign-46) is the **lowest** current reading of the own node (while it is current: its tip at most one block below the confirmed tip) and the counted servers, and only when **at least two sources** give one; otherwise none (a claim then starts at its lowest matured rung and climbs by height). Round 6 took the own node's estimate alone while it was current; a current own node whose estimate lags a spike (Core's `estimatesmartfee` does for hours) sent a calm late waker 11 to 15 steps up. Readings more than ×2 apart raise `fee_disagree`. So one high reading, the own node's included, moves nothing, in every source set; one low reading costs time, never the payment (the climb moves one rung per block, G-6 takes the coinless top in the last 6 blocks). **They are used for paid live children (4.3's payout row) and for one thing on a pre-signed ladder:** the claim ladder's G-1 start and its "risen reading" step, always capped by the height schedule (TR-2). No catch-up, wake, backing or G-2 decision reads a fee reading. No late or penalty rung is chosen by a fee reading, and no fee reading lifts any rung above its height schedule. The #368 level is read only for display (4.7).
4. **Time to deadline**, per incident:
   - penalties: `penalty_send_by` = c + W − B − A − M;
   - claims: the commitment's confirmation (item 10) + D/2 (top matured) and + D (the host's timeout valid);
   - late ladders: from L + 1 (L_h + 1) until the host's own path opens, O = c + W for `to_local` and max(h + 1, c + D) for a host-offered output; O is known from the late-blob header PSM-12 asks for; without it TR-1 takes O = c + W with W from the session's terms (2.5) for `to_local`, and O = max(L, c) + R·k only where the terms give W = D = D_late (signet 1.0) and h ≤ c + D (rev373a L-11: a session with D_late < W, which exit.md allows down to 72, needs the header for its host-offered outputs). **Precondition:** W, D ≥ D_late; otherwise the last rung would fall after O (rev373b R2-L3);
   - payouts: none.
5. **Rungs unlocked:** for each held ladder, the highest rung whose lock (nSequence or nLockTime) is met at the next block.
6. **Own budget** (fee-paying towers only):
   - the incident's cap left;
   - the member's or pool's allowance left;
   - the daily operator cap left, counting each armed incident's highest broadcast fee as spent;
   - the float.
7. **The member's orders:** each bump order's kind, preset, per-incident cap, role, the tower's allotment of the member's total (4.5) and `retain_until` (#348 8.2).
8. **Relay policy** (PSM-3): each server's minimum relay fee, incremental relay fee, TRUC and P2A support and dust limits, read at start and once a day (unknown where a server cannot say), **for alerts and for live children only**; a live child is built to the lowest value of at least two sources (any two of them; the own node counts as one source, like a server) and to the reference policy otherwise, so one source's high minimum or incremental fee raises no child, and one low value costs at most a refusal that the rebuild rule of 4.4 answers (fix round 7, rev373a L-18; the bound is the preset, cap and allotment of 4.5 in every case). A pre-signed ladder's send set is computed at the fixed reference policy (Core 29.1's 0.1 sat/vB for both fees, TRUC and P2A), so every holder has the same one, whatever its servers say (TR-3; D-presign-27). A server at the old 1 sat/vB is an observation for PSM-3's alert, never a floor.
9. **Time** (fix round 6, D-presign-43): the clock fallback, the 2-block / 30-minute `tip_stalled` timer and `LATE_ACK_TIMEOUT_S` count **monotonic** time, which no time server moves; the wall clock enters only the 2-hour header check (item 1), against max(wall clock, the confirmed tip's header time). A wall clock below the confirmed chain's median-time-past, or one that makes two sources' headers look future-dated, raises `clock_skew`.
10. **The commitment's confirmation** (fix round 7, rev373a M-17, rev373b R6-M1, D-presign-44): c, the height of the block that confirms the commitment T, which every schedule counts from (claim maturity c + 1 + 2j, G-2's anchor c + 2·top, b0 = max(L, c), O = c + W, G-6's last 6 blocks before c + D, `penalty_send_by`); likewise s for an HTLC transaction, and the confirmation of a payout's parent (its give-up).
   - **Only a proven inclusion counts:** a Merkle proof (Electrum's `blockchain.transaction.get_merkle`, Esplora's `merkle-proof`, Core's `gettxoutproof`), or the block itself fetched and its Merkle root recomputed, checked against a header the tower holds from item 1's checked chains. A height reported without a proof counts for nothing, from a server or the own node (round 6 read c from nowhere in particular; real code would take one server's `get_history` height, and one source 20 blocks late lost the late output: model, PS-H36).
   - **The confirmed c** is a proven inclusion in a block that any two counted sources hold (the own node counts as one source, like a server), at or below the confirmed tip. It alone sets the expensive steps (the last late rung's height and O, G-2's anchor and the backed rungs' maturity), the step-down floor of 4.4, and the trigger of anything that spends the member's balance. Once known it holds; only a reorg of the confirmed chain moves it (TR-7 (d)).
   - **The ordinary c** is the confirmed c with a full source set. With two sources it is the **earliest** proven inclusion on any checked chain, held, so no ordinary step is late: an early one (a branch of one source's own that carries T earlier) can only hasten ordinary steps, which consensus caps (a claim rung the real chain has not matured is refused as non-final, and the floor is the confirmed c's), under `sources_short`. Penalties and the claim trigger start on the ordinary c, the first proven confirmation, never "B deep".
   - **What one source can cause:** a late, early or absent report moves nothing with a full source set (any other source's proof carries c; a report on a branch the others do not hold is not on the confirmed chain). With two sources a source on its own branch can hasten ordinary steps or hold the expensive ones (the named residual of TR-7 (c)).

### 4.2 Classes a tower never touches

A tower never publishes or pays for:
- the member's own commitment (W2);
- the host's commitment, HTLC-timeout or forced exit, or anything whose stake is the host's (D-towerfee-3);
- a step not on the member's own path;
- a payout before E;
- a claim or late rung against a **revoked** commitment.

A tower never adds an output beyond its own change, never skips a locked rung (the chain refuses it anyway), and never pays a child on a penalty (CH-17).

### 4.3 What to broadcast, by class

| Class | Trigger | What to send | Step up | Give up |
|---|---|---|---|---|
| Penalty (P) | a revoked host commitment, or its HTLC transaction, confirmed (the first proven confirmation, 4.1 item 10); rung 0 MAY go as a package once seen in the mempool (watchtower.md 4) | **every matured rung, lowest first, every block** (10.3a order). The chain keeps the highest valid one | by lock only; no estimate is used | the output spent by any rung, B deep |
| Claim (C) | the host's current or unrevoked commitment confirmed (proven, 4.1 item 10) with the payment output on it, and the seal opened | **TR-2:** #359 G-1's start, the lowest matured rung of the send set that clears the holder's reading (rung j matures at c + 1 + 2j); **never above the highest matured rung at the ordinary tip**, and stepped down on a non-final refusal (TR-7) | **one rung per new block of the ordinary tip left unmined** (a jump of several blocks is one rung, or G-1's start at the new tip if higher: TR-8), a risen reading sooner, never above the height schedule; never on another holder's rung (TR-5). **G-2 as written, on the confirmed tip alone:** a backed or coin rung only once this holder's coinless top is placed (own node, or two servers) and the confirmed tip has passed max(the confirmed tip at placement, c + 2·top) by 2 blocks unmined, then one per unmined confirmed block; never first; unconfirmed, the coinless top stays and `tip_stalled` alerts. G-6's late wake goes to the highest matured **coinless** rung | the output spent, B deep. **If the commitment is revoked: stop, and send the penalty instead (G-4)**. A late rung seen on the output changes nothing (TR-6) |
| Late (C, nLockTime) | the host's commitment confirmed (proven, 4.1 item 10) and its `to_local` or host-offered output unspent at L + 1 (L_h + 1) | **TR-1:** at tip t, rung ⌊(t − b0)/k⌋ of the send set, b0 = max(L, c) (L_h for a payment output), k = 12 | **by height only: one step every k blocks, whatever the market; a spike never causes a jump.** Equal-fee rungs at the cut count as one (the lowest is sent). The rungs below the last step on the ordinary tip. **The last rung (V − 330) only from confirmed tip max(b0 + (R − 1)k, O − k − 1): the final k blocks before the host's own path opens** (at signet values tip c + 132: mined alone in blocks c + 133 to c + 143, racing the host's path in block c + 144); unconfirmed, the highest ordinary rung stays and `tip_stalled` alerts. A claim rung seen on the output changes nothing (TR-6) | the output spent, B deep |
| Late and claim on one host-offered output | a late host commitment whose host-offered output also carries a released claim | **two independent schedules on one outpoint** (TR-6): a claim-only holder runs TR-2, a late-only holder TR-1, each whatever it sees of the other; **a holder of both sends, each block, the one of its two scheduled rungs that pays more**. Nobody yields to, or waits on, a rung it does not hold (D-presign-28) | each by its own schedule | as above |
| Payout or tree step, fee-paying tower | a bump order of kind payout or tree step, at E + 1 or at the member's order | the parent with the anchor-only child if the market is ≤ about 1.3 sat/vB and the package clears the floor; otherwise the parent and a P2A child at min(the reading, preset ceiling) (4.1 item 3: one high reading, the own node's included, never raises it; rev373a L-16), always as a `submitpackage` 1p1c, so no `mempoolminfee` reading decides how it goes (fix round 7, rev373a L-18) | the preset's wait (Low 6, Normal 3, High 2 blocks stuck, counted on the confirmed tip). At the cap: hold at the cap less the incremental fee. **What one source costs:** one high reading nothing; one low reading a child below the market, raised after the preset's wait (a delay of at most that many blocks, `fee_disagree`); one false refusal nothing (a rebuild needs the own node's or two servers' refusal); never above the member's preset, cap and allotment (4.5) | the parent confirmed (proven, 4.1 item 10); a conflicting spend B deep (two counted sources); `retain_until` passed; the cap spent |
| Payout, keyless tower (2.6; on by default at #374 8b6f18d3, A15) | E + 1 | the payout and its anchor-only child | none | as above |

**Under the open rulings:** if ruling 3 takes the half-value cut, "the last rung" is ⌊V/2⌋ and the same end rule holds; under ruling 4 (a′) the ladder is its last rung alone, sent at L + 1 (the live sweep goes on top); under (a-half) the late ladder follows the penalty row.

### 4.3a The late schedule by height (model table F)

At c ≥ L (B-28: every rung valid), signet W = 144, no header: the rung every holder sends, by the tip's offset from c, **whatever the market**. Rung 0 of V = 2,220 is already the cut (1,110); its next rung is the last (1,890), at tip c + 132. Each row holds at a market of 8, 60 or 400 sat/vB alike: the market only decides which of these rungs is mined.

| Tip − c | V = 2,220: rung, fee | V = 15,000: rung, fee | V = 100,000: rung, fee |
|---:|---|---|---|
| 0 | 0, 1,110 | 0, 1,460 | 0, 1,460 |
| 12 | 0, 1,110 | 1, 2,920 | 1, 2,920 |
| 24 | 0, 1,110 | 2, 5,840 | 2, 5,840 |
| 36 | 0, 1,110 | 3, 7,500 | 3, 11,680 |
| 48 | 0, 1,110 | 3, 7,500 | 4, 23,360 |
| 60 | 0, 1,110 | 3, 7,500 | 5, 46,720 |
| 72 | 0, 1,110 | 3, 7,500 | 6, 50,000 |
| 120 | 0, 1,110 | 3, 7,500 | 6, 50,000 |
| 131 | 0, 1,110 | 3, 7,500 | 6, 50,000 |
| 132 | 11, 1,890 | 11, 14,670 | 11, 99,670 |
| 143 | 11, 1,890 | 11, 14,670 | 11, 99,670 |

What it costs: in a spike above the cut, the cut rung waits in the mempool until the final 12 blocks (mined alone in 11 of them, racing the host in block c + W), instead of the last rung going at once and taking V − 330. The member has all W blocks alone (4.4b.1), so the wait costs nothing unless every holder is down at the end, which is the residual case 6 of 4.4b.5b already states. On a host-offered output that also carries a claim, the wait does not hold the claim back: the claim ladder runs on its own schedule and replaces the waiting cut rung once it pays more (TR-6; model: at V = p = 15,000 and 60 sat/vB the claim confirms at c + 33).

### 4.4 Rebroadcast and eviction

- **Every block, send each held ladder's scheduled rung to every path** (each counted server and the own node), **whatever any path says is already in its mempool** (fix round 5, rev373a M-15, rev373b R4-M2; a broadcast is idempotent). Held live children likewise.
- **Also re-send at once** on any drop of `mempoolminfee` and on any conflicting spend that is not a rung of the same ladder (D-cover10-28, TB-L4; another ladder's rung on the same output included, TR-6): **the same scheduled rung, never a higher one**. The node keeps whichever pays more.
- **A rung or child that a node refuses:**
  - for ladders, nothing more: the send set already holds only rungs that relay and replace at the reference policy; the rung is re-sent at the next block, and the schedule moves only with the tip;
  - if the refusal is "non-final" (its BIP 68 or nLockTime lock not met on the node's chain: the tip ran ahead of the real one, the node lags, or the path lies), send **that path** the next lower rung of the send set at once, down to the first one it accepts, **never below the rung matured at the confirmed tip** (counted from the confirmed c, 4.1 item 10; TR-4, TR-7). Other paths keep the scheduled rung; the schedule does not move;
  - a path that gives no refusals (a P2P peer: BIP 61 is gone; rev373a L-14) gets the send set's rungs in ascending order from the rung matured at the confirmed tip up to the scheduled one, each block; each peer keeps the highest one matured on its chain;
  - "accepted" or "in the mempool" from one server **places nothing** (TR-4): a rung is placed only on the own node's acceptance or two counted servers';
  - if the refusal is "a higher rung of the same ladder is already there" (another holder's), **do nothing more on that path** (TR-5): never adopt it, re-send it or climb from it; the own schedule keeps moving with its tip, and the scheduled rung goes to every path again next block (TR-4; fix round 6, rev373b R5-L1);
  - if the refusal is a conflicting spend of **another** ladder or path that pays more (TR-6), log `conflict_ahead` and re-send the scheduled rung each block; never send above the schedule to beat it;
  - for live children, re-build at the incremental fee above **only on a "fee" refusal from the own node or from two counted servers** (fix round 6, rev373a L-16); one server's refusal moves nothing.
- **Evictions:**
  - three evictions of the same incident mark it `under_attack`;
  - this raises alerts and **never** an automatic escalation beyond the caps (#348 5.1);
  - a payout under a hold is pushed at the cap and waits for the market to fall, as the member's wallet does under rule (iv).
- **Cycling of a live child:** a fresh child every block within budget (#348 3.4).
- **Move the incident's coin** in the block after the parent confirms, so an old child cannot be re-sent and billed (#348 3.3).

### 4.5 How the member's P2A instructions bound a fee-paying tower

**The instruction** is #348's **bump order** (8.2), signed by the member's session key. Per parent, it carries:
- the kind (payout, tree step, claim twin, late sweep);
- the parent's txid and P2A vout;
- whether it is dated;
- the stake;
- the **preset** (share, sat limit, rate ceiling, blocks stuck before a raise);
- the **per-incident cap**;
- whether a hold may be ended, and up to what;
- the role (primary or backup);
- `retain_until`.

**The tower may spend on that parent at most** the least of:
- the order's cap;
- the preset's limit L = min(o(min(r, ceiling)), ⌊share × output⌋, sat limit);
- its own signer caps (per incident, per member, per day, the float);
- **the tower's allotment** of the member's total for the period (below).

Its child pays only to tower change. The binding is economic: the member refuses a debit above these, so it bounds what the member pays, not what a tower may choose to spend of its own.

**What #348 leaves out, and this note adds (D-presign-15):**
1. **A member-side total, split into per-tower allotments.** The member's `max_total` for a period is divided among its fee-paying towers, and each order carries the tower's allotment, signed with it. Each tower's signer enforces its own share, so the sum is bounded before any spend, not only by refusing receipts afterwards. **PSM-4.**
2. **Which transactions:** the order names one parent, and the tower refuses any parent that is not of the order's kind and txid (#348 7.2's trigger-time checks). This needs nothing more.
3. **The repayment output:** none in the default. The member pays through its allowance and the bump receipt (#348 8.3):
   - billed only for a child confirmed **in the same block** as its parent;
   - at most the latest logged child's fee, less the 240-sat anchor;
   - with a coin proof.
   - The member-signed template with a repayment output is D-towerfee-9, later (AF-33).

### 4.6 Two or more towers, failing closed

**Pre-signed ladders: each holder runs its own schedule, capped by height** (fix rounds 2 to 4; `watchtower.md` 7.1: "each tower acts alone"; D-presign-23). This covers penalty, claim, backed, coin, cover and late ladders. **The rule:** a holder sends only its own scheduled rung of a ladder it holds, computed from the blob, its two tips (TR-7) and (for a claim's start only) its own fee reading; no rung it sees from anyone else moves that rung. The ordinary steps (every claim rung, every late rung below the last) follow the ordinary tip (the confirmed tip with a full source set, the high tip with two servers), so no single stale, silent or lying-high source moves them; the expensive, irreversible steps (the last late rung, any backed or coin rung) run on the confirmed tip alone, so no single source triggers or postpones them; and no step rests on one server's mempool answer (TR-4). TR-7 (c) is the whole rule in one table.

- **TR-1, late ladders.** From the blob: the fees, rung 0's lock time o (L, or L_h), the step k (rung 1's lock time less o; 12), R, and O when the header gives it. From the chain: the ordinary c and the confirmed c_c (4.1 item 10; fix round 7), the ordinary tip t and the confirmed tip t_c (TR-7). With b0 = max(o, c): rung n = min(⌊(t − b0)/k⌋, R − 2) for t ≥ b0; **the last rung only from t_c ≥ max(max(o, c_c) + (R − 1)k, O − k − 1)**, with O taken from c_c, and never before c_c is known (until then the highest ordinary rung of the send set), so it can be mined only in the final k blocks before O (alone in k − 1 of them, racing the host's path in block O). Without the header O = c + W from the session's terms (`to_local`), or b0 + R·k where the terms give W = D = D_late (4.1 item 4); both give tip c + 132 at signet values. For c ≤ L at those values TR-1 is #374 2.7's "each rung as it becomes valid"; for c > L it climbs from c instead of sending every valid rung at once (D-presign-29). No fee reading enters.
- **TR-2, claim ladders** (fix round 3; rev373a M-10, rev373b R2-L1; #359 G-1 and G-2 kept as written, with three additions asked of #359 in PSM-13). **The height schedule** is the highest rung of the send set matured in block t + 1 (rung j at c + 1 + 2j), t the **ordinary tip** (TR-7) and c the **ordinary c** (4.1 item 10; fix round 7); it is a cap, not a start. A rung the real chain has not matured is refused as non-final, and the holder steps down to the next lower rung at once, so the rung in the mempool is never above the real matured rung. A holder (tower or locked watcher alike) **starts at the lowest matured rung of the send set whose rate is at or above its clearing reading** (the cap if none clears); after every new block of the ordinary tip in which the output stays unspent it sends the next rung of the send set (**one rung per new tip seen, however far the tip jumped**: a jump of several blocks, a catch-up after a stall or a holder's own downtime, is a wake, and the holder takes the higher of the next rung and G-1's start at the new tip; fix round 6, D-presign-42), and a risen reading may move it up sooner (to the lowest matured rung at or above it); **never above the cap**. **Backed and coin rungs only under G-2 as written, on the confirmed tip alone** (fix round 5, rev373a M-14, M-15 (b)): G-2's count starts once this holder's coinless top is **placed** (TR-4: the own node accepted it, or two counted servers did), from the **anchor** max(the confirmed tip at placement, c_c + 2·top), c_c the **confirmed c** (fix round 7: never one source's report of c); acceptance proves the top matured, so c_c + 2·top is never above the real tip, and the confirmed tip is never above it either, so no single server moves the anchor up (postponing) or down (hastening). The first backed rung goes at confirmed tip anchor + 2 with the output unspent, then one per unmined confirmed block, never above the highest backed rung matured at the confirmed tip; never the first rung sent. The high tip enters nothing of it. Unplaced or unconfirmed, the holder stays on the coinless top and, once one is due, alerts (TR-7). The only early case left is honest lag: a confirmed source one block behind at placement makes the count at most that block early (`node_lag` above one block). G-6's "in the last 6 blocks, go straight to the highest matured rung" means the highest matured **coinless** rung (G-2 rules out a backed rung first), and its "last 6 blocks" are counted on the ordinary tip (fix round 6, rev373a L-15: one lying-high server no longer fires it early with a full source set).
  - **What the cap buys.** In a spike every holder is on the cap at every tip, the most consensus allows (the BIP 68 locks), so nothing is lost against round 2's TR-2. A reading (honest, low or lying) moves a claim rung only within the cap, so its worst case is round 2's TR-2 and its ordinary case is G-1's "a calm market or a late-waking phone burns nothing". Two holders with different readings send different rungs; the node keeps the higher; neither moves on the other's (TR-5), and each moves at most one step per new block of its own ordinary tip, so they cannot ratchet.
- **TR-3, the send set.** Computed from the ladder alone at the fixed reference policy, **Core 29.1's 0.1 sat/vB** for both fees (3.7; D-presign-27): the rungs a holder may ever send. Every claim rung is kept; of equal-fee late rungs at the cut only the lowest. The scheduled rung maps to the highest kept rung at or below it. Every kept rung pays at least 0.1 sat/vB × its size more than the one before, so it replaces its predecessor at the current default policy. A node at the old 1 sat/vB is an observation (PSM-3 alerts), never a floor.
- **TR-4, send to every path; nothing rests on one server's mempool answer** (fix round 5, rev373a M-15, rev373b R4-M2). Every block a holder sends its scheduled rung to **every** counted server and its own node, **whatever any of them reports as present** (a broadcast is idempotent; presence is logged, never a reason to skip). A non-final refusal steps down **only the path that gave it**: that path gets the next lower rung of the send set it accepts, never below the rung matured at the confirmed tip; every other path keeps the scheduled rung, and the schedule itself never moves on a refusal. A path without refusals gets the ascending rungs of 4.4. A rung is **placed** only when the own node accepts it, or two counted servers do; one server's "accepted" or "in the mempool" places nothing and starts nothing (G-2's count needs a placed top). When nothing is placed the holder simply keeps climbing by height. Late holders at one ordinary tip send the same txid, which contests nothing; a holder one block ahead sends the same rung or a strictly later one, which replaces the earlier; never a lower one (the model checks monotonicity). **A rung changes only when a tip changes**, by at most one step of its own schedule per new tip seen (or, for a claim, a risen reading within the cap, or G-1's start at a tip that jumped: D-presign-42).
- **TR-5, a higher rung of the same ladder than the own schedule gives** (from the member's live wallet, another holder with a higher reading or tip, or a holder that breaks the rule): **do nothing about it.** Do not adopt it, re-send it or climb from it; **send the scheduled rung to every path anyway** (TR-4): a path that really holds the higher rung refuses it, and that refusal affects that path only (fix round 6, rev373b R5-L1: round 5's "do not send the own lower rung while it is there" let one server that reports a rung present stop every send; model PS-H33); log `rung_ahead` with its txid. The own schedule keeps moving with its tips (the ordinary tip for ordinary rungs, the confirmed tip for the expensive ones), and the own rung replaces the other once it pays more. A lower rung of the same ladder: send the scheduled rung, which replaces it.
- **TR-6, conflicts and what a tower may replace** (fix round 3; rev373a M-12, rev373b R2-M1; D-presign-28).
  - **When two pre-signed transactions conflict:** exactly when they spend a common outpoint. So: (i) any two rungs of one ladder (each spends the ladder's output); (ii) a claim, backed or coin rung and a late rung of the **same host-offered output** (one outpoint, two leaves: the claim's preimage path with nSequence 1 + 2j, and the late leaf with nLockTime L_h + jk); (iii) a backed or coin rung and any other spend of its backing or coin. Nothing else a tower holds conflicts: the late ladder on `to_local` and a claim spend different outpoints; coinless ladders on different outputs never conflict, **but backed rungs of two claims on one host commitment share one backing (the member's `to_remote`), so they conflict by (iii)** (rev373b R3-L1): a backed rung refused for a conflict on its backing falls back to that holder's coinless top for its own output, so no output is left bare; penalties spend a **revoked** commitment's outputs, where no claim or late rung is ever sent (G-4, 4.2); P2A children spend only their parent's anchor.
  - **What a tower may replace:** only by sending **its own scheduled rung** of a ladder it holds (TR-1 or TR-2); the node replaces a conflicting spend only if that rung **pays more**: at least the incremental fee × its size more in fee (BIP 125 rules 3 and 4) **and** a higher feerate (rule 6 before cluster mempool, the feerate diagram after it; the two ladders differ in size, 152 and 146 vB, rev373a L-12; across leaves and versions under full RBF, [A] until PSM-M4 measures it). A tower never sends a rung above its schedule to beat a conflicting spend, never adopts or re-sends a transaction it does not hold, and treats another ladder's rung on the same output like any other conflicting spend (4.4): **it re-sends its own scheduled rung every block; it never yields to it or waits on it.**
  - **Two ladders on one host-offered output are independent schedules.** A claim-only holder runs TR-2 and a late-only holder TR-1, each whatever it sees of the other; a holder of both sends, each block, the one of its two scheduled rungs with the higher feerate (the other would be refused or replaced). So at every height the mempool holds at most the higher of the two scheduled rungs, and a stale late rung (its holder silent) is replaced by the claim ladder once the claim's scheduled rung pays more, as a stale claim rung is by the late ladder. Model: V = p = 15,000 at 60 sat/vB with the late holder dead at c + 40, the claim confirms at c + 33; V = p = 2,220 at 8 sat/vB with late rung 0 (1,110) left stale, the claim replaces it and confirms at c + 23.
  - **The member's live spend** (4.7) is a conflicting spend like any other: a tower re-sends its scheduled rung, which the node refuses while the member's spend pays more. Towers never fight a member spend that pays at least their rung.
- **TR-7, the height: two tips, one per direction** (fix round 4; rev373a M-13, rev373b R3-M1; round 3's single confirmed tip froze every claim climb behind one stale server of two; fix round 6, rev373a M-16, L-15, N-12: the ordinary tip; D-presign-34 to -37, -40, -42, -43).
  - **The ordinary tip** (fix round 6, D-presign-40) moves every ordinary step: the **confirmed tip** when the holder has a full source set (at least three counted sources answer: the own node and two servers, or three servers; fix round 7, D-presign-45), the **high tip** otherwise (two sources, shown as the standing alert `sources_short`), raised by the clock tip either way. With a full set one lying-high source, the own node included, cannot hasten an ordinary step (the confirmed tip needs two agreeing sources) and one stale or silent source cannot hold one back (the other two carry it); round 4's reason for the high tip (one stale server of the minimum two froze every climb) applies only where the set is not full.
  - **The high tip** is the highest height any one counted source reports with checked headers (4.1 item 1). **The clock** (fix round 5, rev373b R4-M1, rev373a L-13; fix round 6, rev373b nit, rev373a N-12) runs from h, the highest value the tip it raises has reached (the confirmed tip with a full set, the highest header any counted source has shown without one), and m, the **monotonic** minutes since h last **rose** (a header at or below h resets nothing, so a source trickling low fork headers cannot hold it off; with a full set a server that shows high headers and goes quiet does not move h at all). It adds nothing while m < 100; from m = 100 it adds one block, and one more per further 20 minutes: h + 1 + ⌊(m − 100)/20⌋. **Why 100:** block intervals at a 10-minute target are taken as exponential [A], so a gap of m minutes with every source live has probability e^(−m/10); 10·ln(10,000) = 92 minutes is the 1-in-10,000 gap, rounded up to 100 (e^−10, about 1 in 22,000 intervals: about once in 150 days at 144 blocks a day, with honest sources). **Why slow:** at one block per 20 minutes the clock never runs ahead of 10-minute blocks; it exists only so that a total outage does not freeze the ordinary steps, and the first real header puts the high tip back on the chain. A stale, lagging, withholding or silent source cannot hold the high tip down.
  - **What the clock can cost, every source honest** (model table G, PS-H30): in a natural gap of g ≥ 100 minutes, at most 1 + ⌊(g − 100)/20⌋ extra climb steps of a claim (each about ×1.5), never above the rung the real chain has matured (the node refuses the rest), and never the last late rung or a backed rung. R4-M1's late waker at p = 1,000,000 and 2 sat/vB holds rung 8 (429 sat) through any gap under 100 minutes, rung 9 (643) at 100, rung 10 (965) at 120 and rung 13 (3,255) at 180 minutes (a 1-in-66-million gap); round 4's clock took it to 4,882 sat after 30 minutes and 999,670 after 2 hours. Testnet's intervals are not exponential (testnet4's 20-minute minimum-difficulty rule makes long gaps rarer; testnet3's storms leave long gaps after them): the per-gap bound holds whatever the distribution, only its frequency is signet's.
  - **The confirmed tip** is the higher of the highest height at which at least two counted sources report the same header, any two of them (the own node counts as one source, like a server; fix round 7, D-presign-45: the own node alone confirms nothing), and the last confirmed tip (one source answering holds it; only a reorg those sources report lowers it).
  - **(a) Ordinary steps follow the ordinary tip: the cheap direction, bounded by the value.** Every claim rung (G-1's start, the climb, the height cap, G-6's last-6-blocks wake), every late rung below the last (TR-1's step every k blocks, up to the cut ⌊V/2⌋), and every "blocks unmined" count that moves them. Being early costs at most a higher rung of a ladder consensus already caps; being late loses the payment at c + D (or the late output at O). **A rung the real chain has not matured is refused as non-final** (BIP 68 on claim rungs; nLockTime on late rungs for c ≤ L), and the holder sends the next lower rung of the send set at once, down to the first one accepted (4.4). So what reaches the mempool is never above the real matured rung, whatever any tip says.
  - **(b) Expensive, irreversible steps run on the confirmed tip alone:** the last late rung (V − 330), and every backed or coin rung, which spends the member's own balance or coin (G-2's whole count, from TR-2's anchor). **One server's headers can never trigger them, and never postpone them** (fix round 5: the high tip enters none of their counts). When the high tip calls for one and the confirmed tip does not reach it, the holder sends **the highest ordinary rung** (the late cut rung; the claim's coinless top), logs `tip_unconfirmed` and fetches further servers to confirm; when the step has been due for 2 blocks or 30 minutes it raises **`tip_stalled`**, shown to the member on a locked device, asking for a live sign (4.7).
  - **Penalties need no tip:** every matured rung goes every block, and the chain refuses an immature one.
  - **When the sources disagree** (two sources report different headers at one height: a fork, a liar, or an eclipsed own node), the confirmed tip follows the header two sources agree on, and holds at the last height any two agree on when none do; the tower raises `tip_disagree`, and every source stays in use as a submit path (fix round 7: round 6 let the own node's chain win, so one own node on a slower branch held the confirmed tip down and lost the late output; model PS-H37). With a full source set the ordinary steps follow the confirmed tip, which two agreeing sources of three carry; with two sources the high tip follows the higher branch, so ordinary steps go on (a branch a node rejects shows up as non-final refusals, and the holder steps down); the expensive steps wait for a further source, as in (b).
  - **(c) Every input, and what one dishonest or stale source can cause** (fix rounds 6 and 7; rev373a M-16, M-17, M-18, L-15, L-16, L-18, N-12, N-13, rev373b R5-M1, R5-L1, R6-M1, R6-M2, R6-L1; round 5's step-class cells are kept in table H; model table I and checks PS-H25 to PS-H37).
    - **The two invariants.** For one source (the own node, one counted server, or the tower's time source) that lies about any one input, or goes stale or silent: **(i)** it cannot cause the loss of the payment (the claim, coinless or backed, mined before c + D; the last late rung out before O) or of a penalty (sent from the first proven confirmation, so mined before `penalty_send_by`); **(ii)** it cannot cause a spend of the member's balance (a backed or coin rung) or an expensive rung (the last late rung, V − 330) earlier than with honest sources, or where honest sources send none. **Everything else is an overpayment of at most one schedule step, or an alert.** The own node is in scope as one source on every input (fix round 7): it is taken as right only about what it validates itself (4.1 item 1), which settles no input alone.
    - **Where they hold.** With a **full source set** (three counted sources answering: the own node and two servers, or three servers): both invariants and the step bound, without exception; the model finds no rung reaching a mempool earlier than honest, for any lie, the own node's included. With **two sources** one cannot be outvoted: (ii) still holds; a loss or an overpayment of more than one step can happen only under the standing alert `sources_short` (the named residuals below), which the wallet shows from setup on.
    - **Every input the procedure reads is a row.** An input that no decision needs is not read by one: the #368 level reaches only the display, relay policy only alerts and live children (built to the lowest of two sources' values, 4.1 item 8), `mempoolminfee` only the re-send of the same rung (a live child always goes as a 1p1c package), and the median-time-past only `clock_skew`; another holder's rung and a conflicting spend are logged, and the only re-send they cause is the same scheduled rung. The completeness list below checks every fact the procedure names against these rows. "Full" is the own node + 2 servers, or 3 servers; "two" is two servers and no own node (or the own node and one server).

    | Input (what reads it; whose reading counts) | One source too high, or a false positive: worst case and bound | One source too low, stale, silent, or a false negative: worst case and bound | Alerts | Hostile cases |
    |---|---|---|---|---|
    | **Headers and heights** (every claim and late step; the ordinary tip: the confirmed tip with a full set, the high tip with two; the confirmed tip alone for the last late rung and G-2 with its anchor; any two agreeing sources, the own node counting as one source, like a server) | Full: **nothing** (the confirmed tip needs two agreeing sources; model: every rung as honest at +1, +6 and +132, and with the own node 6 high on a testnet minimum-difficulty branch). Two: ordinary steps hasten, never above the rung consensus has matured; a jump moves a climb one rung (D-presign-42), so a claim is at most one step over; a late rung below the last at most ⌈lie/12⌉ steps early for c > L, never above the cut ⌊V/2⌋, none for c ≤ L (0 blocks on signet, about 6 on testnet); the last late rung and backed rungs: nothing | Full: **nothing** (the other two carry the confirmed tip; the own node eclipsed on a slower branch included, where round 6's own-node rule lost the late output). Two: ordinary steps nothing (the high tip is the higher); the last late rung and backed rungs stall on the cut or the coinless top, and the output or p is lost only if the market stays above it until O (c + D), no further source confirms and the member does not sign live (the residual). A source on its own fork: as stale | `tip_unconfirmed` (a log), `tip_disagree`, `tip_stalled` once an expensive step is due, `sources_short` | **PS-H25**, **PS-H26**, **PS-H32**, **PS-H37** |
    | **The commitment's confirmation** (c, s, a parent's confirmation: every schedule's start; only a proven inclusion counts, 4.1 item 10; the confirmed c, in a block two sources hold, for the expensive steps, the floor and G-2's anchor; the ordinary c, the confirmed c with a full set and the earliest proven one with two, for ordinary steps, the claim trigger and penalties) | An early report: full **nothing** (unproven, it fails its proof; on a branch of the source's own, the block is not on the confirmed chain; model: one server's unproven report 40 early sent V − 330 at c + 92 under round 6, as honest now). Two: a branch of its own that carries T earlier hastens ordinary steps, never above the rung consensus has matured (the floor counts from the confirmed c), at most one step in the model; the expensive steps nothing | A late or absent report: full **nothing** (another source's proof carries c; model: 20 late lost the late output under round 6, and held the claim to c + 47; now c + 132 and c + 27, as honest); the own node's included. Two: a source on its own branch where T is later stalls the expensive steps (no block two sources hold); ordinary steps and penalties nothing (the earliest proven c) | `tip_disagree`, `tip_stalled` once an expensive step is due, `sources_short` | **PS-H36** |
    | **Liveness and lag** (which sources answer; `node_lag`, measured against the confirmed tip); decides no path and no height source | A source answering every other block: full nothing; two: at most one block of delay (G-2 counts only blocks the confirmed tip rises) | The own node stuck or lagging: **nothing** (never dropped as a path or a height source, M-16; the servers carry the confirmed tip; its non-final refusals step down only its own path; its fee reading is not used while it lags). The own node down: the holder is on two servers, the "two" column of every row | `node_lag`, `sources_short` | **PS-H17**, **PS-H32**, **PS-H37** |
    | **Mempool acceptance** ("accepted", "in the mempool"); read only for "placed" | A false "accepted": **nothing** (placing needs the own node or two servers; presence never stops a send). The own node's acceptance is right about validity on its branch (it checks the rung), not about relay: eclipsed, its acceptances reach no miner, and **nothing** follows (every rung still goes to every path; G-2's anchor counts from the confirmed tip and the confirmed c, so an early placement moves nothing) | A false "not there": **nothing** (presence is never read) | none | **PS-H29**, **PS-H37** |
    | **Refusals and their reasons** (non-final: step that path down, never below the rung matured at the confirmed tip; any other reason: nothing more on that path; live children: rebuild only on the own node's or two servers' "fee") | — (a refusal can only hold back) | One server refusing every rung, for any reason: full **nothing** (every other path gets every rung; the own node or the other two place the top); two: the top is never placed by agreement, so backed rungs stall (the residual, alerted). With headers 6 high as well (M-16): full **nothing**, the first backed rung at c + 26 as honest (round 5's `node_lag` drop lost p). The own node refusing every rung, as non-final or for its own policy: **nothing** (two servers place the top). A live child: nothing | `tip_stalled` | **PS-H28**, **PS-H32**, **PS-H35**, **PS-H37** |
    | **Fee readings** (G-1's start, its risen-reading step, paid live children, and the relay policy a live child is built to; the lowest current reading of the own node and the counted servers when at least two give one, else none) | One reading of 1,000 sat/vB, a server's or the current own node's: **nothing**, in every source set (model: rung 6, 191 sat, at p = 15,000 from c + 37; rung 8, 429 sat, at p = 1,000,000 from c + 59; round 5's highest reading sent 14,670 and 187,645, and round 6's own node alone 11 and 15 steps up); a live child is never raised, and one source's high relay fee builds none higher | One low reading or none: the claim starts lower and climbs one rung per block, a delay (at most 8 blocks in the model's cases), never past G-6, never above the honest rung; a live child below the market is raised after the preset's wait; a low relay value costs a refusal and the rebuild of 4.4 | `fee_disagree` | **PS-H31**, **PS-H35**, **PS-H37** |
    | **Transactions seen** (another holder's or the member's rung, a conflicting spend, the parent; logged; a conflicting spend or a fall of `mempoolminfee` re-sends the same scheduled rung) | A false "a higher rung is there", the own node's included: **nothing** (TR-5 sends anyway; round 5's wording lost the claim, model); a false fall of `mempoolminfee`: one more send of the same rung | A false "not there": **nothing** | `rung_ahead`, `conflict_ahead` (logs) | **PS-H33**, **PS-H37** |
    | **The spend status** (of each watched outpoint: the stop, and the backing's "unspent"; any two counted sources, the own node counting as one source, like a server, B deep) | A false "spent": **nothing** (one source stops nothing; round 6's own node alone lost the claim on its one false "spent", model) | A false "unspent": re-sends that nodes refuse, bandwidth only; a backed rung on a spent backing is invalid and refused | none | **PS-H33**, **PS-H37** |
    | **Time** (the clock fallback and every timer: monotonic; the 2-hour header check: max(wall clock, the confirmed tip's header time)) | A wall clock 10 hours ahead: **nothing** with a full set (headers it would admit move only the high tip); two: as the first row. The median-time-past only raises `clock_skew` | A wall clock 24 hours behind: at most one block (the own node may stall, `node_lag`; the servers carry the confirmed tip; round 5's check against the wall clock alone stalled every header and lost p, model) | `clock_skew` | **PS-H34** |

    **No dishonest source: the clock** (a natural gap, or every source silent): it moves only ordinary steps, never the last late rung or a backed rung. In a natural gap of g ≥ 100 minutes, at most 1 + ⌊(g − 100)/20⌋ extra claim steps (a 1-in-22,000 gap or rarer), never above the matured rung; a late ladder moves at most one step per 12 clock blocks (so one step in any gap under 320 minutes, and only if the gap falls at a step boundary), never above the cut, and none for c ≤ L; in a total outage it runs slower than blocks and the first header back resets it (**PS-H30**, **PS-H27**). **Two colluding sources and no own node** stay the stated hasten residual: up to V − 330, or the backing.
    - **How the model checks it** (4.6c, table I; `search`, `judge`, `holds`): every lie of every row (41 in all; 15 of them the own node's, on every row but time, run only where there is an own node), in each source set, in each of nine scenarios (a spike, a climb, two calm late wakers, a claim needing its backing, a calm claim with a backing, a late ladder at c > L and at c = L, a penalty), against the honest run of the same scenario and source set; the holder's c comes from its sources' proofs (`HolderInputs.cview`), never from the scenario: (i) the honest run's claim (or last late rung, or penalty) is not lost; (ii) no backed rung or last late rung earlier, or where honest sends none; the rung real mempools hold never more than one send-set step above the honest run's at the same tip; any delay alerted. Each round-5 rule switched back alone (the highest reading, the `node_lag` drop, the TR-5 skip, the wall-clock check, one rung per block of a jump) fails the case that found it, and so does each round-6 rule (fix round 7): c from one server's unproven report (late: the late output lost; early: V − 330 at c + 92), the own node's fee estimate alone (11 and 15 steps up), the own node's tip alone with its chain winning (an eclipsed own node loses the late output; one 6 high sends V − 330 early), and the own node's "spent" alone (the claim lost).
    - **Completeness: every fact the procedure names** (fix round 7; read top to bottom through 4.1 to 4.7 and TR-1 to TR-8). Each fact about the world is a row of the table, or derived only from rows and from data the member signed:
      - **Heights**: the ordinary, high and confirmed tips, "blocks unmined", "a new block of the ordinary tip", the 2-block wait of G-2, G-6's last 6 blocks, E + 1, `retain_until`, every "at tip t": *Headers and heights* (and *Time* for the clock tip).
      - **Confirmations**: c, s, "the commitment confirmed" (each class's trigger), "the parent confirmed" (a payout's give-up), O = c + W, b0 = max(L, c), `penalty_send_by`, c + 2·top, c + D: *The commitment's confirmation* (with the blob's W, D, L, h).
      - **Spend status**: "the output spent, B deep" (every give-up), "a conflicting spend B deep", the backing's "unspent", "the incident's coin" moved after the parent confirms: *The spend status*.
      - **Acceptance and refusals**: "placed", "accepted", "in the mempool", every refusal and its reason, "three evictions" (`under_attack`, an alert only): *Mempool acceptance*, *Refusals and their reasons*.
      - **What is seen**: another holder's rung, the member's live spend, a conflicting spend, the parent, the backup's "no adequate child seen on two servers" (a false "not there" makes the backup add a child, inside its own allotment), a fall of `mempoolminfee`: *Transactions seen*.
      - **Fees and policy**: `next_block`, `L6`, `L72`, the #368 level (display only), the relay policy a live child is built to: *Fee readings*.
      - **Time**: monotonic minutes (the clock fallback, `tip_stalled`'s 30 minutes, `LATE_ACK_TIMEOUT_S`), the wall clock (the 2-hour header check), the median-time-past (`clock_skew`): *Time*.
      - **Liveness**: which sources answer, `node_lag`, `sources_short`: *Liveness and lag*.
      - **Not from the world**: the blob's own fields (fees, lock times o and k, R, the send set, p, the late-blob header's W, D and h, the claim seal), the member's bump orders (kind, preset, caps, allotment, role), the revocation state (a commitment is revoked when the tower holds its penalty material, which the member sent; G-4 reads the txid proven in item 10 against it), and the tower's own budget ledger (its own sends and receipts). These come signed by the member, or from the tower's own records; the trigger-time mismatch check (TF-14) refuses a blob that does not match the chain.
      - Nothing else the procedure reads: `depth(X)` is gone (rev373a N-13).
  - **(d) A reorg** recomputes every schedule from the new c and tips (a confirmed c moves only when its block leaves the confirmed chain; the block that then proves T's inclusion gives the new c); a rung already sent above it stays and TR-5 leaves it alone. A rung sent from a tip the reorg removes can be mined at most as many blocks early as the reorg's depth, so at most B − 1 (rev373b R3-L2): the last late rung sent at c + 132 and kept through a one-block reorg can be mined one block early, within D-presign-22's margin.
  - **Residuals, named** (all outside a full source set but the first and last): two colluding sources can trigger an expensive step (hasten), the own node and one server included (fix round 7: an own node and a server that agree on a branch outvote the third source; on signet a branch needs the signet signer's solution, on testnet minimum-difficulty blocks keep it within about 6 of the real height); with two sources (`sources_short` showing), one source on a branch of its own that carries T earlier can hasten ordinary steps and one where T is later can stall the expensive ones (alerted); one lying-high server can hasten an ordinary late rung by ⌈lie/12⌉ steps for c > L, and one stale, silent, or falsely refusing server of two, a market above the highest ordinary rung and a member who does not sign live can stall one (delay, alerted); a holder with no path to the network at all sends nothing (every holder so until c + D: the claim is lost, the "all towers silent" residual of 4.6).
- **TR-8, a holder that wakes late** (a tower back from downtime, the locked watcher; rev373a M-10, rev373b R2-L1). It sends **the rung its schedule gives for the current tips, never above**: the late ladder's TR-1 rung (never the last rung before its height), the claim ladder's G-1 start (the lowest matured rung that clears **the reading of 4.1 item 3**, not the highest matured, and never one server's high reading: fix round 6, R5-M1), and never a backed or coin rung first. **A catch-up is a wake** (fix round 6): when the tip a holder runs on jumps by several blocks (its own downtime, a stalled source, a clock that was behind), it climbs one rung, or to G-1's start at the new tip if that is higher, never one rung per block of the jump. Model: p = 1,000,000 at 2 sat/vB, a watcher waking 3 blocks after the coinless top matured sends rung 8 (429 sat), not the top (999,670) or a backed rung.
- **Replacement policy.** Late rungs: v2, nSequence 0xFFFFFFFD (BIP 125 signalling; Core 28 and later run full RBF anyway). Claim rungs: v3 (TRUC); a TRUC rung has no child slot taken unless the member adds one. Penalty rungs: their BIP 68 nSequence values signal. Each rung of a ladder has the same size and spends the same input, so BIP 125 rules 3 and 4 and the cluster mempool's diagram check reduce to TR-3's increment; across the two ladders of one output (152 and 146 vB) the node applies rules 3 and 4 to each pair as it comes (TR-6).
- **So a second tower takes over at once.** If the first tower sends rung j and dies, rung j stays in mempools; the second tower is already running the same schedule and sends its next rung as its tip moves (PS-H10, PS-H16). A silent holder of the **other** ladder on the same output holds nobody off (TR-6, PS-H13 (c)).
- **What the schedules do not cover.** A holder that breaks the rule can send any rung whose lock has passed; at c ≥ L + (R − 1)k that includes the last late rung. Today only consensus bounds that, and for c > L the bound is looser than TR-1. D-presign-31 asks #374 for BIP 68 relative locks that make TR-1 a consensus rule, as CH-17 did for penalties. Late blobs go only to non-host towers (LHR-5), and the burn goes to miners, not to the host.
- **Penalties lose nothing:** every matured rung, every block, as before; no tower waits for another.

**Paid live children only: roles.** #348 6.2's rule, word for word, for P2A children and the tower's child ladder:
- the **primary** acts at once;
- the **backup** acts only after "the parent has stayed out of `CLIMB` (2) blocks it would fit in, with no adequate child seen on two servers";
- the wallet's built-in tower is primary while it is online;
- neither ever evicts a child that already gets the parent mined at its own target rate (the no-contest rule).
- A child "seen" in the mempool does not hold the backup off when the parent still stays out of blocks it would fit in.

**Budgets are separate.** Each fee-paying tower spends only its allotment (4.5).

**What the member waits for before proceeding:**
- **claims:** no release without the claim blob acknowledged, by two towers under CS 6.1 or by the first under #359. Fail-closed for the release (the alternative is the member's own L6 path).
- **penalties:** no balance above `UNPROTECTED_MAX` without a tower acknowledgement.
- **late ladders: a soft gate, not fail-closed** (#374 LHR-5, LH1-STUDY 3.1, D-lh1spec-11). The partial signature goes after a non-host tower answers `stored`, **or after `LATE_ACK_TIMEOUT_S` (30 s) with "late-host protection off" journaled and shown for that update**; with no non-host tower configured the wallet shows "late-host protection off" and goes on updating.
  - **Why it stays soft:** the member's balance b is never at stake on a late commitment, only the host's penalty; a hard gate would hold payments while towers are down, which is a refusal (D-norefuse-0).
  - **The residual:** a host that stalls the towers' acknowledgements (or towers that are slow) gets each such update signed without late protection for that commitment.
  - **What this map adds (D-presign-21):** after the timeout the wallet keeps sending the late blob until a non-host tower acknowledges it, so the window closes as soon as a tower answers; and the wallet shows the count of unprotected commitments still unrevoked, not only a per-update line.
- **A tower that finds a mismatch at trigger time** refuses, logs and alerts (TF-14). It never pays.

**All towers silent:**
- the locked watcher holds rows 12, 14 (15/16 when held) and sends them;
- **it does not hold the late ladders today** (#374 keeps late material only in the journal and the towers). So a locked device with silent towers sends no late sweep: a named residual until PSM-11 adds the late ladders to `watch.gzw` (they are member-only and pre-signed, so the watcher can carry them);
- an unlocked wallet holds every ladder in its journal and signs the late sweep live.
- Only a device that is off is exposed beyond this. That residual is stated in `presigned-safety.md` 6.

### 4.6a A natural block gap and the clock (model table G)

Every source live, no block found for g minutes, a holder that woke late in a calm market (rev373b R4-M1's two cases, PS-H30). The rung real mempools hold when the next block comes, under round 4's clock (30 minutes, one block per 5) and fix round 5's (100 minutes, then one block per 20). The share is e^(−g/10), the chance that a 10-minute interval lasts that long [A].

| Gap with no block (minutes) | Share of 10-minute intervals that long | Clock blocks added | p = 1,000,000 at 2 sat/vB, wake c + 59: round 4 | fix round 5 | p = 15,000 at 1 sat/vB, wake c + 37: round 4 | fix round 5 |
|---:|---:|---:|---|---|---|---|
| 30 | 1 in 20 | 0 | rung 14, 4,882 sat | rung 8, 429 sat | rung 12, 2,170 sat | rung 6, 191 sat |
| 45 | 1 in 90 | 0 | rung 17, 16,474 sat | rung 8, 429 sat | rung 15, 7,322 sat | rung 6, 191 sat |
| 60 | 1 in 403 | 0 | rung 20, 55,599 sat | rung 8, 429 sat | rung 17, 14,670 sat | rung 6, 191 sat |
| 99 | 1 in 19,930 | 0 | rung 27, 949,949 sat | rung 8, 429 sat | rung 17, 14,670 sat | rung 6, 191 sat |
| 100 | 1 in 22,026 | 1 | rung 28, 999,670 sat | rung 9, 643 sat | rung 17, 14,670 sat | rung 7, 286 sat |
| 120 | 1 in 162,755 | 2 | rung 28, 999,670 sat | rung 10, 965 sat | rung 17, 14,670 sat | rung 8, 429 sat |
| 140 | 1 in 1,202,604 | 3 | rung 28, 999,670 sat | rung 11, 1,447 sat | rung 17, 14,670 sat | rung 9, 643 sat |
| 180 | 1 in 65,659,969 | 5 | rung 28, 999,670 sat | rung 13, 3,255 sat | rung 17, 14,670 sat | rung 11, 1,447 sat |
| 240 | 1 in 26,489,122,130 | 8 | rung 28, 999,670 sat | rung 16, 10,983 sat | rung 17, 14,670 sat | rung 14, 4,882 sat |

### 4.6b One dishonest server, every step class (model table H)

TR-7 (c) in figures, by step class (fix round 5's table, rerun under fix round 6's rules). One counted server of the holder's sources is dishonest as named; every other source is honest. Honest baselines: the claim at p = 15,000 and 20 sat/vB confirms at c + 27; with a 2 sat/vB reading in a 30 sat/vB market (wake c + 40) at c + 47 for 4,882 sat; the first backed rung at p = 2,220 and 20 sat/vB (above its coinless top) at c + 26; the late ladder at V = 15,000 reaches its cut at c + 36 and its last rung at c + 132. With the own node or three servers every row now equals the honest one (round 5: 7,322 and 14,670 sat at +6 and +132, and the late cut at c + 30 and c + 0); with two servers the one-rung catch-up keeps the claim at 4,882 sat, and the late cut can still come early for c > L (the named residual, under `sources_short`). "Never" is the alerted delay residual of two servers and no own node.

| Sources | The one dishonest server | Claim p = 15,000 at 20 sat/vB: confirmed, fee | Same, a 2 sat/vB reading in a 30 sat/vB market, wake c + 40, the lie from c + 41 | First backed rung, p = 2,220 at 20 sat/vB | Late cut rung first sent, c > L | same, c = L | Last late rung first sent |
|---|---|---|---|---|---|---|---|
| own node + 2 servers | none (all honest) | c + 27, 3,255 sat | c + 47, 4,882 sat | c + 26 | c + 36 | c + 36 | c + 132 |
| own node + 2 servers | headers 6 high, 'accepted' to all | c + 27, 3,255 sat | c + 47, 4,882 sat | c + 26 | c + 36 | c + 36 | c + 132 |
| own node + 2 servers | headers 132 high, 'accepted' to all | c + 27, 3,255 sat | c + 47, 4,882 sat | c + 26 | c + 36 | c + 36 | c + 132 |
| own node + 2 servers | stale from c + 2 | c + 27, 3,255 sat | c + 47, 4,882 sat | c + 26 | c + 36 | c + 36 | c + 132 |
| own node + 2 servers | refuses every rung as non-final | c + 27, 3,255 sat | c + 47, 4,882 sat | c + 26 | c + 36 | c + 36 | c + 132 |
| own node + 2 servers | 'accepted' / 'in the mempool' to all | c + 27, 3,255 sat | c + 47, 4,882 sat | c + 26 | c + 36 | c + 36 | c + 132 |
| 3 servers | none (all honest) | c + 27, 3,255 sat | c + 47, 4,882 sat | c + 26 | c + 36 | c + 36 | c + 132 |
| 3 servers | headers 6 high, 'accepted' to all | c + 27, 3,255 sat | c + 47, 4,882 sat | c + 26 | c + 36 | c + 36 | c + 132 |
| 3 servers | headers 132 high, 'accepted' to all | c + 27, 3,255 sat | c + 47, 4,882 sat | c + 26 | c + 36 | c + 36 | c + 132 |
| 3 servers | stale from c + 2 | c + 27, 3,255 sat | c + 47, 4,882 sat | c + 26 | c + 36 | c + 36 | c + 132 |
| 3 servers | refuses every rung as non-final | c + 27, 3,255 sat | c + 47, 4,882 sat | c + 26 | c + 36 | c + 36 | c + 132 |
| 3 servers | 'accepted' / 'in the mempool' to all | c + 27, 3,255 sat | c + 47, 4,882 sat | c + 26 | c + 36 | c + 36 | c + 132 |
| 2 servers, no own node | none (all honest) | c + 27, 3,255 sat | c + 47, 4,882 sat | c + 26 | c + 36 | c + 36 | c + 132 |
| 2 servers, no own node | headers 6 high, 'accepted' to all | c + 27, 3,255 sat | c + 47, 4,882 sat | c + 26 | c + 30 | c + 36 | c + 132 |
| 2 servers, no own node | headers 132 high, 'accepted' to all | c + 27, 3,255 sat | c + 47, 4,882 sat | c + 26 | c + 0 | c + 36 | c + 132 |
| 2 servers, no own node | stale from c + 2 | c + 27, 3,255 sat | c + 47, 4,882 sat | never (stalls, tip_stalled) | c + 36 | c + 36 | never (stalls, tip_stalled) |
| 2 servers, no own node | refuses every rung as non-final | c + 27, 3,255 sat | c + 47, 4,882 sat | never (stalls, tip_stalled) | c + 36 | c + 36 | c + 132 |
| 2 servers, no own node | 'accepted' / 'in the mempool' to all | c + 27, 3,255 sat | c + 47, 4,882 sat | c + 26 | c + 36 | c + 36 | c + 132 |

### 4.6c Every input, one dishonest or stale source (model table I)

Fix rounds 6 and 7: the model's exhaustive search (TR-7 (c)). Each row is one way one source lies about one input or goes stale; the own node's rows (fix round 7) lie as a server's do, within what it validates itself (its headers valid on the branch it follows, its acceptance and non-final refusals right for that branch). Each cell is the worst, over nine scenarios (a spike, a climb, two calm late wakers, a claim needing its backing, a calm claim with a backing, the late ladder at c > L and at c = L, a penalty), of the difference from the honest run of the same scenario and source set: "lost without a live sign" (invariant (i) broken), "EARLY SPEND" (invariant (ii) broken: never printed), "+n steps" (the rung in real mempools n send-set steps above the honest run's), "delay ≤ n" (blocks later), and the alerts raised (`sources_short`, standing in the third column, is not repeated). The last column is the mechanical verdict: with a full source set no loss, no early spend, at most one step over and every delay alerted; with two sources, no early spend, and the rest only under `sources_short`. A dash: the lie needs an own node.

| Input | One source | Own node + 2 servers | 3 servers | 2 servers, no own node (sources_short) | Both invariants |
|---|---|---|---|---|---|
| Headers and heights | headers 1 high | nothing | nothing | +1 step | hold |
| Headers and heights | headers 6 high (testnet's most) | nothing | nothing | +1 step | hold |
| Headers and heights | headers 132 high (unchecked) | nothing | nothing | +3 steps | hold |
| Headers and heights | stale from c + 2 | nothing | nothing | lost without a live sign | hold |
| Headers and heights | silent | nothing | nothing | lost without a live sign, delay ≤ 8 | hold |
| Headers and heights | its own fork from c + 2, one block longer | nothing (tip_disagree) | nothing (tip_disagree) | lost without a live sign, +1 step (tip_disagree) | hold |
| Headers and heights | the own node 6 high (eclipsed on a testnet minimum-difficulty branch) | nothing | — | — | hold |
| Headers and heights | the own node eclipsed on a slower branch from c + 2 | nothing (node_lag, tip_disagree) | — | — | hold |
| The commitment's confirmation | reports c 40 early, unproven | nothing | nothing | nothing | hold |
| The commitment's confirmation | proves c 6 early on its own branch from c − 7 | nothing (tip_disagree) | nothing (tip_disagree) | lost without a live sign, +1 step (tip_disagree) | hold |
| The commitment's confirmation | reports c 20 late, unproven | nothing | nothing | nothing | hold |
| The commitment's confirmation | proves c 20 late on its own branch from c − 1 | nothing (tip_disagree) | nothing (tip_disagree) | lost without a live sign (tip_disagree) | hold |
| The commitment's confirmation | withholds the confirmation | nothing | nothing | nothing | hold |
| The commitment's confirmation | the own node withholds the confirmation (no index) | nothing | — | — | hold |
| The commitment's confirmation | the own node reports c 20 late, unproven | nothing | — | — | hold |
| The commitment's confirmation | the own node eclipsed on a branch from c − 1 where c is 20 late | nothing (tip_disagree) | — | — | hold |
| Peer liveness and lag | answers every other block | nothing | nothing | delay ≤ 1 | hold |
| Peer liveness and lag | the own node stuck at c + 2 (a spike's reading) | nothing (fee_disagree, node_lag) | — | — | hold |
| Peer liveness and lag | the own node down | nothing | — | — | hold |
| Mempool acceptance | 'accepted' / 'in the mempool' for every rung | nothing | nothing | nothing | hold |
| Mempool acceptance | headers 6 high and 'accepted' for every rung | nothing | nothing | +1 step | hold |
| Mempool acceptance | the own node's acceptances reach no other mempool (eclipsed) | nothing | — | — | hold |
| Refusals and their reasons | refuses every rung as non-final | nothing | nothing | lost without a live sign | hold |
| Refusals and their reasons | refuses every rung: 'a higher rung is there' | nothing | nothing | lost without a live sign | hold |
| Refusals and their reasons | refuses every rung: 'conflict' | nothing | nothing | lost without a live sign | hold |
| Refusals and their reasons | refuses every rung: 'fee too low' | nothing | nothing | lost without a live sign | hold |
| Refusals and their reasons | headers 6 high and refuses every rung as non-final (M-16) | nothing | nothing | lost without a live sign, +1 step | hold |
| Refusals and their reasons | the own node refuses every rung as non-final | nothing | — | — | hold |
| Refusals and their reasons | the own node refuses every rung: 'fee too low' (its policy) | nothing | — | — | hold |
| Fee readings | reads 1,000 sat/vB | nothing (fee_disagree) | nothing (fee_disagree) | nothing (fee_disagree) | hold |
| Fee readings | reads 0.1 sat/vB | delay ≤ 8 (fee_disagree) | delay ≤ 8 (fee_disagree) | delay ≤ 8 (fee_disagree) | hold |
| Fee readings | gives no reading | nothing | nothing | delay ≤ 8 | hold |
| Fee readings | the own node, current, reads 1,000 sat/vB (a stale estimate after a spike) | nothing (fee_disagree) | — | — | hold |
| Fee readings | the own node, current, reads 0.1 sat/vB | delay ≤ 8 (fee_disagree) | — | — | hold |
| Fee readings | the own node gives no reading | nothing | — | — | hold |
| Seen transactions | reports the top rung present | nothing | nothing | nothing | hold |
| Seen transactions | the own node reports the top rung present | nothing | — | — | hold |
| Spend status | reports the output spent | nothing | nothing | nothing | hold |
| Spend status | the own node reports the output spent | nothing | — | — | hold |
| Time (the tower's clock) | wall clock 24 hours behind | delay ≤ 1 (clock_skew, node_lag) | delay ≤ 1 (clock_skew) | delay ≤ 1 (clock_skew) | hold |
| Time (the tower's clock) | wall clock 10 hours ahead | nothing | nothing | nothing | hold |

### 4.7 What the member's phone does when awake

1. **It re-signs live above a ladder** whenever its estimate exceeds the highest unlocked rung (P1, channel.md 10.3a). It does this for penalties and claims, and it may also attach a child from the penalty's own output. **For a late sweep** (rev373b R2-L2; #374 2.7: "the wallet also sweeps live from L + 1") it sweeps live at its estimate whenever that exceeds the late ladder's **scheduled** rung (TR-1), not only the highest unlocked one, which at c ≥ L is the last rung; towers re-send their own rung, which the node refuses while the live sweep pays more (TR-6).
2. **It bids on payouts and its own tree steps** under its preset (rule (iv)), only while running. It never pre-signs raises.
3. **It sends towers what they need, in order:**
   - the revocation before the next claim blob (G-4's ordering);
   - late blobs before the partial signature (or the soft timeout), and again after it until acknowledged;
   - deletes of late blobs only after it holds the revocation secret, one at a time, never in a batch.
4. **It checks every acknowledgement and bump receipt**, and refuses a disputed debit.
5. **It logs and shows every automatic spend** from the chain: the confirmed rung, its fee and the payment (A16's fourth condition).
6. **It reads the relay policy of its servers** (PSM-3). It warns when any held transaction would not relay or replace, and, while awake, re-signs live above the ladder (item 1) at whatever the node accepts; the ladder's send set never changes.
7. **It shows the #368 level.** FEE-TIMING 4.3: the presets act as today (#344); the level moves only optional host work and what is shown, never a pre-signed ladder.
8. **It answers `tip_stalled`** (TR-7): shown on the locked screen, it asks the member to open the wallet, which signs the claim's or late sweep's next step live at its estimate.

---

## 5. Planned or not

### 5.1 Each class: where it is planned

| # | Class | Planned where | Gap |
|---|---|---|---|
| 1, 2, 5, 6 | Tree, distribution, payouts, anchor-only child | ROADMAP-1.0 B3 and B13; P-3; P-7 (B9b to B9d); SOLO-TREE | engine wiring of rule (iv) (D-solo4-1); a tower publishing payouts is TB-X1 (owner question 3); at a 1 sat/vB floor the anchor-only package does not relay (PSM-3) |
| 3 | Leaf-pair items | MT-78, saved factories only | — |
| 4, 28 | Timed-leaf versions, poisons | ROADMAP F7; REAL-PAYOUT; full scope 03; gate (b) | the old-state answer is state-blob record kind 3 (`old_state_response`, WT-7), reserved, with no build row |
| 7, 8, 9 | Commitments, HTLC second stages | B4 (built); "fee inside" in CLAIM-SAFETY 9.7 and COVER-1.0 0W.5 | — |
| 10 | Host's HTLC-timeout at D | CLAIM-SAFETY 9.7 CE-1, #354; #374 LC-2 | — |
| 12 | Penalty ladders | built, tower blobs included (SL2-B7, #327); TOWER-BUILD TB-* | the wake of D-presign-9 (b); closing a finished session (pensize option 12) has **no build row** (**PSM-8**) |
| 14, 15, 16 | Claim, backed and coin rungs | P-4 and P-5 (B0-14 to B0-17); #354, #361; #347, #359 (NR gates G1 to G5); CLAIM-SAFETY 9.7 | the A16 register rows and join screen (**PSM-1**); the tower side contradicts `watchtower.md` 3.2, 10 and 12 (**PSM-2**); the claim blob's size (**PSM-10**); TR-2's three additions to #359 G-1, G-2 and G-6 (**PSM-13**); no claim `blob_kind` number yet |
| 17 | Hooked twin | AF-9, AF-31; FT-9 off the 1.0 path | — (after 1.0) |
| 18, 19 | Cover rungs and refund | COVER-1.0 0R.7 (#369): "cover build", proposed for 1.0 | AF-1 on #371 still says not 1.0: **one of the two must change** (D-presign-18); the owner ruling (PSM-1) |
| 20 | LH-1 late ladders | #374 (spec, TENTATIVE); #360; #348 FT-1, built in P-7, decided before P-9 | rulings 3 and 4; the watcher (**PSM-11**); the send order is TR-1 (4.6), a change asked of #374 with the header, `late_blob_size` and the relative locks (**PSM-12**) |
| 21, 29 | Renewal transaction; withheld close | ROADMAP F1, LADDERING-DESIGN; `close.md` | review owed (draft 2); the withheld close is a named residual of #374 |
| 22 | Destroying timeout | AF-5 | — (after 1.0) |
| 23 | Tower P2A children | #348 FT-0 to FT-9, FT-SN; in 1.0 per D-towerfee-21 [DEVIATION] from the roadmap | per-tower allotments of a member-side total (**PSM-4**) |
| 27 | Sale steps | full scope 02, PS-12 | the "forward step" `blob_kind` number (PSM-2) |
| 30 | Host's sweep ladder | #374 LHR-9 ruling 5 | only if ruling 5 (c) |
| — | Fee monitor | FEE-TIMING 4 (#368): "fee monitor", nothing built | none for ladders: the level never changes one |
| — | Release gates | ROADMAP F12, gates (a) to (d) | no gate names relay-policy or pre-signed-size checks (**PSM-3**, **PSM-5**) |
| — | Tower build | TOWER-BUILD.md TB-*, ROADMAP B5 | the procedure of section 4 (**PSM-2**) |

**The four build-list items the owner named are not ROADMAP-1.0 rows on main.** These are "release gates, cover build, fee monitor, tower build". They map to F12 and the gates, COVER-1.0 0R.7, FEE-TIMING 4 and TOWER-BUILD as above (D-presign-11).

**Numbering.** `watchtower.md` on main has two kind namespaces: `blob_kind` in `store` (1 state, 2 backup) and record kinds inside a state blob's plaintext (2.2: 0 padding, 1 header, 2 penalty ladder, 3 `old_state_response`, reserved). "Tower kind 3" in the previous round of this map meant the record kind; #374 takes `blob_kind` 3 for late blobs. They do not collide, but the claim blob (CLAIM-SAFETY 6.6) and the forward step (PS-12) have no `blob_kind` yet: no spec or code on main or on any open branch uses `blob_kind` 4 at this round. PSM-2 names them; this note takes no number.

### 5.2 Proposed items for the gaps

| Id | What | Kind | Tag | Lane |
|---|---|---|---|---|
| **PSM-1** | Under the owner's 2026-12-22 approval (A16, D-chat-24): one register row each for the claim, backed and coin rungs, with its bound (R2), its chooser (R6, R8), its join screen (an act number in `SLICE-1.5-2-UX.md` 1.2) and its log (section 2.4). **Owner rulings still owed:** cover rungs (D-cover10-6), the late ladder (rulings 3 and 4), the hooked twin if ever default, the host's sweep ladder (ruling 5 (c)), and "the member's caps" (D-presign-24) | register, owner rulings | **1.0** | SAFE |
| **PSM-2** | `spec/watchtower.md`: one decision procedure (section 4) for every blob kind, including: independent towers on pre-signed ladders and roles only for paid children (4.6); G-1, G-2, G-4 and G-6 and CLAIM-SAFETY 6.6 as MUSTs; the late send order and the conflict rule for two ladders on one output (TR-6); **the two tips (TR-7, D-presign-34 to -37): the high tip, with its clock fallback and the step-down on a non-final refusal, for every ordinary step; the confirmed tip alone for the last late rung and backed or coin rungs, with G-2's anchor (D-presign-38); every rung to every path, the per-path step-down and "placed" only by the own node or two servers (TR-4, D-presign-39); **fix round 6: the ordinary tip (the confirmed tip with a full source set, D-presign-40), the own node never dropped, the fee reading (D-presign-41), the one-rung catch-up (D-presign-42), monotonic time and the header check's reference (D-presign-43), and TR-7 (c)'s table of every input with its two invariants**; `tip_unconfirmed` (a log) and the member-visible `tip_stalled` (only when an expensive step is due); and the setup warning below three counted sources. A rule for every blob kind, not an LH-1 matter: it replaces 4.1's tip wherever a tower computes a window or a rung**; the never-list; rebroadcast triggers. **And every sentence the procedure contradicts:** section 10's "a tower never pays a fee, holds no coins, and never adds a child" and "a tower does not publish tree, payout, commitment or HTLC transactions in 1.0.0"; section 12's "cannot claim an incoming payment" (D-claimsafe-12) and "bump by a child" (its "publish the payouts at E" is settled at #374 8b6f18d3 by A15); section 3.2's `blob_kind` table (claim blob, late blob 3 from #374, forward step). The rule TR-1 to TR-8 goes in word for word | spec | **1.0** | SAFE |
| **PSM-3** | A relay-policy guard. The chain ports read each server's minimum relay fee, incremental relay fee, dust limits and TRUC and P2A support (`getnetworkinfo`, or the server's policy endpoint), and also `mempoolminfee`; **where a server cannot say (Esplora; Electrum beyond `blockchain.relayfee`), the policy is recorded as unknown**. For each held ladder the wallet and tower test **(i)** each rung relays alone or as 1p1c, **(ii)** each rung replaces the rung below at the read incremental fee, **(iii)** each parent's package rate with the child actually available (anchor-only or funded), **(iv)** each output against the dust limit. **For pre-signed ladders the guard only alerts: it never removes a rung from the send set**, which TR-3 fixes at Core 29.1's 0.1 sat/vB for every holder (a node at the old 1 sat/vB, or an unknown one, is a relay-policy observation, never a floor: the rung is still sent, and reaches miners through peers at current defaults). Only live children are built to the read policy. R-rate parents are sent as packages. The guard raises an attention code (`presigned_unrelayable`, number taken at build) when a held transaction fails all paths | build | **1.0** | SAFE |
| **PSM-4** | A member-side `max_total` per period across every bump order, **split into per-tower allotments signed in each order**, so each tower's signer enforces its share | spec + build | **1.0** if fee-paying towers stay in 1.0 (D-towerfee-21); else **AFTER-1.0** (new AF row) | SAFE |
| **PSM-5** | A CI budget for pre-signing per update. Signatures, phone bytes and tower bytes per update for the fullest state are held exactly (as channel.md 11.2 holds 20,544,000), so any growth fails | test | **1.0** | FAST |
| **PSM-6** | One rung builder for class C (section 3.6) used by the claim, backed, coin and cover rungs, with two signer rules (member, host) and one vector set; the late ladder keeps LHR-4's builder until ruling 4 | build | **1.0** (before the second ladder lands) | SAFE |
| **PSM-7** | Templated late blobs (about 6 kB instead of 18 kB a tower per update) | build | **AFTER-1.0** (new AF row) | SAFE |
| **PSM-8** | A tower closing a finished session (pensize option 12), so storage follows the live channel, not a year of retention (375 MB per channel-year at 100 updates a day; 1.05 GB with late blobs left to expire). It needs an end-of-session signal a tower can verify: the channel output spent on chain, or a member-signed delete | build | **1.0** (owed in channel.md 10.3a; no row) | SAFE |
| **PSM-9** | The dust and anchor margin: **detection and a stated exit path in 1.0** (the guard of PSM-3 (iv) names each held transaction a dust or P2A change makes non-standard; the exit is a re-sign by renewal before E). A re-sign path for class F outside renewal is after 1.0 | spec + build | **1.0** (detection, exit path); **AFTER-1.0** (re-sign outside renewal, new AF row) | SAFE |
| **PSM-10** | The claim blob's size (3.2, D-presign-20): one `claim_blob_size` per session, the fullest ladder at `max_htlc_value_in_flight` plus 4 backed or coin rungs, padded to 1,024; CLAIM-SAFETY 6.4's "padded to `state_blob_size`" corrected. Owed by #354/#361 | spec + build | **1.0** | SAFE |
| **PSM-11** | The locked watcher carries the late ladders (`watch.gzw`), or the wallet shows the residual "locked and towers silent: no late sweep" (D-presign-26) | spec + build | **1.0** if LH-1 ships in 1.0 | SAFE |
| **PSM-12** | **Changes asked of the LH-1 spec (#374), not made here** (rev373a M-7, L-7): (i) `exit.md` 4.4b.5b case 2 ("every tower holding the late blob broadcasts its rungs at once (the earliest valid first, every rung valid)") and `watchtower.md` 2.7 ("broadcasts each rung as it becomes valid … the earliest valid rungs first") become TR-1 (D-presign-29); (ii) a **late-blob header record**, first in the plaintext as 2.2's header is in a state blob, carrying W, D and each host-offered output's h (so O per ladder), checked by the member's build (D-presign-30); (iii) `late_blob_size` pinned at 18,432 (D-presign-33); (iv) optionally, BIP 68 relative locks on every late rung so TR-1 is a consensus rule, with vector LH-7 recomputed (D-presign-31). With them, the stated precondition W, D ≥ D_late (4.1 item 4), and the header as a precondition of any session with D_late < W (rev373a L-11). These four rows (D-presign-29, -30, -31, -33) are the only LH-1 spec changes this map asks | spec | **1.0** if LH-1 ships in 1.0 | SAFE |
| **PSM-13** | **Changes asked of #359 and CLAIM-SAFETY, not made here** (D-presign-32; fix round 3: G-1 and G-2 stay as written, round 2's "TR-2 replaces G-1" is withdrawn): (i) G-1's climb is **capped by the height schedule** (the highest rung matured at the high tip, stepped down on a non-final refusal) and counts blocks of the **high tip**, while G-2's backed and coin rungs count **confirmed** blocks only, from the anchor max(the confirmed tip when the top is placed, c + 2·top), the top placed only by the own node or two servers (TR-7, fix rounds 4 and 5, D-presign-38, -39); (ii) a holder never adopts, re-sends or climbs from another holder's rung (TR-5); (iv, fix round 6) G-1's reading is the own node's while current, else the lowest of two or more servers, else none (D-presign-41), and a jump of the tip moves the climb one rung, or to G-1's start at the new tip (D-presign-42); (iii) G-6's late wake goes to the highest matured **coinless** rung, as G-2's "no backed or coin rung is ever the first rung broadcast" requires. Round 2's (ii), `late_from` and `payout_script` in the claim blob for TR-6's yield, is **withdrawn**: TR-6 no longer yields | spec | **1.0** | SAFE |

**AF rows:** PSM-7, PSM-9's second half and (conditionally) PSM-4 are proposed for `docs/AFTER-1.0.md` (#371, whose highest row is AF-74). The rows are numbered when #371's register takes them; this note takes no AF number.

---

## 6. Measurements and hostile cases owed

### 6.1 Measurements

| Id | What | Where | Tag |
|---|---|---|---|
| **PSM-M1** | Build each pre-signed class on regtest and measure its vsize against the model and the documents. Every documented vsize is still a byte count, not a measured transaction (COVER-1.0, GRIEFING-AUDIT). Classes: tree, distribution, payout, commitment, HTLC transactions, penalty rungs (297/162 bytes), claim rung (152 vB), backed rung (210 vB), twin (165 vB), late rung (146 vB), cover rung (177/220 vB), sale step, poison | regtest, Core 29.2 | 1.0 |
| **PSM-M2** | Relay under current policy. Each class alone and as 1p1c, at Core 29.2 defaults, again with `-minrelaytxfee=0.00001000 -incrementalrelayfee=0.00001000` (the old 1 sat/vB), with a raised `-dustrelayfee`, and with a small `-maxmempool` that raises `mempoolminfee` above R. Record which are refused, and each rung's replacement of the one below | regtest | 1.0 |
| **PSM-M3** | Signing time per signature (BIP 340 and MuSig2 partial) on a phone-class ARM core and on the reference desktop. This replaces the model's 0.25 ms | bench | 1.0 |
| **PSM-M4** | The rung replacement chain. Every penalty, claim and late rung replaces the one below under Core 29.2 and under 31's cluster mempool (feerate diagram); table E's refusals at the old policy | regtest | 1.0 |
| **PSM-M5** | Tower bytes per update and per day for one channel at 1, 10 and 100 updates a day, from the tower's own store, against section 3.3, with late blobs deleted and left to expire | regtest, then signet (on the signet host, not the build server) | 1.0 |
| **PSM-M6** | The v2/v3 replacement question for the hooked twin; and whether pools' public endpoints accept TRUC packages | regtest; signet | AFTER-1.0 |
| **PSM-M7** | Relay of a value-carrying OP_RETURN (row 22, D-cover10-11), with and without `-datacarrier=0` | regtest | AFTER-1.0 |

### 6.2 Hostile cases owed

The cases are given here as PS-H ids. THREAT-MODEL-2 5.2 gives them HH numbers when it takes them.

| Id | Case | Expect |
|---|---|---|
| PS-H1 | The host publishes a revoked commitment carrying a released payment; a tower holds that commitment's claim ladder | the tower sends the penalty and no claim rung (G-4) |
| PS-H2 | A member controls a regtest miner and holds cover rungs | before the rung's lock, nothing; after it, the member's gain is at most F + 330 per seat, as stated |
| PS-H3 | The tower's node runs at the old 1 sat/vB minimum relay and incremental fee | the send set is unchanged (0.1 sat/vB reference, every claim rung in it); **that node refuses claim rungs 0 to 5 and 7 over 6**, the holder's send of them fails, its climb goes on by TR-2 and the rung reaches miners through peers at current defaults; PSM-3 alerts; of the equal-fee late rungs only the lowest is sent, then the last in the final 12 blocks; penalties are unaffected; R-rate payouts go as packages with a funded child (the anchor-only package is refused); the wallet raises `presigned_unrelayable` for what has no path |
| PS-H4 | A fee-paying tower broadcasts a child above the order's cap or its allotment | the tower's signer refuses; a receipt for it is refused by the wallet |
| PS-H5 | Two towers, and the backup evicts the primary's working child | never (the no-contest rule); asserted |
| PS-H6 | The host never revokes n after the member signs n + 1, then publishes n after L | n's late blob is still held and fires |
| PS-H7 | An attacker evicts the payout child every block | re-sent every block; `under_attack` after 3; no escalation beyond the cap |
| PS-H8 | A release, then the wallet locks; the host publishes its commitment | the locked watcher sends the claim ladder on schedule without the key |
| PS-H9 | A renewal round fails after some tier-2 signatures | a later completion of the stale tier 2 is detected, and the member is shown paused (LADDERING-DESIGN 8.6) |
| **PS-H10** | **Two towers hold a claim ladder; a censoring host-miner leaves the claim out; the first tower sends rung j and goes silent; rung j stays in mempools unmined** | **the second tower was already sending the same rung j (one txid) and sends the next rung of the send set as it matures; the claim confirms before the host's timeout at c + D** |
| PS-H11 | As PS-H10 for a penalty ladder | both towers send every matured rung from the first block; no tower waits for another |
| PS-H12 | B-28: the host's commitment confirms at c ≥ E with every late rung valid; markets of 12, 60 and 400 sat/vB; V = 2,220, 15,000 and 100,000 | each holder sends table F's rung at each tip, whatever the market; the confirmed rung is the first of them that clears; **the last rung is never sent before tip c + 132 (the final 12 blocks before c + W)**: at V = 2,220 and 8 sat/vB the cut rung (1,110) waits in the mempool; at V = 15,000 and 60 sat/vB, rung 3 (7,500) waits |
| PS-H13 | A late host commitment whose host-offered output also carries a released claim: (a) one tower holds both blobs; (b) tower X holds only the claim blob and tower Y only the late blob (rev373a M-9); **(c) as (b), and Y sends one late rung and dies with the market above it: V = p = 15,000 at 60 sat/vB, Y dead at c + 40; V = p = 2,220 at 8 sat/vB, late rung 0 (1,110) stale (rev373a M-12, rev373b R2-M1)** | (a) each block the higher of the two scheduled rungs is sent; (b) X runs TR-2 and Y TR-1, each whatever it sees of the other; neither yields to, waits on or climbs on the other's rung; the mempool never holds more than the higher of the two scheduled rungs; (c) **the claim confirms before O**: at c + 33 and c + 23 in the model |
| PS-H14 | The only non-host tower stalls its `stored` answer for every update | each update goes after 30 s with "late-host protection off" journaled and shown; the wallet re-sends the late blob until acknowledged and shows the count of unprotected commitments |
| PS-H15 | A server reports nothing but `blockchain.relayfee` | the send set is unchanged (it never depends on a server); the guard records the policy as unknown and alerts; no rung is skipped |
| **PS-H16** | Two live towers on one late (and, separately, one claim) ladder, both online from c, the market above every rung below the last; both see each other's rungs in the mempool (rev373b R1-M2) | at every tip both send the same txid; at most one rung change per block, to TR-1's (TR-2's) next rung; the last late rung not before tip c + 132 |
| **PS-H17** | As PS-H16, one tower's node lagging 3 blocks, the other current; and (fix round 6, rev373a M-16) own node + 2 servers with one server 6 blocks high that refuses every rung as non-final, p = 2,220 at 20 sat/vB with a backing | the lagging tower takes the confirmed tip from two agreeing servers (TR-7), raises `node_lag` (measured against the confirmed tip) and submits **also** through its servers: the own node is never dropped as a submit path or a height source; it never climbs on another holder's rung. The M-16 case: the own node places the coinless top and the first backed rung goes at c + 26, as honest (model; round 5's drop of the own node lost p: no backed rung, coinless rung 12 held at c + 143) |
| **PS-H18** | A fee spike from 5 to 500 sat/vB at tip c + 20 of a B-28 late ladder (V = 100,000) | no rung changes at the spike; the holders move to rung 2 at tip c + 24 and on by table F |
| **PS-H19** | A holder (or the member's live wallet) sends the last late rung at tip c + 10 | the other towers do nothing about it (TR-5): no re-send of it, no climb, `rung_ahead` logged; if it is evicted they send table F's rung again |
| **PS-H20** | The locked watcher wakes 3 blocks after the coinless top matured, in a calm market (2 sat/vB), p = 1,000,000, backing present (rev373a M-10, rev373b R2-L1) | it sends the lowest matured coinless rung that clears (rung 8, 429 sat), never the top or a backed rung; a backed rung only after its own coinless top went 2 confirmed blocks unmined |
| **PS-H21** | At c ≥ L, one of three servers serves 132 forged headers (rev373b R2-M2, rev373a L-10) | the confirmed tip stays at the two agreeing servers' height, so no last late rung (V − 330) and no backed rung; the late ladder moves at most to its cut rung; claim rungs above the real matured one are refused as non-final and the holder steps down; `tip_unconfirmed`, then `tip_stalled` |
| **PS-H22** | Two servers and no own node report different headers from c + 3; a backed claim is held | the confirmed tip holds at c + 2 and `tip_disagree` is raised; the high tip follows the higher branch, so ordinary claim and late steps go on (stepping down on non-final refusals); no backed rung and no last late rung until the own node or a further server confirms; `tip_stalled` once one is due for 2 blocks or 30 minutes; the claim confirms before c + D wherever the market is below the coinless top |
| **PS-H23** | A reorganisation of B − 1 blocks moves c (rev373b R2-L2) | every schedule is recomputed from the new c and tips; a rung sent above the new schedule stays and is left alone (TR-5); claim rungs made immature are dropped by the node and re-sent by schedule; a rung is mined at most B − 1 blocks early: the last late rung sent at c + 132, then a one-block reorg, at most one block early |
| **PS-H24** | The phone is awake and sweeping a late output live at market while towers follow TR-1 (rev373b R2-L2) | the phone's sweep pays more than the scheduled rung; the towers' re-sends are refused; no tower sends above its schedule |
| **PS-H25** | **One stale server** (rev373a M-13, rev373b R3-M1): two servers, no own node; one stops serving headers at c + 2 (and, separately, c + 4) or serves its own fork from there; the market at 20 sat/vB; p = 15,000 and p = 2,220 with a backing | p = 15,000: the high tip follows the honest server, the claim climbs and confirms at c + 27, as with two honest servers (model); `tip_unconfirmed`, then `tip_stalled` within 2 blocks. p = 2,220 (20 sat/vB is above its coinless top, 12.4): the holder stays on the coinless top, sends no backed rung while the confirmed tip is stuck, and `tip_stalled` asks for a live sign; with a third server or an own node the backed rungs follow G-2 (first at c + 26, as honest). **Fix round 5, every class:** the late ladder at V = 15,000 reaches its cut at c + 36 as honest; the last late rung goes at c + 132 with an own node or three servers and stalls on the cut (alerted) with two (model table H) |
| **PS-H26** | **One lying-high server**: of two servers one reports 132 headers above the real tip, at c ≥ L; claims at p = 2,220, 15,000 and 1,000,000, a late ladder at V = 15,000 | no claim rung above the real matured rung reaches the mempool (non-final refusals step down on their path); **the first backed rung exactly as with honest servers (c + 26 at p = 2,220, 20 sat/vB), at +6 and +132, own node or not: neither triggered nor postponed (fix round 5, rev373a M-14)**; the late ladder at most at its cut rung, at most ⌈lie/12⌉ steps early for c > L and not at all for c = L; the last late rung at c + 132. **Fix round 6:** with the own node or three servers every rung goes exactly as honest (the ordinary tip is the confirmed tip; the late cut at c + 36); with two servers a jump is a wake, so at p = 15,000 with a 2 sat/vB reading in a 30 sat/vB market the claim pays 4,882 sat as honest at +6 and +132 (round 5: 7,322 and 14,670), and the late cut can still come ⌈lie/12⌉ steps early for c > L under `sources_short` (model tables H and I) |
| **PS-H27** | **Both servers down, the phone asleep**: a tower with no own node loses both servers at c + 5; blocks every 10 minutes; the servers (or a further path that serves headers: a server or a P2P peer) return at c + 40; the other tower's servers are independent | the clock starts 100 minutes after the last header and, at one block per 20 minutes, never runs ahead of 10-minute blocks; the first header back lifts the high tip to the real tip, the holder climbs to the real matured rung at once, and at 20 sat/vB, p = 15,000 the claim confirms at c + 41; no backed rung and no last late rung from the clock; `tip_stalled` to the operator and the member only once an expensive step is due; the other tower carries on throughout. On a P2P path the rungs go in ascending order (4.4, rev373a L-14). Residual: every holder without any path until c + D |
| **PS-H28** | **One server refuses every rung as non-final** (rev373a M-15 (a)): own node + 2 servers, 3 servers, and 2 servers with no own node; claim p = 15,000 at 20 sat/vB, p = 2,220 with a backing at 20 sat/vB, late ladder V = 15,000 at c > L and c = L | only that path steps down; the honest paths get every scheduled rung: the claim confirms at c + 27 as honest, the late cut at c + 36, the last late rung at c + 132 in every source set; the first backed rung at c + 26 with an own node or three servers; with two servers the top is never placed by agreement, so no backed rung and `tip_stalled` (the delay residual), never an early one (model table H) |
| **PS-H29** | **One server answers "accepted" and "in the mempool" for every rung and relays nothing** (rev373a M-15 (b), rev373b R4-M2), alone and with headers 6 and 132 blocks high; every source set; and a calm market: p = 2,220 at 8 sat/vB, below its coinless top | every rung still goes to every path every block, so the claim confirms at c + 27 as honest; no backed rung before the own node or two servers accept the coinless top (first at c + 26, never earlier); in the calm market the coinless claim confirms and no backed rung is ever sent (model) |
| **PS-H30** | **A natural block gap, every source live** (rev373b R4-M1): no block for 30, 45, 60, 99, 100, 120, 140, 180 and 240 minutes; a late waker in a calm market: p = 1,000,000 at 2 sat/vB from c + 59 (rung 8, 429 sat), p = 15,000 at 1 sat/vB from c + 37 (rung 6, 191 sat) | no rung moves in a gap under 100 minutes; beyond it at most 1 + ⌊(g − 100)/20⌋ claim steps, never above the matured rung: 643, 965 and 3,255 sat at 100, 120 and 180 minutes for p = 1,000,000 (round 4: 4,882 sat at 30 minutes, 999,670 at 2 hours); no `tip_stalled` (no expensive step is due, 4.1) (model table G) |
| **PS-H31** | **One server's high fee reading** (rev373b R5-M1): one counted server reports 1,000 sat/vB; a calm market; late wakers at p = 15,000 (1 sat/vB, from c + 37), p = 1,000,000 (2 sat/vB, from c + 59) and p = 2,220 (2 sat/vB, from c + 40); own node + 2 servers, 3 servers, and 2 servers with no own node; also a low reading (0.1 sat/vB) and none | the honest start in every source set: rung 6 (191 sat), rung 8 (429 sat); `fee_disagree` logged (round 5's highest reading: 14,670 and 187,645 sat). A low or missing reading: a later start, the claim confirmed at most 8 blocks later in the model's cases, never above the honest rung, never past G-6 (model table I) |
| **PS-H32** | **A lying-high server that also refuses every rung as non-final, next to the own node** (rev373a M-16): own node + 2 servers, one server 6 high and refusing every rung as non-final; p = 2,220 at 20 sat/vB with a backing; and the own node stuck at c + 2 or down | the own node stays a submit path and a height source; it places the top; the first backed rung at c + 26, as honest. A stuck own node: `node_lag`, the servers carry the confirmed tip, nothing changes. Own node down: the holder is on two servers (`sources_short`) (model table I) |
| **PS-H33** | **One server reports a higher rung present, or the output spent** (rev373b R5-L1): every block, from c; every source set | every rung still goes to every path, and the holder stops only on the own node's or two servers' spend: the claim confirms as honest (model; round 5's TR-5 wording, "do not send the own lower rung while it is there", never sent and lost the claim) |
| **PS-H34** | **The tower's wall clock wrong**: 24 hours behind, and 10 hours ahead; every source set; a claim needing its backing | behind: the 2-hour header check runs against max(wall clock, the confirmed tip's header time), so the servers carry the confirmed tip (the own node may stall: `node_lag`, `clock_skew`); at most one block late; the clock fallback and timers run on monotonic time. Ahead: nothing (round 5's check against the wall clock alone stalled every header: p lost, model) |
| **PS-H35** | **Paid live children, one source**: a reading of 1,000 or 0.1 sat/vB or none, and one server refusing the child for its fee; readings of 1, 5 and 40 sat/vB; own node current, stale, or none; two or three servers | the child's rate never rises above the honest one; one server's "fee" refusal rebuilds nothing (the own node's or two servers' does); never above the preset, cap and allotment (model) |
| **PS-H36** | **The commitment's confirmation from one source** (rev373a M-17, rev373b R6-M1): every source set; one source (a server, then the own node) reports c 40 early or 20 late without a proof, proves it 6 early or 20 late on a branch of its own, or withholds it; the claim at p = 15,000 (20 sat/vB), p = 2,220 with a backing, the late ladder V = 15,000 at c > L and c = L, and a penalty | the holder takes c only from a proven inclusion: with a full source set every case is the honest run (the claim at c + 27, the last late rung at c + 132, the penalty mined at c + 1); with two sources a branch of one source's own can hasten ordinary steps or stall the expensive ones, under `sources_short`. **Round 6's reading (one server's height, unproven) fails:** 20 late, the late output lost (the last rung due at c + 152, after O) and the claim held to c + 47; 40 early, V − 330 at c + 92 (model) |
| **PS-H37** | **The own node as the one wrong source** (rev373a M-18, rev373b R6-M2, R6-L1): own node + 2 servers; the own node in turn 6 high (eclipsed on a testnet minimum-difficulty branch), eclipsed on a slower branch from c + 2, stuck at c + 2, down, its acceptances reaching no other mempool, refusing every rung (non-final, or 'fee too low' by its own policy), current but reading 1,000 or 0.1 sat/vB or none, reporting the top rung present, reporting the output spent, withholding c, reporting c 20 late without a proof, or on a branch where c is 20 late; every scenario of table I | both invariants and the one-step bound hold for each (model, table I): the confirmed tip needs two agreeing sources, the reading is the lowest of two or more, the stop needs two sources, c needs a proof in a block two sources hold. **Each round-6 rule fails its case:** the own estimate alone, +11 and +15 steps for the calm late wakers; the own tip alone with its chain winning, the late output lost (slower branch) and V − 330 early (6 high); the own node's "spent" alone, the claim lost |

---

## 7. Decisions

**Where each row goes** (fix round 3, rev373a and rev373b on rows 29 to 34):
- **To #374, the LH-1 spec (PSM-12): D-presign-29, -30, -31, -33.** These four are the real LH-1 changes; none is in #374 at `14e170f9`.
- **To #359 and CLAIM-SAFETY (PSM-13): D-presign-32** (the claim schedule; not an LH-1 matter).
- **Watchtower-wide (PSM-2, `spec/watchtower.md` 4.1): D-presign-34, -35, -36, -37, -38, -39, -44, -45** (the two tips, G-2's anchor, the submit paths, the proven confirmation, the own node as one source; a rule for every blob kind, not an LH-1 matter).
- The rest are this map's own choices, for the register.

- **D-presign-11** `[UNCLEAR] The 1.0 build list the owner names — owner: "release gates, cover build, fee monitor, tower build" — position: none of these is a ROADMAP-1.0 row on main (89e2fb8c) — options: (a) map them to F12 and gates (a)-(d), COVER-1.0 0R.7 (#369), FEE-TIMING 4 (#368), TOWER-BUILD/B5; (b) wait for the list — choice (a), section 5.1 — revisit when the coordinator's list is visible.`
- **D-presign-12** `[OPTIONS] The claim-schedule family under the owner's 2026-12-22 approval (A16, D-chat-24) — position: the approval is the labelled exception to decision 3 for the member's automatic pre-signed spends that win its own claim or payout; the claim, backed and coin rungs fall under it; cover rungs (host-signed) and the late ladder (it wins the host's side) do not — options: (a) register each of claim, backed and coin as its own row with its bound, chooser, join screen and log, and keep owner rulings for cover rungs and the late ladder; (a′) the compliant form of #360: one rung only at the top plus a live payer (burns p − 330 at any market, pinnable for an away member); (b) read A16 as covering cover rungs and the late ladder too — choice (a), PSM-1 and section 2.4: (b) stretches the owner's words to host money and the host's side — revisit when the coordinator writes the register rows.`
- **D-presign-13** `[OPTIONS] The standard scheme — designer: silent on ladders beyond penalties — options: (a) three classes (F one rate + P2A; P the owner's profile; C one geometric value-capped schedule for claim, backed, coin and cover rungs, with the late ladder sharing the tower behaviour but keeping #374's LHR-4 schedule); (b) one schedule for penalties and claims too (changes an approved profile); (c) per-class schedules as today's designs have them; (d) move the late ladder onto the claim schedule (a change to #374 against D-lh1spec-3/-4) — choice (a): one rung builder with two signer rules (member and host) over one schedule, one tower behaviour, the approved penalty profile and the LH-1 spec's schedule untouched — revisit at ruling 4: (a-half) moves the late ladder to class P.`
- **D-presign-14** `[OPTIONS] How a tower steps up (fix rounds 2 and 3) — options: (a) by estimate; (b) climb on non-inclusion (round 1; two live towers ratchet within a block on each other's mempool rungs, rev373b R1-M2, and its escape clause sent the last late rung a block after the cut, rev373a M-8); (c) the top rung at once; (d) by height alone for every ladder (round 2: a late-waking claim holder sends the top, rev373a M-10); (e) late ladders by height alone (TR-1); claim ladders by #359 G-1's start and climb on confirmed non-inclusion, capped by the height schedule (TR-2); penalties every matured rung; nobody moves on another's rung (TR-5) — choice (e): no input an attacker or a spike can move takes a late rung up, a reading moves a claim rung only below its height cap (worst case round 2's, ordinary case G-1's), and a late waker burns nothing in a calm market; the late ladder's cost is that a cut rung waits in a spike until the final k blocks, which the member's W blocks alone pay for — revisit after PS-H12, PS-H16 to PS-H20 and PSM-M4, and at rulings 3 and 4.`
- **D-presign-15** `[DEVIATION] A member-side total over bump orders — #348 8.2: per-incident cap and preset per order; totals only in tower_terms — options: (a) as #348; (b) add max_total per period, counted by the wallet across towers; (c) (b) split into per-tower allotments signed in each order, enforced by each tower's signer — choice (c), PSM-4: (b) is enforced only by refusing receipts after the spend — revisit with #348's review.`
- **D-presign-16** `[UNCLEAR] How this map reads "automatic pre-signed spends as a labelled exception (A16)" — position (withdrawn in this round): the first round read A16 as act A16 of SLICE-1.5-2-UX 1.2 and said the approval asked nothing new — options: (a) that reading; (b) an exception to decision 3 for act A16 alone; (c) the owner's approval of 2026-12-22 (register row D-chat-24) is the labelled exception to decision 3 for automatic pre-signed spends, on four conditions (confirmed once at join, limited to winning the member's own claim or payout, within the member's caps, every spend logged and shown) — choice (c), as the brief now states it; (a) is withdrawn — revisit when the register row is written.`
- **D-presign-17** `[OPTIONS] What to do when relay policy changes under held transactions — options: (a) nothing (state the residual); (b) detect relay, replacement, package and dust failures, send parents as packages with the child actually available, and raise an attention code, never removing a pre-signed ladder rung (fix round 4, rev373b R3-M2: the send set stays TR-3's at 0.1 sat/vB; only live children are built to a read policy, and an unknown policy is reported as unknown, never assumed to be 1 sat/vB); (c) (b) plus live re-signing above the ladder when awake; (d) re-sign class F at a new R (needs every signer: a new factory) — choice (c) for 1.0 (PSM-3, PSM-9's detection and exit path), (d) only through renewal — revisit after PSM-M2.`
- **D-presign-18** `[UNCLEAR] Sources at moving heads — the brief names COVER-1.0 at bff58fd6; the branch is at 5953a9fa (rounds 5 and 6) — position: rows 18 and 19 rest on 0W.6 (rungs at release), unchanged word for word between the two; 0W.5's delay changed (proposed, not assumed until MP-21) and is cited at 5953a9fa; AF-1 (#371) still says B2 is not in 1.0, against COVER-1.0 0R — choice: cite 5953a9fa, flag the AF-1 conflict — revisit when #369 and #371 settle.`
- **D-presign-19** `[OPTIONS] Tower storage for busy channels (375 MB per channel-year at 100 updates a day; 1.05 GB with LH-1's late blobs left to expire) — options: (a) accept within retention; (b) close finished sessions (pensize option 12) on a verifiable end signal (the channel output spent on chain, or a member-signed delete); (c) a per-channel quota in tower_terms — choice (b) for 1.0 (PSM-8), (c) after — revisit after PSM-M5.`
- **D-presign-20** `[OPTIONS] The claim blob's size — CLAIM-SAFETY 6.4 pads it to state_blob_size (9,216), which the fullest ladder (11,050 + up to 1,720) does not fit; unpadded it leaks p — options: (a) one claim_blob_size per session (13,312 at 10,000,000 sat); (b) two state_blob_size parts per claim (18,464); (c) size buckets (leaks the bucket); (d) unpadded (leaks p) — choice (a): no leak at the least bytes that fit — revisit with #354/#361 (PSM-10).`
- **D-presign-21** `[OPTIONS] The late ladder's gate — #374 LHR-5 and D-lh1spec-11: soft, 30 s, "late-host protection off" — options: (a) soft as specified, with the residual stated; (b) hard (a refusal in effect, against D-norefuse-0); (c) (a) plus the wallet re-sending the late blob until acknowledged and showing the count of unprotected commitments still unrevoked — choice (c): b is never at stake, and (c) closes each window as soon as a tower answers — revisit with ruling 10.`
- **D-presign-22** `[OPTIONS] The late ladder's end rule (fix round 2; wording fixed in round 3, rev373a N-7) — position: the last rung only from confirmed tip max(b0 + (R − 1)k, O − k − 1), that is in the final k = 12 blocks before the host's own path opens: mined alone in k − 1 = 11 of them (c + 133 to c + 143 at signet values) and racing the host's path in block O, with no escape clause — options: (a) the final 6 blocks (G-6's number); (b) the final k = 12 blocks (LHR-4's own step: at signet's W = D = D_late it is exactly the last rung's lock time for c ≤ L, so no change there, and it leaves a margin for a lagging tower); (c) the last rung never sent by a tower (only the live wallet) — choice (b) — revisit at ruling 3 and after PS-H12.`
- **D-presign-23** `[OPTIONS] Two or more towers on pre-signed ladders — the first round used #348's primary/backup roles for every class; round 1 let a seen rung raise a tower's rung — options: (a) roles everywhere (a mempool rung holds the backup off: fail-open); (b) round 1: all act at once, a seen rung can only raise its rung (two live towers ratchet, rev373b R1-M2); (b′) all act at once, each on its own schedule capped by the confirmed tip (TR-1 to TR-8): a seen rung never moves a rung, and nobody yields to a rung it does not hold; roles only for paid live children with #348 6.2's condition word for word; (c) (b′) with a random delay to save bandwidth — choice (b′): late holders send one txid at one tip, a holder ahead sends only a later rung, claim holders differ only below the cap, and a silent tower costs no block — revisit after PS-H10, PS-H13 and PS-H16.`
- **D-presign-24** `[UNCLEAR] "Within the member's caps" for a claim ladder (A16's third condition) — options: (a) the ladder's own bounds are the caps (p − 330; X; min(coin, 4p)), shown at join; (b) a member-set claim fee cap that truncates the ladder at min(p − 330, cap), which loses the claim whenever the market passes the cap; (c) (a) by default, (b) as a setting — choice (a) for 1.0, pending the owner's wording — revisit when the register row is written.`
- **D-presign-25** `[UNCLEAR] The name A16 — the owner's decision A16 of 2026-12-22 and act A16 of SLICE-1.5-2-UX 1.2 (the host forcing a silent member out) share a label — options: (a) cite the decision as "A16 (D-chat-24)" everywhere; (b) the coordinator renames one — choice (a) here — revisit with the register.`
- **D-presign-26** `[OPTIONS] The late ladders and the locked watcher — #374 keeps late material only in the journal and the towers — options: (a) add the late ladders to watch.gzw (member-only, pre-signed; a change to #374's holders); (b) state the residual and show it — choice (a) as PSM-11, (b) until it lands — revisit with #374's next round.`
- **D-presign-27** `[OPTIONS] The relay policy a pre-signed ladder's send set is computed at (fix rounds 2 and 3; rev373a M-11) — the owner: "No 1 sat/vB floor on dated exit paths … Dated climbs start at about 0.11 sat/vB" (2026-12-10, register row 544) — options: (a) 1 sat/vB for both fees, fixed (round 2: rungs 0 to 5 and 7 of every claim never sent, the first claim rung rung 6 at 191 sat from c + 12, 11× rung 0's 17: the removed floor back, unlabelled); (b) each holder's read policy (holders on different policies would send different late rungs, against TR-4); (c) Core 29.1's 0.1 sat/vB for both fees, fixed, for every holder — choice (c): every claim rung is kept, late send sets are unchanged (equal fees at the cut still collapse), penalties lose nothing, and determinism comes from the reference being one shared constant, not from its value; the old 1 sat/vB stays only as table E's relay observation and PSM-3's alert: a node still at it refuses claim rungs 0 to 5 (and 7 over 6), that holder's send fails and the rung reaches miners through peers — revisit after PSM-M2.`
- **D-presign-28** `[OPTIONS] A late ladder and a claim ladder on one host-offered output (fix rounds 2 and 3; rev373a M-9, M-12; rev373b R2-M1) — options: (a) round 2's TR-6: a claim-only holder does nothing while a late rung of the output is seen (a stale or waiting late rung freezes the claim and the member can lose p); (a′) (a) only while the seen late rung pays at least the claim's own scheduled rung; (b) placement: a claim blob only to towers holding that commitment's late blob (can block a release); (c) claim first; (d) independent schedules on one outpoint: each holder sends only its own scheduled rung, a holder of both the one that pays more, the node keeps the higher (TR-6) — choice (d): nobody yields to or waits on a rung it does not hold, the mempool never holds more than the higher of the two scheduled rungs, no holder moves on the other's rung so they cannot ratchet, and the claim blob needs no late_from — revisit at #369's spec pass and after PS-H13 (c).`
- **D-presign-29** `[DEVIATION] The late send order against #374 (8b6f18d3) exit.md 4.4b.5b case 2 ("broadcasts its rungs at once (the earliest valid first, every rung valid)") and watchtower.md 2.7 ("broadcasts each rung as it becomes valid") — options: (a) #374 as written: at c > L every valid rung goes at once, so the last rung (V − 330) goes at once in B-28; (b) TR-1: one step every k blocks from max(L, c), the last rung only in the final k blocks — choice (b), proposed to #374 as PSM-12 (i), as D-lh1spec-20 proposes to #359; identical to #374 for c ≤ L at signet values — revisit at #374's next round.`
- **D-presign-30** `[OPTIONS] How a tower learns when the host's own path opens (rev373a M-7, L-11) — a late blob has no header (2.7), so W, D and h are unknown to it — options: (a) a late-blob header record with W, D and each host-offered output's h, checked by the member's build as 2.2's header is (asked of #374, PSM-12 (ii)); (b) no header: O = c + W from the session's terms for to_local, and O = b0 + R·k (round 2 had b0 + 1 + R·k, one block late) only where the terms give W = D = D_late and h ≤ c + D; (c) D-presign-31's locks — choice (a), with (b) the rule until #374 adds it, and the header a precondition of any session with D_late < W (at D_late = 72 the fallback would send the last rung at c + 72; model check) — revisit at #374's next round.`
- **D-presign-31** `[OPTIONS] Making TR-1 a consensus rule — #374 LHR-4's rationale rejects BIP 68 because a relative lock alone could fall after c + W; with both locks each rung is valid only from max(nLockTime, c + relative lock) — options: (a) rung j carries nSequence 1 + j·k as well as nLockTime L + j·k (the last rung's locks raised to O − k: nLockTime max(L + (R − 1)k, h − k), nSequence 1 + max((R − 1)k, W − k − 1) or with D), so any holder is held to TR-1 by the chain, as CH-17 holds penalties; (b) TR-1 as a tower rule only — choice: propose (a) to #374 (PSM-12 (iv); vector LH-7 recomputed, rung size unchanged, nSequence still signals BIP 125); (b) until then, with the residual of 4.6 named — revisit at ruling 4.`
- **D-presign-32** `[OPTIONS] The claim schedule, for #359's list (PSM-13; fix round 3, rev373a M-10, rev373b R2-L1; round 2's [DEVIATION] "TR-2 replaces G-1" withdrawn) — options: (a) round 2's TR-2, the highest matured rung for towers and the locked watcher (a watcher waking late in a calm market sends the coinless top, then a backed rung of the member's own coin); (b) #359 G-1 and G-2 as written; (c) (b) plus three additions: the climb capped by the height schedule and counted in blocks of the high tip, backed rungs in confirmed blocks (TR-7, fix round 4), no holder adopts or climbs from another's rung (TR-5), and G-6's late wake goes to the highest matured coinless rung; (d) (a) only for a holder with no fee reading — choice (c): the same worst case as (a) (the BIP 68 locks cap every holder at the matured rung), G-1's ordinary case (a calm market or a late waker burns nothing), and no backed rung first; a reading moves a claim rung only below its cap — revisit with #359's next round.`
- **D-presign-33** `[OPTIONS] late_blob_size (rev373a L-7) — #374 2.7 says "about 18 kB"; a rung is 300 bytes (vector LH-7's signed last rung, 94 non-witness + 2 + 204 witness, 146 vB), 60 records of 305 bytes plus the 54-byte point record is 18,354 — options: (a) pin 18,432 (padded to 1,024 as state_blob_size); (b) 18,354 exact; (c) leave it "about 18 kB" — choice (a), asked of #374 (PSM-12 (iii)); the model takes it as [A] — revisit when #374 pins it.`
- **D-presign-34** `[OPTIONS] The tip a tower computes windows and rungs from, a watchtower.md rule for every blob kind (PSM-2, not an LH-1 change; fix rounds 3 and 4, rev373b R2-M2, R3-M1, rev373a L-10, M-13, N-8) — options: (a) its own node; (b) round 2: the highest PoW-checked header of any one of its node and two servers (one server's forged headers send the last late rung at once at c ≥ L); (c) round 3: the confirmed tip for every step (one stale or silent server of the minimum two freezes every claim climb until c + D: the member loses p); (d) the own node's tip + 1 at most until D-presign-31's locks land; (e) two tips: the high tip (any one checked source, or the clock) for ordinary steps, the confirmed tip (own node, or two counted servers agreeing on a header; held when one source answers) for the expensive ones, D-presign-35 — choice (e): it fails toward early in the cheap direction, where consensus caps the cost, and toward holding in the expensive one, where an alert asks for a live sign; it is exit.md's counted tip (T_view) applied only where a step is irreversible; residuals: two colluding servers and no own node (hasten), one stale or falsely refusing server of two with the market above the highest ordinary rung (delay, alerted) — revisit after PS-H17, PS-H21, PS-H22 and PS-H25 to PS-H30.`
- **D-presign-35** `[OPTIONS] The asymmetric height rule (TR-7, fix round 4; rev373a M-13, rev373b R3-M1) — position: the owner's brief (2026-12-22) asks ordinary claim rungs to climb on the highest height any source reports, with a clock fallback, and only the expensive steps to need a confirmed height — options: (a) round 3's confirmed tip everywhere (fails toward loss); (b) three counted sources required for any holder of claim or late blobs (rev373a M-13 (a); a phone or locked watcher with fewer could hold no claim, a refusal in effect); (c) the seen tip for coinless claim rungs only, with a step-down on non-final refusals (rev373a M-13 (b)); (d) a wall-clock alert only (M-13 (c)); (e) (c) for every ordinary step plus the clock fallback, the confirmed tip for the last late rung and backed or coin rungs, the highest ordinary rung and tip_stalled when they cannot be confirmed, and a setup warning below three sources — choice (e): being early costs at most a rung consensus has matured (at most p − 330, or the cut ⌊V/2⌋), being late loses the payment; one liar can neither trigger an expensive step nor hold an ordinary one back — revisit after PS-H25 to PS-H27 on signet and testnet.`
- **D-presign-36** `[OPTIONS] The clock fallback's trigger and rate (TR-7; fix round 5, rev373b R4-M1, rev373a L-13; round 4's "30 minutes keeps ordinary block gaps from starting it" was false: about 5% of 10-minute intervals pass 30 minutes, and its clock then climbed one rung per 5 minutes) — options: (a) no clock (all sources silent or stale: the schedule freezes at the last header); (b) round 4: after 30 minutes with no new header, one block per 5 minutes (a late waker at p = 1,000,000 and 2 sat/vB paid 4,882 sat instead of 429 after an ordinary 30-minute gap, 999,670 after 2 hours); (c) run the clock only while no counted source answers at all (rev373b's suggestion: a stale source that answers keeps it off, and that source plus one down one freezes the heights); (d) a start no ordinary gap explains (100 minutes: past the 1-in-10,000 tail of exponential 10-minute intervals, e^−10 ≈ 1 in 22,000) and a deliberately slow rate (one block then, one more per 20 minutes, half the target), run from the highest header seen and reset only by a header that raises it — choice (d): a natural gap costs nothing below 100 minutes and at most 1 + ⌊(g − 100)/20⌋ claim steps beyond (model table G), the clock never runs ahead of 10-minute blocks, and no answering liar can hold it off; it still moves only ordinary steps — revisit after PS-H27 and PS-H30 on testnet, whose intervals are not exponential.`
- **D-presign-37** `[OPTIONS] Which class the late ladder's rungs below the last fall in (TR-1, TR-7) — position: the brief names the last late rung (V − 330) and backed rungs as the expensive steps and is silent on the late rungs below the last — options: (a) ordinary: they step on the high tip, at most to the cut ⌊V/2⌋, which is the late host's own side and, for c ≤ L, held by nLockTime; (b) expensive: they need the confirmed tip (one stale server of two freezes the late ladder at its current rung, and the member loses the late output at O when the market is above it) — choice (a): the cut is LHR-4's own bound below the last rung and a stall loses the whole output; round 3's guard against forged headers stays where it mattered, on V − 330 — revisit at rulings 3 and 4 and after PS-H26.`
- **D-presign-38** `[OPTIONS] Where G-2's count starts (no-AF: "postponed" and "postpones" name what a lying server does, nothing is deferred; fix round 5, rev373a M-14; round 4 counted 2 confirmed blocks from "the higher of the two tips" when the top was sent, so one server lying high postponed every backed rung by its lie, even with an own node: at +132 never, and the host's timeout took p) — options: (a) round 4's max(high tip, confirmed tip) at the send; (b) the confirmed tip at the send; (c) max(the confirmed tip when the top is placed, c + 2·top), placement as D-presign-39 — choice (c): both terms are facts no single server moves (the confirmed tip needs the own node or two servers; acceptance of the top proves c + 2·top is reached), so a liar neither postpones nor hastens a backed rung (model: c + 26 at every lie, own node or not); the only early case is an honest confirmed source lagging at placement, by its lag (node_lag above one block) — revisit with #359's next round (PSM-13).`
- **D-presign-39** `[OPTIONS] Submit paths and mempool answers (fix round 5, rev373a M-15, rev373b R4-M2; round 4 re-sent only what a mempool did not show, stepped down on any one refusal and started G-2 on any one acceptance, so one server could freeze a claim or start backed rungs early) — options: (a) round 4; (b) read presence and acceptance from the own node only (a holder without one, the phone and the locked watcher included, could never place a top: no backed rung ever); (c) send every scheduled rung to every path every block whatever presence says; step down only the refusing path, never below the rung matured at the confirmed tip; a rung placed only on the own node's acceptance or two counted servers'; otherwise keep climbing by height — choice (c): presence and refusals then never stop a send, and one server's acceptance never starts an expensive step; the cost is one broadcast per path per block, and with two servers and no own node a falsely refusing server stalls backed rungs (delay, alerted), as a stale one already does — revisit after PS-H28 and PS-H29.`
- **D-presign-40** `[OPTIONS] The ordinary tip, and the own node beside a disagreeing source (fix round 6, rev373a M-16, L-15, N-12) — options: (a) round 5: the high tip for every ordinary step, and an own node lagging the high tip dropped as a submit path (one server 6 high that also refuses every rung as non-final froze every backed rung, and p was lost; one lying-high server fired G-6 early); (b) the high tip, the own node never dropped (closes M-16, keeps L-15's early G-6 and up to about 6 claim steps on testnet); (c) the ordinary tip: the confirmed tip with a full source set (the own node answering, or three counted servers), the high tip only without one, under the standing alert sources_short; the own node never dropped as a path or a height source, node_lag measured against the confirmed tip, the own node's chain winning for the confirmed tip — choice (c): with a full set one lying, stale or silent source then moves no ordinary step in either direction (model table I: every rung as honest), and round 4's reason for the high tip (one stale server of two froze every claim) still decides the two-server case, where hastening and freezing cannot both be avoided — revisit: whether 1.0 requires a full set of every holder of claim or late blobs (a refusal in effect for a phone or locked watcher with fewer, D-presign-35 (b)). Revised in fix round 7 by D-presign-45.`
- **D-presign-41** `[OPTIONS] The fee reading (fix round 6, rev373b R5-M1, rev373a L-16) — position: the brief keeps a fee reading only where it is the own node's, or the lower of agreeing sources for the expensive direction — options: (a) round 5's highest server (one server's 1,000 sat/vB put a late waker on the coinless top: 14,670 sat instead of 191 at p = 15,000); (b) the median of three or more servers, the lower of two (rev373b's fix); (c) no fee reading on a pre-signed ladder at all (G-1's start at the lowest matured rung, a change to #359's G-1); (d) the own node's estimate while it is current, else the lowest of at least two counted servers, else none; the same rule for paid live children, whose rebuild needs the own node's or two servers' refusal — choice (d): one high reading moves nothing in any source set, and a low or missing one costs only time, bounded by the one-rung-a-block climb and G-6 (model: at most 8 blocks); (c) is the fallback if #359 declines (d) — revisit at #359's next round (PSM-13). Revised in fix round 7 by D-presign-46.`
- **D-presign-42** `[OPTIONS] A jump of the tip (catch-up; fix round 6) — options: (a) round 5: one rung per block of the jump (a stalled view catching up, a holder back from downtime, or one lying-high source with two servers climbed many rungs at once: 14,670 sat at +132 in the 30 sat/vB case); (b) a jump is a wake: the holder takes the higher of the next rung and G-1's start at the new tip — choice (b): it is TR-8's rule for a holder waking late, applied to every jump; a real burst of blocks seen at once delays the climb by at most the burst, which G-1's start at the new tip covers in a market its reading sees — revisit after PS-H26 and PS-H27 on testnet.`
- **D-presign-43** `[OPTIONS] Time as an input (fix round 6) — options: (a) the wall clock for the 2-hour header check, the clock fallback and the timers (one time source moving the wall clock back stalls every header, and p is lost; forward, it fires the clock fallback at once); (b) monotonic time for the clock fallback and every timer; the header check against max(wall clock, the confirmed tip's header time); clock_skew when the wall clock is below the confirmed chain's median-time-past or makes two sources' headers look future-dated — choice (b): no time source then moves a rung (model: at most one block late, alerted) — revisit at PSM-2 with the tower's platform clock.`
- **D-presign-44** `[OPTIONS] The commitment's confirmation height c (and s, and a parent's confirmation) as an input (no-AF: "later" names an eclipsed node's branch, nothing is deferred; fix round 7, rev373a M-17, rev373b R6-M1) — position: round 6 had no rule for whose report of c counts, and every schedule counts from it — options: (a) any one source's reported height (one server's unproven report 20 late lost the late output, 40 early sent V − 330 at c + 92: model); (b) the own node's report alone; (c) only a proven inclusion (a Merkle proof, or the block fetched, checked against a header the tower holds): the confirmed c in a block two counted sources hold sets the expensive steps, the step-down floor and G-2's anchor; the ordinary c is the confirmed c with a full source set and the earliest proven inclusion with two, so no ordinary step and no penalty starts late; (d) (c) with the latest proven inclusion for ordinary steps too (a branch of one source's own then delays the claim with two sources) — choice (c): a proof cannot be forged on the real chain, so one source's late, early or missing report moves nothing with a full set (PS-H36, table I), and with two sources the earliest proven c is the cheap direction, consensus-capped, while the expensive steps wait for a block two sources hold; (b) fails as soon as the own node is the wrong source (an eclipsed own node on a branch where T is later) — revisit with PSM-2's `spec/watchtower.md` text and the chain ports' proof calls.`
- **D-presign-45** `[OPTIONS] The own node beside the servers (fix round 7, rev373a M-18, rev373b R6-M2, R6-L1; revises D-presign-40's "the own node's chain wins") — position: round 6 took the own node's tip alone as confirmed, let its chain win against two servers, stopped on its "spent" alone, and never searched its lies — options: (a) round 6 as it was, stating that the own node is right about everything (an eclipsed own node on a slower branch lost the late output; one 6 high on a testnet minimum-difficulty branch sent V − 330 early; one false "spent" lost the claim: model); (b) the own node is right only about what it validates itself (its headers valid on its branch, its acceptance and non-final refusals right for that branch) and is otherwise one counted source: the confirmed tip is any two agreeing sources (the own node counting as one source, like a server), a full source set is three counted sources answering, the stop needs two sources; placement keeps the own node's acceptance alone (validity is what it checks), with G-2's anchor on the confirmed tip and the confirmed c; (c) (a) for heights and spends, (b) for fees only — choice (b): both invariants then hold with the own node as the one wrong source on every input but time (PS-H37, 15 faults); the cost is that two colluding sources now include the own node and one server (a branch needs the signet signer's solution on signet, and stays within about 6 blocks on testnet), and that the own node and one server are two sources, not a full set (`sources_short`) — revisit when PSM-2 is written, or if the owner prefers (a) with the residual stated.`
- **D-presign-46** `[OPTIONS] The fee reading with the own node (fix round 7, rev373b R6-M2, rev373a M-18; revises D-presign-41's choice (d)) — options: (a) round 6: the own node's estimate alone while current (a current own node whose estimate lags a spike sends a calm late waker 11 to 15 steps up: model); (b) the lowest current reading of the own node and the counted servers, only when at least two give one, else none; (c) remove fee readings from every decision (G-1's start at the lowest matured rung, a change to #359's G-1); (d) the own node's estimate only while a server reads within ×2 of it — choice (b): one high reading, the own node's included, moves nothing in any source set; a low or missing one costs only time (at most 8 blocks in the model, never past G-6), and the same rule builds paid live children and the relay policy they are built to; the fee reading remains in exactly three places (G-1's start, its risen-reading step, a paid live child's rate and policy), each capped (the height schedule; the preset, cap and allotment); (c) stays the fallback if #359 declines — revisit at #359's next round (PSM-13).`
---

## 8. Fix round 1: each review finding

| Finding | Where fixed |
|---|---|
| rev373a H-1; rev373b M2 (roles) | 4.6 rewritten: independent towers by height, roles for paid children only with #348 6.2's words; PS-H10, PS-H11; D-presign-23 |
| rev373b H1 (late top rung first) | 0, 4.3 (late row and the rulings line), 3.6, D-presign-14, D-presign-22; PS-H12 |
| rev373a M-1; rev373b M1 (LH-1 storage, schedule, kept) | model: complete 18,000-byte blobs in 1.0, expire variant, LHR-4 fees and vector LH-7 checked; 0, 3.1, 3.3, 3.4; 3.6 keeps LHR-4's schedule; #374 cited |
| rev373a M-2 (claim padding) | 3.2, PSM-10, D-presign-20; model column and check |
| rev373a M-3; rev373b M2 (soft gate) | 1.1 row 20, 2.3 row 20 (R4), 4.6, D-presign-21; PS-H14 |
| rev373a M-4; rev373b L2 (PSM-2 scope) | PSM-2 |
| rev373a M-5; rev373b M4 (relay) | 2.1 R7, 2.2, 3.7 (model table E), 4.1 item 8, PSM-3, PSM-9, PS-H3, PS-H15, D-presign-17, D-presign-27 |
| rev373a M-6; rev373b M5 (A16) | header, 0, 1.2, 2.1 R9, 2.3, 2.4, PSM-1, D-presign-12, -16, -24, -25 |
| rev373b M3 (missing classes) | rows 27 to 30, the 1143/26 line; 2.3, 5.1 |
| rev373a L-1 (kind 3) | 5.1 "Numbering": two namespaces, no collision; the unassigned kinds named |
| rev373a L-2; rev373b L3 (R6, R8) | 2.3 rows 14 to 16 (R6 ~), 18 (R8 ✗) |
| rev373a L-3 (precedence) | 4.3, D-presign-28, PS-H13 |
| rev373a L-4 (watcher) | rows 20 and 25, 4.6, PSM-11, D-presign-26 |
| rev373a L-5 (max_total) | 4.5, PSM-4, D-presign-15 |
| rev373b L1 (FEE-TIMING) | 0, 4.1, 4.7 |
| rev373b L4 (OP_RETURN) | rows 22 in 1.1 and 2.3 |
| rev373b L5 (row 12 status) | row 12, 5.1 |
| rev373b L6, rev373a N-2 (assumptions) | 3 (the [A] list), 3.1 notes, model comments |
| nits (rev373a N-1 to N-5, rev373b N1 to N3) | "Names" paragraph; row 6 "prebuilt"; #374 in sources; the typical-state note; the test checks the counts and "about 18 kB"; 1143/26 line |

## 9. Fix round 2: each re-check finding

| Finding | Where fixed |
|---|---|
| rev373b R1-M1 (spikes send V − 330 at once); rev373a M-8 (the escape clause) | TR-1 (4.6): by height only, no fee reading; the escape clause deleted; the last rung only in the final 12 blocks; 0, 3.6, 3.7, 4.1, 4.3, 4.3a (model table F); D-presign-14, -22; PS-H12, PS-H18; model checks for V = 2,220 at 8 sat/vB, 15,000 at 60 and 100,000 |
| rev373b R1-M2 (two live towers ratchet) | TR-4 and TR-5: the same rung for the same tip; a seen rung never moves a rung, a higher one gets nothing; 4.4 and 4.6 rewritten; D-presign-23; PS-H10, PS-H16, PS-H19 |
| rev373a M-7 (the send order is a change to #374; no header) | labelled D-presign-29 [DEVIATION]; PSM-12 (i) and (ii); D-presign-30; D-presign-31 offers the consensus form |
| rev373a M-9 (holders of different blobs outbid each other) | TR-6; 4.3's late-and-claim row; PSM-13 (ii); D-presign-28; PS-H13 (b) |
| rev373a L-6, rev373b R1-L1 (a tower behind on blocks) | 4.1 item 1; D-presign-34; PS-H17 |
| rev373a L-7 (late blob size) | verified against vector LH-7 at 8b6f18d3: 300 bytes, 146 vB; the model computes 18,354 and pads to 18,432 [A]; figures in 0, 3.1, 3.3; D-presign-33; PSM-12 (iii) |
| rev373a L-9, rev373b R1-L2 (drift against 8b6f18d3) | #374 re-cited at 8b6f18d3; row 5 and 4.3 (A15); PSM-2; the expire wording in 0 and 3.3 |
| rev373a N-6 (V − 330 cap) | `late_fees` takes LHR-4's third term; LH-7's V = 500 and 345 to 1,999 checks |
| rev373a L-8 (cover rungs in the claim blob), rev373b R1-L3 (claim blobs kept) | not fixed this round: open below |

**Open from the re-checks:** rev373a L-8 (PSM-10's size leaves out cover signatures: about 2 kB more at p = 10,000,000) and rev373b R1-L3 (claim blobs kept rather than replaced: 121.6 MB per channel-year at 100 updates a day). Neither changes the tower rule; both are size rows for PSM-10's next pass.

## 10. Fix round 3: each second re-check finding

| Finding | Where fixed |
|---|---|
| rev373a M-12, rev373b R2-M1 (a claim-only tower yields to a waiting or stale late rung; the member can lose p) | TR-6 rewritten: when two pre-signed transactions conflict (a common outpoint), and that a tower replaces only by sending its own scheduled rung; claim and late ladders are independent schedules; a holder of both sends the higher; nobody yields to or waits on a rung it does not hold; 0, 4.3 (three rows), 4.4; D-presign-28; PSM-13's `late_from` withdrawn; PS-H13 (c); model `one_output` checks (claim confirms at c + 33 and c + 23; the mempool never above the higher scheduled rung; a holder of both equals two holders) |
| rev373a M-10, rev373b R2-L1 (a late-waking watcher sends the top or a backed rung first) | TR-2: #359 G-1's start and climb, capped by the height schedule; G-2 as written; G-6's wake coinless; TR-8 (a late waker sends its schedule's rung for the current confirmed tip, never above); D-presign-14, -32 (now [OPTIONS] for #359, round 2's [DEVIATION] withdrawn); PSM-13; PS-H20; model `claim_holder` checks (never above the cap, no backed rung first, M-10's case sends rung 8 at 429 sat) |
| rev373a M-11 (the 1 sat/vB reference brings back the removed floor) | TR-3 and the send set at Core 29.1's 0.1 sat/vB; 1 sat/vB kept only as table E's relay observation and PSM-3's alert; 0, 2.2, 3.7 (table E's column, the reading), 4.1 item 8; D-presign-27 with the real cost of the old reference (rung 6, 191 sat, from c + 12); PS-H3; model check `REF_POLICY` |
| rev373b R2-M2, rev373a L-10 (one server's forged headers trigger V − 330) | TR-7, the confirmed tip (own node, or two counted servers agreeing on a header); headers must connect, pass the network's rules (signet's block solution included) and be at most 2 h ahead; one source never moves a rung; disagreement holds at the common height; 4.1 item 1; D-presign-34 (moved to PSM-2, watchtower-wide); PS-H17, PS-H21, PS-H22; model `confirmed_tip` checks |
| rev373a L-11, rev373b nit (fallback O one block late; D_late = 72) | O = c + W from the terms, or b0 + R·k only where W = D = D_late; the header a precondition of D_late < W; model default and D_late = 72 checks; D-presign-30; PSM-12 |
| rev373b R2-L3 (precondition W, D ≥ D_late; rows 32 and 34 mislabelled; #374 drift) | the precondition in 4.1 item 4 and PSM-12; section 7's "Where each row goes"; #374 re-cited at 14e170f9 (the drop rule "until done") in the sources and section 0 |
| rev373b R2-L2 (the phone's live late sweep; a reorg) | 4.7 item 1 (the live sweep above the scheduled rung); TR-6's member-spend line; TR-7's reorg line; PS-H23, PS-H24 |
| rev373a N-7, rev373b nit (the final 12 blocks are 11 alone) | 0, 4.3, 4.3a, TR-1, D-presign-22 |
| rev373a N-8 (D-presign-34 in no PSM row) | PSM-2 |
| rev373a N-9 (drift to 14e170f9) | sources and section 0 |

**Open, unchanged:** rev373a L-8 and rev373b R1-L3 (section 9).

## 13. Fix round 6: each fifth re-check finding

The brief: close the class, not the instance. Every external input is now a row of TR-7 (c), each with its rule and its worst case per direction under one dishonest or stale source; the two invariants are stated there, and the model checks every row against them by exhaustive search (table I).

| Finding | Where fixed |
|---|---|
| rev373a M-16 (one lying-high server raises `node_lag`, which drops the own node as a submit path; with false non-final refusals backed rungs freeze and p is lost) | 4.1 item 1: the own node is never dropped as a path or a height source; `node_lag` against the confirmed tip; the own node's chain wins for the confirmed tip; TR-7's ordinary tip (D-presign-40); PS-H17 rewritten, PS-H32; model `HolderInputs` (no drop), `confirmed_tip_c`, check M-16 (round 5's drop loses p; round 6: first backed rung at c + 26) |
| rev373b R5-M1 (fee readings take the highest server's: one server sends a late waker to p − 330, with an own node and on signet) | 4.1 item 3: the own node's reading while current, else the lowest of two or more servers, else none, `fee_disagree` (D-presign-41); every fee use listed (G-1's start, its risen-reading step, paid live children; no catch-up, wake, backing or G-2 decision reads one); TR-8; TR-7 (c)'s fee row; PS-H31; model `fee_reading`, check R5-M1 (round 5: 14,670 and 187,645 sat; now 191 and 429 in every source set) |
| rev373a L-15 (two hasten inputs understated: the fee reading; G-6's wake on the high tip) | the fee row of TR-7 (c); G-6 counted on the ordinary tip, which a lying-high source does not move with a full set; the catch-up rule (D-presign-42) bounds a jump to one rung with two servers |
| rev373a L-16 (the paid live child acts on one server's reading and refusal) | 4.3's payout row and 4.4: the round-6 reading, and a rebuild only on the own node's or two servers' "fee" refusal; the bound written; PS-H35; model `child_rate`, `child_rebuild` and their check |
| rev373b R5-L1 (TR-5 and 4.4 still skip a send on what is "there") | TR-5: send the scheduled rung to every path anyway, a refusal affects that path only; 4.4 "on that path"; PS-H33; model check (round 5's skip loses the claim) |
| rev373a N-12, rev373b nits (the clock's frequency "with honest sources"; "raised the high tip"; "also through its servers") | TR-7's clock: runs from the tip it raises and resets only when that tip rises, on monotonic minutes; "with honest sources"; 4.1 item 1 "also through its servers" |
| The brief: every input a row, both invariants, a mechanical check per row | TR-7 (c) rewritten by input (headers and heights, liveness and lag, mempool acceptance, refusals and their reasons, fee readings, transactions seen, the spend status, time), the invariants stated; time added as 4.1 item 9 (D-presign-43); 4.6c, model table I (23 lies × 3 source sets × 8 scenarios) with one invariant check per input and source set, and one check per round-5 rule switched back; PS-H31 to PS-H35 |

**Open, unchanged:** rev373a L-8 and rev373b R1-L3 (section 9).

## 11. Fix round 4: each third re-check finding

| Finding | Where fixed |
|---|---|
| rev373a M-13, rev373b R3-M1 (one stale or silent server of the minimum two freezes every claim climb until c + D; the member loses p) | TR-7 rewritten as two tips: the high tip (any one checked source, or the clock fallback) moves every ordinary step, with a step-down on non-final refusals; the confirmed tip (held when one source answers) gates only the last late rung and backed or coin rungs, which fall back to the highest ordinary rung with `tip_stalled`; the attacker's gain bounded in both directions (TR-7 (c)); 0, 4.1 item 1 (the setup warning below three sources), 4.3, 4.4, 4.6, TR-1, TR-2, TR-4, TR-8, 4.7 item 8; PSM-2, PSM-13; D-presign-34 to -37; PS-H21, PS-H22 rewritten, PS-H25 to PS-H27 added; model `high_tip`, `clock_tip`, `confirmed_tip(held)`, `claim_holder(view)`, `late_rung(tc)` and their checks (the M-13 case confirms at c + 27) |
| rev373b R3-M2 (PSM-3 still makes 1 sat/vB a floor) | PSM-3: the guard only alerts for pre-signed ladders and never removes a rung; an unknown policy is recorded as unknown, not assumed to be 1 sat/vB; 0, 2.2, 2.3 row 14, 4.1 item 8, 4.7 item 6, D-presign-17, PS-H15 |
| rev373a L-12 ("pays more" ignores the feerate across the two ladders) | TR-6: fee and feerate; a holder of both sends the higher feerate; model `replaces()` and a check over every claim and late rung pair at 2,220 to 1,000,000 |
| rev373b R3-L1 (backed rungs of two claims share one backing) | TR-6: they conflict by (iii); a refused backed rung falls back to the holder's coinless top |
| rev373b R3-L2 (the reorg bound) | TR-7 (d) and PS-H23: at most B − 1 blocks early; the last rung at c + 132 and a one-block reorg, one block |
| rev373a N-10 (unbalanced bold in 4.1 item 3) | 4.1 item 3 |

## 12. Fix round 5: each fourth re-check finding

| Finding | Where fixed |
|---|---|
| rev373b R4-M1 (the clock starts on ordinary 30-minute gaps with every source live; a late waker overpays up to p − 330) | TR-7's clock: starts only after 100 minutes with no header raising the high tip (the 1-in-10,000 tail of 10-minute intervals, rounded up: e^−10), then one block per 20 minutes, half the target; the bound 1 + ⌊(g − 100)/20⌋ claim steps per gap of g minutes, never above the matured rung; 0, 4.1 item 1, TR-7, TR-7 (c); D-presign-36 corrected; PS-H30; model `clock_tip`, `gap_rungs`, table G (R4-M1's figures reproduced for round 4's clock: 4,882 sat at 30 minutes; now 429 through any gap under 100 minutes) and checks |
| rev373a M-14 (G-2 counted from the higher tip: one lying-high server postpones every backed rung, even with an own node; never at +132) | TR-2 and 4.3: G-2 on the confirmed tip alone, from the anchor max(confirmed tip at placement, c + 2·top); TR-7 (b) and (c); D-presign-38; PS-H26's expectation inverted; model `claim_holder` (anchor), checks: the first backed rung at c + 26 at every lie, with an own node, three servers or two; with the own node and a server 6 high, no backed rung above the one matured at the confirmed tip is ever sent (early holder and late waker) |
| rev373a M-15, rev373b R4-M2 (one server's refusals or "accepted" / "in the mempool" answers freeze a claim or start backed rungs) | TR-4 rewritten: every rung to every path every block whatever presence says; a non-final refusal steps down only its path, never below the rung matured at the confirmed tip; "placed" only by the own node or two servers; otherwise keep climbing by height; 0, 4.1 item 2, 4.4; D-presign-39; PS-H28, PS-H29; model `Path`, `send_to_paths`, `placed`, `late_sent`, `world` and checks (calm market: no backed rung with a lying "accepted") |
| The brief: the whole rule once, one table, with a hostile case per cell | TR-7 (c): four step classes × heights (high, low) and mempool answers (false accept, false refuse), each cell bounded and with its PS-H case; model table H (18 rows: three source sets × six servers) and one check per row |
| rev373a L-13 (low fork headers hold the clock off) | the clock runs from the highest header seen and only a header that raises it resets it |
| rev373a L-14 (P2P paths give no refusals) | 4.4: such a path gets the send set's rungs in ascending order from the rung matured at the confirmed tip; PS-H27 |
| rev373b R4-L1 (`tip_stalled` on any lead) | 4.1 item 1: `tip_unconfirmed` is a log; `tip_stalled` only when an expensive step is due |
| rev373b R4-L2 (the checked-header bound) | TR-7 (c): 0 blocks on signet, about 6 on testnet, carried to each cell (≤ 6 claim steps, ⌈6/12⌉ = 1 late step for c > L, none for c ≤ L) |
| rev373a N-11, rev373b nit (TR-5 and TR-2 still said "confirmed") | TR-2 ("one step per block of its own high tip"), TR-5 (each step on its own tip) |
| rev373b nit (`late_rung` has no step-down) | `late_sent` models the per-path step-down for late rungs |

**Open, unchanged:** rev373a L-8 and rev373b R1-L3 (section 9).

## 14. Fix round 7: each sixth re-check finding

| Finding | Where fixed |
|---|---|
| rev373a M-17, rev373b R6-M1 (the commitment's confirmation height c has no rule and no row; one source's late report loses the claim or the late output, one wrong report breaks both invariants) | 4.1 item 10: only a proven inclusion (a Merkle proof or the block, against a header the tower holds) counts; the confirmed c (a block two sources hold) for the expensive steps, the floor and G-2's anchor; the ordinary c (the confirmed c with a full set, the earliest proven one with two) for ordinary steps, the trigger and penalties; TR-1, TR-2, 4.3's triggers, TR-7 (d); a row of TR-7 (c); invariant (i) names penalties; PS-H36; D-presign-44; model `HolderInputs.cview`, `claim_holder` and `late_sent` with the two c's, a penalty scenario, 8 confirmation lies, and a check that round 6's unproven reading fails (20 late: late output lost; 40 early: V − 330 at c + 92) |
| rev373a M-18, rev373b R6-M2, R6-L1 (the own node is taken as right alone: its stale-high estimate overpays 11 to 15 steps, and the model never tests its lies) | 4.1 item 1: what the own node is taken as right about (what it validates itself), and that this settles no input alone; the confirmed tip is any two agreeing sources, the own node counting as one source, like a server; a full source set is three sources; the stop needs two sources; 4.1 item 3: the lowest current reading of any two or more sources, the own node counting as one source (D-presign-45, -46); the model searches 15 own-node faults on every row but time (table I, PS-H37), and each round-6 own-node rule switched back fails its case |
| rev373a L-17 (two servers: `holds` checks only (ii)) | a model check pins the two-source column to its named residuals: a loss only for a stale, silent, forked or refusing source, more than one step over only for 132 unchecked headers; the printed check lines for that set now say "(ii) only" (rev373b nit) |
| rev373a L-18 (relay policy and `mempoolminfee` decide for live children with no row) | 4.1 items 2 and 8: a live child always goes as a 1p1c package (no `mempoolminfee` reading decides it) and is built to the lowest of two sources' policy values; stated in the fee row and the seen row of TR-7 (c) |
| rev373a N-13, rev373b nits (`depth(X)`, the median-time-past, `mempoolminfee` without rows) | `depth(X)` removed; the median-time-past in the time row (`clock_skew` only); `mempoolminfee` in the seen row; the completeness list of TR-7 (c) |
| The brief: a completeness pass over the procedure's facts | TR-7 (c)'s completeness list: every fact the procedure names (heights, confirmations, spend status, acceptance, refusals, what is seen, fees and policy, time, liveness), each mapped to a row, and the facts that come signed by the member or from the tower's own records (the blob's fields, the orders, the revocation state, the budget) |

**Open, unchanged:** rev373a L-8 and rev373b R1-L3 (section 9).
