# Pre-signing map: every pre-signed transaction, its fee handling, and the tower's procedure

Study note, 2026-12-22, job `presign`. **SAFE lane, documents only.** It changes no spec, code or test of the product. It adds one arithmetic script (`tools/presign/model.py`) and its CTest (`presign_model`). Every choice here is **PROPOSED** and labelled D-presign-11 onwards (D-presign-1 to -10 are `docs/notes/presigned-safety.md`'s, on main).

**The owner's ask (2026-12-22).** After approving automatic pre-signed spends as a labelled exception (A16): "we need to study where pre-signing is safe and appropriate, and where we can sign at different fee levels without making it a nightmare, and then the watchtower can pick based on conditions or follow its P2A instructions; do we have all that planned too? get it all taken care of."

**Built on.** These are the sources. Open branches are cited at the head commit read.
- On main (`89e2fb8c`):
  - `spec/channel.md`, `spec/exit.md`, `spec/safety-rule.md`, `spec/watchtower.md`;
  - `CLAIM-SAFETY.md` (#310) and `CLAIM-FUTURE.md` (#356);
  - `TOWER-BUILD.md`, `WATCHTOWER.md`, `THREAT-MODEL-2.md`, `EXIT-FEES.md`, `LADDERING-DESIGN.md`, `SOLO-TREE.md`, `DESIGN-2-BUILD.md`, `KICKOFF-PAYOUT.md`, `REAL-PAYOUT.md`;
  - `docs/ROADMAP-1.0.md`;
  - `docs/notes/presigned-safety.md`, the earlier note on what runs while the wallet is locked;
  - the signer: `signer/policy.c`, `signer/sweep.c`, `signer/tower.c` and the headers in `signer/include/gazpacho/`.
- Open branches:
  - `CLAIM-WAYOUT.md` (#347, `262f0219`);
  - `TOWER-FEE.md` (#348, `8cd70d5c`);
  - `NO-REFUSALS.md` (#359, `b4812289`);
  - `LH1-STUDY.md` (#360, `bc3b694c`);
  - `R-RECONCILE.md` (#363, `bd93f908`);
  - `PAYOUT-FEE-SETTING.md` (#344, `08f8ab91`);
  - `FEE-TIMING.md` (#368, `6f0a1eda`);
  - `COVER-1.0.md` (#369; asked at `bff58fd6`, read at `5953a9fa`, see D-presign-18);
  - `CLAIM-FLOOR.md` (#355);
  - `GRIEFING-AUDIT.md` (#370);
  - `HOST-ECONOMICS.md` (#367);
  - `AFTER-1.0.md` (#371, `77d5f45e`).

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

---

## 0. In one screen

### What the map finds

- **There are 26 rows in the inventory. 20 of them are pre-signed transaction classes.**
  - Six rows are not pre-signed and are listed only so nothing is missed:
    - the host's timeout leaf on the member's copy (row 11);
    - the host's penalties (row 13);
    - the cover refund, an output of the cover rungs (row 19);
    - sweeps (row 24);
    - the locked watcher's actions (row 25);
    - live children (row 26).
  - Of the 20 pre-signed classes:
    - 8 are built on main;
    - 3 are specified, or built only on an open branch (the distribution, the host's timeout at D, the claim ladder);
    - 9 are designs or ideas.
- **Three fee mechanisms cover every class:**
  - **one rate R plus a P2A anchor**: the tree, the distribution, the payouts, the commitments and the renewal transaction (owner decision 3);
  - **the penalty profile**: 10, 20, 50 and 200 sat/vB, the owner's one exception (2026-12-17);
  - **a value-capped claim schedule**: ×1.5 from 0.11 sat/vB up to the value less 330. This is the claim ladder and every ladder built on it: backed rungs, coin rungs, cover rungs and LH-1's late ladder.
  - Everything above a pre-signed rate is paid live by a child: from the member's wallet, the host's wallet, or a fee-paying tower's coin.

### Rule breakers (section 2)

Eight classes break at least one rule:
- **The claim-ladder family is several pre-signed rates with no registered exception** to owner decision 3. This covers the claim ladder, backed rungs and coin rungs (three classes). [CRITICAL] D-presign-12.
- **Cover rungs (#369)** let a member who mines take F + 330 per seat. D-cover10-6, already [CRITICAL] there.
- **The hooked twin (#347)** is pinnable once a helper stops. Its v2/v3 replacement is unverified.
- **LH-1's late ladder (#360)** needs ruling 4. Its last rung pays above the half-value cut.
- **The renewal transaction's stale tier 2** (`LADDERING-DESIGN` 8.6).
- **The destroying timeout (N)** relies on the unverified relay of a value-carrying OP_RETURN.

Two more break a rule only under a condition:
- **The kickoff payout breaks rule 1 when K ≥ 2.** It is kept for saved K = 1 leaf pairs only.
- **The tower's pre-signed child ladder (#348 (c)):** a breach of the broadcaster burns the top rung of every armed incident, capped by the operator's daily cap.

- **Policy-exposed but not breaking:** every R-rate parent relies on 1p1c package relay whenever the mempool floor is above R. The 240-sat P2A sits exactly at its dust value.

### Storage per update (section 3, `tools/presign/model.py`)

- **Today (built), each counting tower:**
  - receives and keeps **10,272 bytes per channel update**: the 9,232-byte padded state blob and the 1,040-byte backup blob;
  - that is 20,544 bytes for the required two towers.
- **The phone:**
  - signs 12 signatures and keeps about 2 kB of penalty rungs for a typical state;
  - signs 54 signatures and keeps 7.7 kB at the fullest state.
- **LH-1 (a) adds:**
  - 33 bytes of backup per update (plus 44 per host-offered payment, at most 418 bytes held);
  - about 6 kB a tower per update as templates (18 kB as complete transactions), replaced at revocation, not kept;
  - 24 more signatures in a typical state, 60 at the fullest.
- **At 1, 10 and 100 updates a day**, a tower keeps 0.31, 3.1 and 30.8 MB per channel after 30 days. After a year at 100 a day that is 375 MB.
- **A received payment adds** 4.2 to 11 kB of claim rungs per tower (13 to 34 rungs).
- **Signing time is measured nowhere in the repository.** The model assumes 0.25 ms per signature: 3 ms a typical update, 28.5 ms at the fullest with LH-1. PSM-M3 measures it.

### The tower's choice (section 4)

The tower picks by class:
- **Penalties:** every matured rung, every block.
- **Claim ladders:**
  - climb one rung on every block that leaves the claim out (#359 G-1);
  - never against a revoked commitment (G-4);
  - go to the highest consented rung in the last 6 blocks (G-6).
- **Late ladders:** the highest matured rung from L + 1.
- **Payouts and the member's own tree steps** go only through a fee-paying tower's live P2A child:
  - inside the member's signed bump order (#348 8.2): a preset, a per-incident cap and a kind;
  - inside the tower's signer caps;
  - never for the host's transactions;
  - billed only for a child mined with its parent.
- **Two towers:** primary at once, the backup after CLIMB = 2 blocks, and neither evicts a child that already gets its parent mined.
- **The #368 monitor levels** change only the live children's presets. They never change a pre-signed ladder.

### Top gaps (section 5)

1. **PSM-1 (1.0, owner):** register the claim-schedule family as labelled exceptions to decision 3, one row per class with its bound.
2. **PSM-2 (1.0, spec):** one tower decision procedure in `spec/watchtower.md` for every blob kind. Today `watchtower.md` 12 still says a tower "cannot claim", against D-claimsafe-12.
3. **PSM-3 (1.0, build):** a relay-policy guard. Read the servers' relay floor, incremental fee, TRUC and P2A support; skip unrelayable rungs; raise an attention code when a held pre-signed transaction cannot relay alone or as a 1p1c package.
4. **PSM-4 (1.0 if fee-paying towers stay in 1.0 per D-towerfee-21, otherwise AFTER-1.0):** a member-side total over all bump orders. #348's order carries only per-incident bounds.
5. **PSM-5 (1.0, measure):** a CI budget for signatures and bytes per update, as the 20.5 MB line is for state blobs.

---

## 1. Inventory

### Column key

- **Signs / when:**
  - J: at join, in the creation round;
  - U: per channel update;
  - Rel: at the release of an incoming payment;
  - Arm: when a tower arms an incident;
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
- **Status:**
  - built: code on main;
  - branch: code on an open PR;
  - specified: in a spec on main;
  - designed: in a design document;
  - idea: named only.
- **Auto act:** the act class of `docs/ux/SLICE-1.5-2-UX.md` 1.2, for a spend the app makes without a click.

### 1.1 The table

| # | Transaction | Signs / when | Holds | Pays to (fixed?) | Fee mechanism | Worst a holder can do | Status | Sources |
|---|---|---|---|---|---|---|---|---|
| 1 | **Tree transactions** (root, kickoff, leaf kickoff; design-2 solo tree) | every member and the host, MuSig2, J | Ph, LW (exit path), H; a tower keeps an encrypted factory backup only | the next tree outputs: fixed | R + P2A; v3, nSequence 1 (C8). Above R a TRUC child: anchor-only (keyless, about 1.1 to 1.34 sat/vB) or a funded one | Publish early: forces an exit at its own cost, steals nothing. Pin the anchor with about 234 sat (EXIT-FEES 2; HH-4m) | built (#320, #332); solo tree refused by the signer until its rows are in (S-A) | exit.md 3.1, 3.1a, 5.1, 5.9; safety-rule.md C8; SOLO-TREE 0 |
| 2 | **Distribution transaction** (spends the funding output at E, design 2) | as 1, J | Ph, LW (step kind 5) | one output per member's payout script: fixed | R + P2A; lock time E, nSequence 0xFFFFFFFE | None before E (lock time). After E: publish it, which is its purpose | specified; the signer holds it (`gz_sg_tree_hold`) | exit.md 3.1, 6.6 |
| 3 | **Leaf-pair state transactions** (leaf transaction, kickoff payout, spare payout; saved factories only, MT-78) | as 1, J | Ph, LW (kickoff payout, not the leaf, 6.6) | kickoff payout and spare payout to members' payout scripts | R + P2A; lock E, nSequence 1 | **K ≥ 2: a sockpuppet takes 75,639 sat** (KICKOFF-PAYOUT); safe only at K = 1 | built for saved leaf pairs (#215, #247); not for new trees | exit.md 3.1; KICKOFF-PAYOUT; ROADMAP-1.0 4.1 |
| 4 | **Timed-leaf state versions** (F7, the real 1.0's replaceable leaf) | the leaf's members and host, at each sale | Ph, H | the leaf's outputs | one pre-signed rate per version, each newer version strictly higher; decreasing nSequence 432/288/144/0 | Publish a stale version: the newer one's shorter delay beats it; old states are answered by burn or poison (tower kind 3, reserved) | designed (REAL-PAYOUT, PROPOSED) | REAL-PAYOUT; WATCHTOWER 4.2; ROADMAP F7 |
| 5 | **End-date payouts** (tree payouts and the channel payout, design 2) | as 1, J; one version per shared output, never re-signed (TM2 B-30) | Ph, LW (step kind 4, before `round_ack`); a tower holds an encrypted copy, and publishes only if the member opts in (watchtower.md 2.6, off by default) | the member's payout script (exit.md 3.4): fixed | R + P2A, lock E, nSequence 1; above R a live child under the presets (Off/Low/Normal/High, #344), or a fee-paying tower's child (#348) | None before E. After E: a pin or free hold until fees fall. **B-28: a late host replaces the payout with its commitment** (LH-1 closes it) | built (`core/tree/payout.c`); engine wiring owed (D-solo4-1) | exit.md 3.1, 3.4, 6.4a, 6.6; SOLO-TREE 0; #344; #348 |
| 6 | **Anchor-only child** (keyless, 65 bytes, 0-sat OP_RETURN output) | nobody: no signature, prebuilt at J | Ph, LW | spends the P2A only | pays the 240 sat of the anchor | None; anyone can pin it, and it is no cycling defence (exit.md 5.3) | built for tree use | exit.md 5.1, 5.2 |
| 7 | **Host's commitment** (member's co-signature) | member co-signs at U | H (complete); Ph keeps it for penalties and claims | host and member outputs, payment outputs: fixed by state | `commit_feerate` ≥ R (CN-15), host's P2A, host-paid child | Publish a revoked state (penalised by 12). Publish the current state after E to beat a payout (B-28). Park value in a never-revoked state (LH-1's hole) | built | channel.md 4.1, 6.1, CN-15; exit.md H19 |
| 8 | **Member's own commitment** and its **anchor-only child** | host signs at U; member completes at broadcast; the child is signed at U | Ph only (never in a file outside the journal, never to a tower: W2) | as 7 | `commit_feerate`, KA (member-keyed, host-funded), the child pre-signed | Nothing for a holder: only the member holds it. A stale own copy published by the member is penalised | built | channel.md 4.1, 4.4; exit.md 6.6 W2 |
| 9 | **HTLC second stages** (HTLC-success and HTLC-timeout on both copies) | the counterparty at U (SIGHASH_ALL, fixed txid, CH-24) | Ph and H, each its own | the second-stage script: fixed | fee 0 + KA, an anchor-only child signed at U. Proposed: "fee inside" 219 vB × R on the member's success, host-funded (D-claimsafe-3, D-cover10-40) | A zero-fee success confirms coinless only near 1.1 sat/vB | built (`chan_htlc.c`) | channel.md 5, CN-12, CN-13; CLAIM-SAFETY 1.3; COVER-1.0 0W.5 |
| 10 | **Host's HTLC-timeout on its own commitment** at nSequence D (CE-1) | member co-signs at U | H | host: fixed | fee 0, KA; host's live child | Wait D blocks, then outbid the member's ladder: costs it at least 2.18 × (p − 330) (COVER-1.0) | branch (#354) | CLAIM-SAFETY 1.4; #354 |
| 11 | *Host's timeout on the member's copy* (direct leaf, `1 CSV` + CLTV) | **not pre-signed**: the host's own key | — | host | live | — | built; a D-block delay is proposed, still not pre-signed (D-cover10-40) | channel.md 4.3; COVER-1.0 0W.5 |
| 12 | **Penalty ladders** (targets 0, 1, 2) | member alone at each host revocation (`gz_sg_ch_penalties`) | Ph (journal S3), LW (`watch.gzp`), T (state blobs) | the factory's payout script: fixed | **PP**: targets 0 and 2: 4 rungs, 10/20/50/200 sat/vB, BIP 68 locks; target 1: 1 rung at 10; no anchor; never more than half the swept value; none below 0.1 sat/vB | A tower can only stay silent. It cannot skip a rung, redirect, or bump | built (SL2-B6c, #306); tower blobs owed (SL2-B7) | channel.md 10.3, 10.3a, 11.2; exit.md CH-17; watchtower.md 2.2 |
| 13 | *Host's penalties against the member* (H14) | the host, live | H | host | live | — | specified at a high level | exit.md 9 H14 |
| 14 | **Claim ladder** (success rungs on the host's commitment) | member alone at Rel, journaled and sealed before the fulfil | Ph, LW, T (claim blob; at least two counting towers acknowledge first, CS 6.1; #359 relaxes this to the first) | the member's key: fixed | **CS**: 13 to 34 rungs, 152 vB, nSequence 1 + 2j, anchorless, v3; top rung p − 330 | **The host picks the moment, so it picks the burn**: up to p − 330 to miners (CS 4.3: median 1,140, p90 19,380 sat in 2024–26). A rung against a revoked commitment burns what the penalty would recover (G-4 forbids it) | designed and specified (#310); branch (#354 `chan_rungs.c`, #361) | CLAIM-SAFETY 5.1, 6.1, 6.6; NO-REFUSALS G-1..G-6 |
| 15 | **Backed rungs** (backing spends: the member's `to_remote` as a second input) | member at Rel, with the receive-chain key | Ph, LW, T (counting only, G-5) | the member: fixed | CS continued above the coinless top: at most 4 rungs, 210 vB, X = min(p, 50,000, ½ balance) (#359) | Burn up to X − 330 more. Never on a host-run tower, so a host that mines cannot push one into its own block (G-5) | designed (#347, #359) | CLAIM-WAYOUT 4; NO-REFUSALS Q10, G-2, G-5 |
| 16 | **Coin-reserve rungs** (coin-reserve children: a named wallet coin as an input) | member at Rel | Ph, LW, T (counting only) | the member: fixed | CS, 210 vB; coin part at most min(coin, 4p) (D-norefuse-28). The live CPFP child form is never counted as protection | Burn up to the coin part | designed, opt-in (D-wayout-2, D-norefuse-18) | CLAIM-WAYOUT 4; NO-REFUSALS 4 |
| 17 | **Hooked TRUC twin of the top rung** | member at Rel, beside the plain top rung | named helpers only (a fee-paying tower, the member's other wallet) | the member, plus a P2A | p − 570, 165 vB, P2A; the helper adds a 1p1c child | **Once a helper stops, an occupant can hold the claim at (p − 570)/165.** Break-even for the helper is 1.09 × (p − 330) | idea/designed; not in the default (D-wayout-3, AF-9) | CLAIM-WAYOUT 5; TOWER-FEE 1.3, 2.4; CLAIM-FUTURE 2 |
| 18 | **Cover rungs** (B2 allowance F, host-signed, at release) | **host** at Rel (0W.6), for the one host commitment carrying the payment | Ph (checks every signature), T (claim blob), journal S4 | the member, with a refund of F − a to the host when ≥ 330 | CS-like, 19 rungs at F = 20,000 (about 1.2 kB of signatures per release), SIGHASH_ALL | **A member who mines takes F + 330 per seat** (16 seats × 20,330 = 325,280 sat); "no pre-signed design removes this without a consensus change" | proposed for 1.0 (D-cover10-35); AF-1 on #371 still says not 1.0 | COVER-1.0 0W.6, 0R; CLAIM-FUTURE 3 |
| 19 | *Cover refund* | an output of each cover rung (18), not a transaction of its own; the host's timeout takes p + F | — | host | — | — | proposed | COVER-1.0 0W.6 |
| 20 | **LH-1 late ladders** (`to_local` and each host-offered payment output, late leaf `<member_late_pubkey> CHECKSIGVERIFY <L> CLTV`) | member alone at U, journaled, acknowledged by a non-host tower **before** the partial signature | Ph, T (one blob per unrevoked host commitment, at most 2 per channel); backup: 33-byte point per update | the member's payout script: fixed | rungs stepped by nLockTime: 12 at k = 12, about 146 vB, anchorless; last rung V − 330 (amendment 2) | A slow but honest host whose sweep missed L loses its side. Its own late publication only is answered | designed (#360, #348 FT-1); ruling 4 [CRITICAL] D-lh1study-15 | LH1-STUDY 3.1a, 3.1f, 4.2a; TOWER-FEE 1.4 |
| 21 | **Renewal combined close-and-fund transaction** (F1) | all, in tier 2 after tier 1 is held | H broadcasts | departing members exactly; the next factory | R + P2A, v3, nSequence 1, about 165 vB + 43 per departing member | **A stale tier 2 completed later with sockpuppet signatures pauses the member until it is Dead** (8.6) | designed, draft 2, unreviewed | LADDERING-DESIGN 5.3, 7.2, 8.6 |
| 22 | **Destroying HTLC-timeout (N)** (pays a small value to OP_RETURN) | member co-signs at U | H | OP_RETURN + KA | fee 0, KA, 332-vB package | Relay of a value-carrying OP_RETURN is [UNCLEAR] (D-cover10-11) | designed, after 1.0 (AF-5) | COVER-1.0 N |
| 23 | **Tower P2A children** (#348 option (c): a short pre-signed ladder handed to the broadcaster at arming; live children above) | the tower's policy signer, Arm | the tower's broadcaster | tower change only | the tower's own coins; capped per incident, per member, per day | **A broadcaster breach burns the top rung of every armed incident at once** (bounded by the caps) | designed (#348, FT-0..FT-9) | TOWER-FEE 3.1–3.6, 5.1 |
| 24 | *Sweeps* (host INTERIM sweep; second-stage and `to_local` sweeps; spend-backs) | **not pre-signed**: live (`gz_sg_host_sweep`; the member at its own rate) | — | the signer's own wallet | live; INTERIM fee at most 5% of the amount swept | — | built (INTERIM, refused for design 2) | exit.md 3.2, 6.8; signer/sweep.c |
| 25 | *Locked watcher actions* | sends 1, 2, 5 (from E), 6, 12, 14 (and 15/16 when held); never 7, 8 or anything needing a key | LW | as each row | as each row; no child above the anchor | — | built for INTERIM; design 2 per exit.md 6.6 | exit.md 6.6; presigned-safety.md 4.1 |
| 26 | *Live children* (own-output, wallet-coin, host-wallet) | **not pre-signed** | — | the payer | the payer's estimate, presets, caps | — | built in part | exit.md 5.3, 5.4, 6.4a |

### 1.2 The automatic acts

These rows run without a click: A9 (`payout`, rows 2, 5, 6), A10 and A11 (old state answered, row 12), A16 (the host forcing a silent member out, rows 1 and 7 on the host's side) and A17 (spare sweeps). The claim, late and cover rungs (14 to 18, 20) are acts of the same kind. They have no A-number yet, which is part of PSM-1. D-presign-16 records how this note reads the owner's "labelled exception (A16)".

### 1.3 What is signed, and when

Pre-signed transactions fall into four groups by when they are signed:
- **At join, once:** rows 1 to 6. One version each, never revoked (TM2 B-30). A channel's size cannot change unless they are re-signed (owner decision 2a).
- **At every update:** rows 7 to 10, 12, 20 and 22. These grow with use (section 3).
- **At release of an incoming payment:** rows 14 to 18. These grow with received payments.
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
- **R7, relayable under foreseeable policy.** Every rung must relay, alone or as a 1p1c package, under the relay policy of every supported node:
  - minimum relay fee and incremental relay fee (0.1 sat/vB from Core 29.1, 1 sat/vB before);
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
- **R9, one rate unless excepted.** Owner decision 3 says "No multiple pre-signed fee rates". Several rates are allowed only under a labelled, owner-approved exception. Today only penalties have one.

### 2.2 Where pre-signing is NOT appropriate

Pre-signing is the wrong tool in these cases:

- **The chooser can mine, or can choose the moment.**
  - A mining member confirming the top rung of host-paid rungs (cover rungs, row 18) breaks R6. No pre-signed shape fixes this without a consensus change (D-cover10-6).
  - A host choosing when to publish its commitment chooses the claim's burn (row 14). This breaks R8 inside the cap p − 330, and the cap is the only fix.
- **Fee-burning.** Any ladder whose top rung pays nearly the whole value burns it whenever the market sits between the second-highest and the top rung (claim: between 4L/3 and 2L, GRIEFING-AUDIT).
  - Acceptable only for the signer's own money under R2.
  - Never for shared or host money without a cap.
- **Stale pre-signed states after an update.**
  - A claim rung against a revoked commitment must give way to the penalty (G-4).
  - A late blob must survive until its commitment is revoked.
  - A tier-2 renewal must not be completable after a round fails (row 21).
  - Payouts must not be re-signed after a resize (owner 2a).
- **Relay-policy changes.**
  - **A change to the minimum relay fee:** a rise from 0.1 back to 1 sat/vB makes rungs below 1 sat/vB unrelayable. That covers claim rungs 0 to 5, and every R-rate parent at R < 1 unless sent as a 1p1c package.
  - The claim ladder already skips forward (CS 5.1). The R-rate tree and payouts depend on 1p1c package relay (Core 28 and later) whenever the mempool floor is above R.
  - **TRUC or package-relay changes:** Core 31's cluster mempool removed the CPFP carve-out and added the feerate-diagram check. Same-size rungs pass it (CS 5.1).
  - **Ephemeral-anchor rules:** Gazpacho uses 240-sat P2A anchors, not 0-value ones. So a child is never required for the parent to be standard, and that is deliberate: a 0-value anchor would void re-sent children (TOWER-FEE 3.3).
  - **Dust:** the P2A's 240 sat is exactly its dust value, so a future rise would make every pre-signed anchor non-standard. Keyed anchors of 330 sat have 0 sat of margin at the P2TR dust value.
- **Anything that would need the member's own commitment** in a file outside the journal (W2). This is why a locked wallet cannot claim through its own copy (D-presign-4).

### 2.3 Every class against the rules

Key: ✓ holds; ✗ breaks; ~ holds only conditionally (the condition is in the last column). "—" means the rule does not apply.

| # | Class | R1 | R2 | R3 | R4 | R5 | R6 | R7 | R8 | R9 | What breaks, and the bound or fix |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 1 | Tree transactions | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ~ | ✓ | ✓ | R7: a parent at R below the mempool floor relays only as a 1p1c package; the P2A sits at its dust value |
| 2 | Distribution | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ~ | ✓ | ✓ | as 1 |
| 3 | Leaf-pair kickoff payout | ~ | ✓ | ✓ | ✓ | ✓ | ✓ | ~ | ✓ | ✓ | **R1 at K ≥ 2** (sockpuppet 75,639 sat); kept for K = 1 saved factories only [MILESTONE-ONLY: replaced by the solo tree's payouts and shared leaves] |
| 4 | Timed-leaf versions | ✓ | ✓ | ✓ | ✓ | ~ | ✓ | ~ | ✓ | ~ | R5 needs the old-state answer (tower kind 3, reserved). R9: "each version a higher rate" is one rate per version, not a ladder (REAL-PAYOUT) |
| 5 | End-date payouts | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ~ | ✓ | ✓ | as 1; B-28 is a host race, not a property of the payout |
| 6 | Anchor-only child | ✓ | ✓ | ✓ | — | ✓ | ✓ | ~ | ✓ | ✓ | pinnable with about 234 sat (known; EXIT-FEES 2) |
| 7 | Host's commitment | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | — |
| 8 | Member's own commitment + child | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | — |
| 9 | HTLC second stages | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | — |
| 10 | Host's HTLC-timeout at D | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | — |
| 12 | Penalty ladders | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ (exception) | passes. The top step is 4× (50 → 200), so a spike between 50 and 200 waits for the last lock |
| 14 | Claim ladder | ✓ | ✓ | ✓ | ✓ | ~ | ✓ | ~ | **✗** | **✗** | **R9: no registered exception** (PSM-1). **R8: the host chooses the moment**, bounded by p − 330. R5 needs G-4 in the tower spec (PSM-2). R7: rungs 0 to 5 do not relay on nodes still at 1 sat/vB (they are skipped) |
| 15 | Backed rungs | ✓ | ✓ | ✓ | ✓ | ~ | ✓ | ~ | **✗** | **✗** | as 14, plus up to X more burnt. G-5 keeps them off host towers |
| 16 | Coin-reserve rungs | ✓ | ✓ | ✓ | ✓ | ~ | ✓ | ~ | **✗** | **✗** | as 15, with up to min(coin, 4p) |
| 17 | Hooked twin | ✓ | ✓ | ✓ | ✓ | ~ | ✓ | **✗** | ✓ | **✗** | **R7: pinnable** at (p − 570)/165 once a helper stops; v2/v3 replacement [U]; OD-35 asks for its own pinning analysis first |
| 18 | Cover rungs | ✓ | ✓ | ✓ | ✓ | ✓ | **✗** | ~ | ~ | **✗** | **R6: a member who mines takes F + 330 per seat** (D-cover10-6). R9 as 14 |
| 20 | LH-1 late ladders | ✓ | **✗** | ✓ | ✓ | ~ | ✓ | ✓ | ✓ | **✗** | **R2: the last rung pays V − 330**, above the half-value cut that penalties keep (D-lh1study-3). R9 needs ruling 4 (D-lh1study-15). R5: it also fires against a slow honest host |
| 21 | Renewal transaction | ✓ | ✓ | ✓ | ✓ | **✗** | ✓ | ~ | ✓ | ✓ | **R5: a stale tier 2** can be completed later (LADDERING-DESIGN 8.6; T-4, T-8) |
| 22 | Destroying timeout (N) | ✓ | ✓ | ✓ | ✓ | ✓ | ✓ | **✗** | ✓ | ✓ | **R7: a value-carrying OP_RETURN's relay is [UNCLEAR]** (D-cover10-11) |
| 23 | Tower's pre-signed child ladder | ✓ | ~ | ✓ | ✓ | ✓ | ✓ | ✓ | ~ | ✓ (tower's own) | R2/R8: a breach of the broadcaster burns the top rung of every armed incident, bounded by the daily operator cap. The money is the tower's own, so decision 3 does not reach it (TOWER-FEE 5.5) |

**The rule-breakers:** rows 3 (at K ≥ 2), 14, 15, 16, 17, 18, 20, 21, 22 and 23 (bounded). These are eight classes once the bounded 23 and the K = 1-restricted 3 are set aside. The doubled-up R9 failures (rows 14 to 18, 20) are one decision: PSM-1, D-presign-12.

---

## 3. Fee levels without a nightmare: sizes, counts, and one standard scheme

The tables below are `tools/presign/model.py`'s output, verbatim. CTest `presign_model` fails if they drift. The model's self-checks reproduce the sources to the byte:
- `state_blob_size` 9,216;
- 18,464,000 and 20,544,000 bytes per 1,000 payments;
- claim rungs 17/29/34 at 10,000/1,000,000/10,000,000 sat, and fees 17 … 127;
- LH-1's 60 signatures, about 18 kB and about 6 kB, and the 418-byte backup;
- cover rungs about 1.2 kB.

Two assumptions are marked [A] in the model:
- 0.25 ms per signature;
- a typical revoked state carries one host-offered payment.

### 3.1 Per channel update

| Case | Member signatures | Signing time | Phone bytes | Tower bytes received | Tower bytes kept |
|---|---:|---:|---:|---:|---:|
| Today (penalty ladders), typical state | 12 | 3 ms | 2,038 | 10,272 | 10,272 |
| Today, fullest state (4 + 4 pending) | 54 | 13.5 ms | 7,708 | 10,272 | 10,272 |
| + LH-1 (a), templated blobs, typical | 36 | 9 ms | 2,115 | 16,348 | 10,272 |
| + LH-1 (a), templated blobs, fullest | 114 | 28.5 ms | 7,917 | 16,348 | 10,272 |
| + LH-1 (a), complete blobs, fullest | 114 | 28.5 ms | 7,917 | 28,288 | 10,272 |

**How to read it:**
- **What a tower keeps** is the same in every case: the padded state blob plus its backup blob. The state blob is fixed at the fullest shape, so the tower learns nothing from its size.
- **LH-1's late blob** is replaced at revocation, not kept. At most two live late blobs per channel are added to a tower's standing store.
- **The 33-byte point** is LH-1's per-update addition to the member's backup. The phone column includes it, plus 44 bytes per host-offered payment.

### 3.2 Per received payment (released once)

| Payment p (sat) | Claim rungs | Claim bytes (phone, each tower) | Signing time | Top rung rate (sat/vB) |
|---:|---:|---:|---:|---:|
| 2,220 | 13 | 4,225 | 3.2 ms | 12.4 |
| 10,000 | 17 | 5,525 | 4.2 ms | 63.6 |
| 50,000 | 21 | 6,825 | 5.2 ms | 326.8 |
| 150,000 | 24 | 7,800 | 6 ms | 984.7 |
| 1,000,000 | 29 | 9,425 | 7.2 ms | 6,576.8 |
| 10,000,000 | 34 | 11,050 | 8.5 ms | 65,787.3 |
| cover rungs at F = 20,000 (host signatures, [PR 369]) | 19 | 1,216 | host side | — |

**Where the extra rungs go:**
- Backed rungs add at most 4 rungs of about 430 bytes, so 0.4 to 1.7 kB (#359).
- Coin rungs add the same.
- One live claim blob per channel at a time (C2). Claim storage on a tower is bounded by the live claims, not the history.

### 3.3 Per day, one channel, one tower

| Updates a day | Scheme | Tower bytes received a day | Tower storage after 30 days | Tower storage after a year | Phone bytes a day | Member signatures a day |
|---:|---|---:|---:|---:|---:|---:|
| 1 | today | 11,653 | 308,160 | 3,749,280 | 3,419 | 16 |
| 1 | + LH-1 (a) templated | 17,729 | 308,160 | 3,749,280 | 3,496 | 40 |
| 10 | today | 116,532 | 3,081,600 | 37,492,800 | 34,192 | 162 |
| 10 | + LH-1 (a) templated | 177,292 | 3,081,600 | 37,492,800 | 34,962 | 402 |
| 100 | today | 1,165,325 | 30,816,000 | 374,928,000 | 341,925 | 1,625 |
| 100 | + LH-1 (a) templated | 1,772,925 | 30,816,000 | 374,928,000 | 349,625 | 4,025 |

**The assumptions behind it:**
- U updates a day is U/2 payments a day; half of them are received, each with a 10,000-sat claim ladder.
- A year is `watchtower.md` 11's retention of 52,560 blocks.
- **100 updates a day is a point-of-sale channel.** At that rate a tower keeps 375 MB per channel-year. That is the strongest case for closing finished sessions early: the pensize study's option 12, already owed in channel.md 10.3a.

### 3.4 Rungs a schedule needs

| Schedule | From (sat/vB) | To (sat/vB) | Step | Rungs | Bytes a ladder | Most a forced moment overpays |
|---|---:|---:|---:|---:|---:|---|
| Penalty profile (channel.md 10.3a) | 10 | 200 | fixed | 4 | 1,188 | 4x (between 50 and 200) |
| Claim ladder (CLAIM-SAFETY 5.1), p = 1,000,000 | 0.11 | 6,576.8 | x1.5 | 29 | 9,425 | 1.5x |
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
- (a) the transaction has pre-signed descendants. Every rung has a different txid, so each descendant would need one version per rung: n² signatures for two levels. That is why the tree, the distribution and the payouts cannot be laddered: payouts spend tree outputs (the owner's 2026-12-07 note: "variants only where nothing pre-signed spends the transaction").
- (b) the transaction has no deadline, so waiting costs time, not money. Payouts after E are the example (#344).
- (c) the fee would come from someone else's money. Tree fees are host-paid; above R, "whoever has a real economic interest pays".
- (d) several parties sign it: every extra rung is an extra signing round for n members.

The P2A form costs a live payer with a coin, and it is pinnable. It is the right form exactly where a live payer exists or waiting is harmless.

**Wrong in both forms:**
- a ladder of host-funded rungs held by the member (row 18, R6);
- a P2A twin as a substitute for the ladder (row 17, R7).

### 3.6 A recommended standard scheme (D-presign-13)

**Three classes and two schedules, nothing else pre-signed:**

| Class | Members | Schedule | Rungs | Unlock |
|---|---|---|---|---|
| **F, fixed** | tree, distribution, payouts, commitments, HTLC second stages, renewal transaction, timed-leaf versions | one rate R (a lobby term) + P2A, or KA on keyed outputs | 1 | lock time or nSequence 1 |
| **P, penalty** | penalty ladders, targets 0 to 2 | the owner's profile: 10, 20, 50, 200 sat/vB, capped at half the value | 4 (target 1: 1) | ⌊k·(W−26)/3⌋ blocks |
| **C, claim** | claim ladder, backed rungs, coin rungs, cover rungs, LH-1 late ladder | **one geometric schedule** from 0.11 sat/vB to the value less 330 sat. The step is ×1.5 where locks are cheap (claim: every 2 blocks). Where the lock count is fixed (late ladder, 12 steps), the step is (top/0.11)^(1/11) | as section 3.2; late: 12 | claim: nSequence 1 + 2j; late: nLockTime L + k·i |

**Why one C schedule.**
- One rung-building routine, with its signer rule and its vectors, serves five classes.
- One tower behaviour (section 4.3) serves all of them. The tower code is the same "climb on non-inclusion".
- The overshoot bound is the same everywhere.
- The late ladder's own shape (LH-1 (a)) differs only in its lock kind.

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
  - so it costs the signer rule, the vectors, `chan_rungs.c`, and the claim blob's padding bound;
  - ×1.5 → ×2 saves about a third of the bytes (29 → about 20 rungs at 1,000,000 sat) and raises the overshoot to 2×.
- **Adding a fourth class** reopens section 2 for it.

---

## 4. The tower's choice: a decision procedure

This consolidates rules that today live in six places, and adds what none of them says:
- `watchtower.md` 4 and 10;
- CLAIM-SAFETY 6.6;
- NO-REFUSALS G-1 to G-6;
- TOWER-FEE 3.2, 5.1 and 6.2;
- FEE-TIMING 4;
- COVER-1.0 D-cover10-28.

PSM-2 puts it into `spec/watchtower.md`.

### 4.1 Inputs, read every block

1. **The chain:** tip, each watched outpoint's spender and its depth, and the median-time-past.
2. **The mempool**, from at least two non-host servers or an own node:
   - is the parent there, is each sent rung or child there, is there a conflicting spend;
   - `mempoolminfee`;
   - and, once the chain ports read it, `depth(X)`.
3. **Fee readings:** `next_block`, `L6`, `L72`, and the **#368 level** L0 to L4. Each reading takes the higher of the servers, so a lagging or low server never holds a level down.
4. **Time to deadline**, per incident:
   - penalties: `penalty_send_by` = c + W − B − A − M;
   - claims: the commitment's confirmation + D/2 (top matured) and + D (the host's timeout valid);
   - late ladders: L and E + W;
   - payouts: none.
5. **Rungs unlocked:** for each held ladder, the highest rung whose lock (nSequence or nLockTime) is met at the next block.
6. **Own budget** (fee-paying towers only):
   - the incident's cap left;
   - the member's or pool's allowance left;
   - the daily operator cap left, counting each armed incident's highest broadcast fee as spent;
   - the float.
7. **The member's orders:** each bump order's kind, preset, per-incident cap, role and `retain_until` (#348 8.2). The proposed member-side total is in 4.5.
8. **Relay policy** (PSM-3): each server's minimum relay fee, incremental relay fee, and TRUC and P2A support. These are read at start and once a day.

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
| Penalty (P) | a revoked host commitment, or its HTLC transaction, confirmed; rung 0 MAY go as a package once seen in the mempool (watchtower.md 4) | **every matured rung, lowest first, every block** (10.3a order). The chain keeps the highest valid one | by lock only; no estimate is used | the output spent by any rung, B deep |
| Claim (C) | the host's current or unrevoked commitment confirmed with the payment output on it, and the seal opened | **G-1:** start at the lowest matured rung that clears the estimate and `mempoolminfee` | **one rung after every block that leaves it out, whatever the estimate**. G-6: in the last 6 blocks before D, the highest rung the consent allows. G-2: backed rungs only after the coinless top has been unmined 2 blocks | the output spent, B deep. **If the commitment is revoked: stop, and send the penalty instead (G-4)** |
| Late (C, nLockTime) | the host's commitment confirmed and its `to_local` or offered output unspent at L + 1 | the highest rung whose lock time has passed | by lock time | the output spent, B deep |
| Payout or tree step, fee-paying tower | a bump order of kind payout or tree step, at E + 1 or at the member's order | the parent with the anchor-only child if the market is ≤ about 1.3 sat/vB. Otherwise the parent and a P2A child at min(market, preset ceiling), as a `submitpackage` 1p1c when the parent is below `mempoolminfee` | the preset's wait (Low 6, Normal 3, High 2 blocks stuck). At the cap: hold at the cap less the incremental fee | the parent confirmed; a conflicting spend B deep; `retain_until` passed; the cap spent |
| Payout, keyless tower (2.6 opt-in) | E + 1 | the payout and its anchor-only child | none | as above |

### 4.4 Rebroadcast and eviction

- **Every block, re-send every held transaction that is not in the mempool.**
- **Also re-send at once** on any drop of `mempoolminfee` and on any conflicting spend (D-cover10-28, TB-L4).
- **A rung or child that a node refuses:**
  - skip forward to the next matured rung for ladders;
  - re-build at the incremental fee above for live children.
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
- its own signer caps (per incident, per member, per day, the float).

Its child pays only to tower change.

**What #348 leaves out, and this note adds (D-presign-15):**
1. **A member-side total** (`max_total` over every order in a period). Today only the tower's own `tower_terms` ceilings bound the total. A member using two fee-paying towers cannot cap the sum. **PSM-4.**
2. **Which transactions:** the order names one parent, and the tower refuses any parent that is not of the order's kind and txid (#348 7.2's trigger-time checks). This needs nothing more.
3. **The repayment output:** none in the default. The member pays through its allowance and the bump receipt (#348 8.3):
   - billed only for a child confirmed **in the same block** as its parent;
   - at most the latest logged child's fee, less the 240-sat anchor;
   - with a coin proof.
   - The member-signed template with a repayment output is D-towerfee-9, later (AF-33).

### 4.6 Two towers, failing closed

- **Roles.**
  - The primary acts at once.
  - The backup acts after CLIMB = 2 blocks without the primary's transaction in the mempool or chain.
  - The wallet's built-in tower is primary while it is online.
  - Neither ever evicts a child that already gets the parent mined (the no-contest rule, #348 6.2).
- **Budgets are separate.** A member's `max_total` (PSM-4) counts both.
- **Fail closed. The member does not proceed** without a counting tower's acknowledgement for each of these:
  - **claims:** no release without the claim blob acknowledged, by two towers under CS 6.1 or by the first under #359;
  - **late ladders:** no partial signature before a non-host tower acknowledges; with none configured, the wallet shows "late-host protection off";
  - **penalties:** no balance above `UNPROTECTED_MAX` without a tower acknowledgement.
- **A tower that finds a mismatch at trigger time** refuses, logs and alerts (TF-14). It never pays.
- **Both towers silent:** the locked watcher and the wallet still hold every ladder (rows 12, 14 and 20 are on the phone). Only a device that is off is exposed. That residual is stated in `presigned-safety.md` 6.

### 4.7 What the member's phone does when awake

1. **It re-signs live above a ladder** whenever its estimate exceeds the highest unlocked rung (P1, channel.md 10.3a). It does this for penalties, claims and late sweeps, and it may also attach a child from the penalty's own output.
2. **It bids on payouts and its own tree steps** under its preset (rule (iv)), only while running. It never pre-signs raises.
3. **It sends towers what they need, in order:**
   - the revocation before the next claim blob (G-4's ordering);
   - late blobs before the partial signature;
   - deletes of late blobs only after it holds the revocation secret.
4. **It checks every acknowledgement and bump receipt**, and refuses a disputed debit.
5. **It reads the relay policy of its servers** (PSM-3). It warns when any held transaction would not relay, and re-signs live at the new floor if a rule changes.
6. **It shows the #368 level.** The level changes presets and host schedules, never the pre-signed ladders.

---

## 5. Planned or not

### 5.1 Each class: where it is planned

| # | Class | Planned where | Gap |
|---|---|---|---|
| 1, 2, 5, 6 | Tree, distribution, payouts, anchor-only child | ROADMAP-1.0 B3 and B13; P-3; P-7 (B9b to B9d); SOLO-TREE | engine wiring of rule (iv) (D-solo4-1); a tower publishing payouts is TB-X1 (owner question 3) |
| 3 | Leaf-pair items | MT-78, saved factories only | — |
| 4 | Timed-leaf versions | ROADMAP F7; REAL-PAYOUT; gate (b) | the old-state answer (tower kind 3) is reserved, with no build row |
| 7, 8, 9 | Commitments, HTLC second stages | B4 (built); "fee inside" in CLAIM-SAFETY 9.7 and COVER-1.0 0W.5 | — |
| 10 | Host's HTLC-timeout at D | CLAIM-SAFETY 9.7 CE-1, #354 | — |
| 12 | Penalty ladders | built; tower blobs SL2-B7 (B5, P-5); TOWER-BUILD TB-* | the wake of D-presign-9 (b); closing a finished session (pensize option 12) has **no build row** (**PSM-8**) |
| 14 | Claim ladder | P-4 and P-5 (B0-14 to B0-17); #354, #361; CLAIM-SAFETY 9.7 | **no decision-3 exception (PSM-1)**; the tower side contradicts `watchtower.md` 12 (**PSM-2**) |
| 15, 16 | Backed and coin rungs | #347, #359 (NR gates G1 to G5) | under PSM-1 |
| 17 | Hooked twin | AF-9, AF-31; FT-9 off the 1.0 path | — (after 1.0) |
| 18, 19 | Cover rungs and refund | COVER-1.0 0R.7 (#369): "cover build", proposed for 1.0 | AF-1 on #371 still says not 1.0: **one of the two must change** (D-presign-18) |
| 20 | LH-1 late ladders | #360; #348 FT-1, built in P-7, decided before P-9 | ruling 4 (D-lh1study-15) |
| 21 | Renewal transaction | ROADMAP F1, LADDERING-DESIGN | review owed (draft 2) |
| 22 | Destroying timeout | AF-5 | — (after 1.0) |
| 23 | Tower P2A children | #348 FT-0 to FT-9, FT-SN; in 1.0 per D-towerfee-21 [DEVIATION] from the roadmap | a member-side total (**PSM-4**) |
| — | Fee monitor | FEE-TIMING 4 (#368): "fee monitor", nothing built | it drives presets only. Nothing here needs it to change a ladder |
| — | Release gates | ROADMAP F12, gates (a) to (d) | no gate names relay-policy or pre-signed-size checks (**PSM-3**, **PSM-5**) |
| — | Tower build | TOWER-BUILD.md TB-*, ROADMAP B5 | the procedure of section 4 (**PSM-2**) |

**The four build-list items the owner named are not ROADMAP-1.0 rows on main.** These are "release gates, cover build, fee monitor, tower build". They map to F12 and the gates, COVER-1.0 0R.7, FEE-TIMING 4 and TOWER-BUILD as above (D-presign-11).

### 5.2 Proposed items for the gaps

| Id | What | Kind | Tag | Lane |
|---|---|---|---|---|
| **PSM-1** | The owner registers the claim-schedule family (claim ladder, backed rungs, coin rungs, cover rungs; and the late ladder under ruling 4) as **labelled exceptions to decision 3**, one register row each with its bound (R2) and its chooser (R6, R8). Each gets an act number in `SLICE-1.5-2-UX.md` 1.2 | owner ruling, register | **1.0** | SAFE |
| **PSM-2** | `spec/watchtower.md`: one decision procedure (section 4) for every blob kind, including: G-1, G-2, G-4 and G-6 as MUSTs; the never-list; two-tower roles; rebroadcast triggers; and the end of the "cannot claim" sentence of section 12 (D-claimsafe-12) | spec | **1.0** | SAFE |
| **PSM-3** | A relay-policy guard. The chain ports read each server's minimum relay fee, incremental relay fee, and TRUC and P2A support (`getnetworkinfo`, or the server's policy endpoint), and also `mempoolminfee`. The wallet and tower then skip rungs that cannot relay, send R-rate parents as packages, and raise an attention code (`presigned_unrelayable`, number taken at build) when a held transaction cannot relay alone or as 1p1c | build | **1.0** | SAFE |
| **PSM-4** | A member-side `max_total` per period across every bump order and tower, signed with the orders, counted by the wallet | spec + build | **1.0** if fee-paying towers stay in 1.0 (D-towerfee-21); else **AFTER-1.0** (new AF row) | SAFE |
| **PSM-5** | A CI budget for pre-signing per update. Signatures, phone bytes and tower bytes per update for the fullest state are held exactly (as channel.md 11.2 holds 20,544,000), so any growth fails | test | **1.0** | FAST |
| **PSM-6** | One rung builder for class C (section 3.6) used by the claim, backed, coin, cover and late ladders, with one signer rule and one vector set | build | **1.0** (before the second ladder lands) | SAFE |
| **PSM-7** | Templated late blobs (6 kB instead of 18 kB a tower per update) | build | **AFTER-1.0** (new AF row) | SAFE |
| **PSM-8** | A tower closing a finished session (pensize option 12), so storage follows the live channel, not a year of retention (375 MB per channel-year at 100 updates a day) | build | **1.0** (owed in channel.md 10.3a; no row) | SAFE |
| **PSM-9** | The dust and anchor margin: a plan for a P2A dust or minimum-relay change. Which held transactions become non-standard, and the re-sign path (only by a new factory for class F) | spec | **AFTER-1.0** (new AF row) | SAFE |

**AF rows:** PSM-7, PSM-9 and (conditionally) PSM-4 are proposed for `docs/AFTER-1.0.md` (#371, whose highest row is AF-74). The rows are numbered when #371's register takes them; this note takes no AF number.

---

## 6. Measurements and hostile cases owed

### 6.1 Measurements

| Id | What | Where | Tag |
|---|---|---|---|
| **PSM-M1** | Build each pre-signed class on regtest and measure its vsize against the model and the documents. Every documented vsize is still a byte count, not a measured transaction (COVER-1.0, GRIEFING-AUDIT). Classes: tree, distribution, payout, commitment, HTLC transactions, penalty rungs (297/162 bytes), claim rung (152 vB), backed rung (210 vB), twin (165 vB), late rung (146 vB), cover rung (177/220 vB) | regtest, Core 29.2 | 1.0 |
| **PSM-M2** | Relay under current policy. Each class alone and as 1p1c, at Core 29.2 defaults, again with `-minrelaytxfee=0.00001000 -incrementalrelayfee=0.00001000` (the old 1 sat/vB), and with a small `-maxmempool` that raises `mempoolminfee` above R. Record which are refused | regtest | 1.0 |
| **PSM-M3** | Signing time per signature (BIP 340 and MuSig2 partial) on a phone-class ARM core and on the reference desktop. This replaces the model's 0.25 ms | bench | 1.0 |
| **PSM-M4** | The rung replacement chain. Every penalty and claim rung replaces the one below under Core 29.2 and under 31's cluster mempool (feerate diagram) | regtest | 1.0 |
| **PSM-M5** | Tower bytes per update and per day for one channel at 1, 10 and 100 updates a day, from the tower's own store, against section 3.3 | regtest, then signet (on the signet host, not the build server) | 1.0 |
| **PSM-M6** | The v2/v3 replacement question for the hooked twin; and whether pools' public endpoints accept TRUC packages | regtest; signet | AFTER-1.0 |
| **PSM-M7** | Relay of a value-carrying OP_RETURN (row 22, D-cover10-11) | regtest | AFTER-1.0 |

### 6.2 Hostile cases owed

The cases are given here as PS-H ids. THREAT-MODEL-2 5.2 gives them HH numbers when it takes them.

| Id | Case | Expect |
|---|---|---|
| PS-H1 | The host publishes a revoked commitment carrying a released payment; a tower holds that commitment's claim ladder | the tower sends the penalty and no claim rung (G-4) |
| PS-H2 | A member controls a regtest miner and holds cover rungs | before the rung's lock, nothing; after it, the member's gain is at most F + 330 per seat, as stated |
| PS-H3 | The tower's node runs at the old 1 sat/vB floor | claim rungs 0 to 5 are skipped; penalties are unaffected; R-rate payouts go as packages; the wallet raises `presigned_unrelayable` |
| PS-H4 | A fee-paying tower broadcasts a child above the order's cap | the tower's signer refuses; a receipt for it is refused by the wallet |
| PS-H5 | Two towers, and the backup evicts the primary's working child | never (the no-contest rule); asserted |
| PS-H6 | The host never revokes n after the member signs n + 1, then publishes n after L | n's late blob is still held and fires |
| PS-H7 | An attacker evicts the payout child every block | re-sent every block; `under_attack` after 3; no escalation beyond the cap |
| PS-H8 | A release, then the wallet locks; the host publishes its commitment | the locked watcher sends the claim ladder on schedule without the key |
| PS-H9 | A renewal round fails after some tier-2 signatures | a later completion of the stale tier 2 is detected, and the member is shown paused (LADDERING-DESIGN 8.6) |

---

## 7. Decisions

- **D-presign-11** `[UNCLEAR] The 1.0 build list the owner names — owner: "release gates, cover build, fee monitor, tower build" — position: none of these is a ROADMAP-1.0 row on main (89e2fb8c) — options: (a) map them to F12 and gates (a)-(d), COVER-1.0 0R.7 (#369), FEE-TIMING 4 (#368), TOWER-BUILD/B5; (b) wait for the list — choice (a), section 5.1 — revisit when the coordinator's list is visible.`
- **D-presign-12** `[CRITICAL] The claim-schedule family is several pre-signed rates with no registered exception — owner: decision 3 "No multiple pre-signed fee rates"; the 2026-12-17 exception is "penalties only … everything else keeps one pre-signed rate" — position: the claim ladder (#310, merged as a design; #354 code), backed rungs, coin rungs, cover rungs (and the late ladder, D-lh1study-15) are each a ladder — options: (a) register each as a labelled exception with its bound; (b) one rung only at the top (burns p − 330 in every claim); (c) a P2A twin and a live payer only (pinnable; fails for the away coinless member) — choice (a), PSM-1 — revisit at the owner's ruling.`
- **D-presign-13** `[OPTIONS] The standard scheme — designer: silent on ladders beyond penalties — options: (a) three classes and two schedules (F one rate + P2A; P the owner's profile; C one geometric value-capped schedule for every member claim ladder); (b) one schedule for penalties and claims too (changes an approved profile); (c) per-class schedules as today's designs have them — choice (a): one rung builder, one tower behaviour, the approved penalty profile untouched — revisit if the late ladder takes (a-half) under ruling 4, which moves it to class P.`
- **D-presign-14** `[OPTIONS] How a tower steps up — options: (a) by estimate; (b) climb on non-inclusion (#359 G-1) for claims, every matured rung each block for penalties, the highest matured for late ladders; (c) the top rung at once — choice (b): an estimate is the attacker's to move, and (c) is the burn — revisit after PSM-M4.`
- **D-presign-15** `[DEVIATION] A member-side total over bump orders — #348 8.2: per-incident cap and preset per order; totals only in tower_terms — options: (a) as #348; (b) add max_total per period, signed with the orders and counted by the wallet across towers — choice (b), PSM-4 — revisit with #348's review.`
- **D-presign-16** `[UNCLEAR] "Automatic pre-signed spends as a labelled exception (A16)" — position: A16 in SLICE-1.5-2-UX.md 1.2 is the host forcing a silent member out, a class-S act; no owner record names A16 as an exception — options: (a) read it as: every automatic pre-signed spend is a class-S act with its own label, listed per row (1.2 here); (b) read it as an exception to decision 3 for A16 alone — choice (a), which asks nothing new of A16 and puts the claim family's acts under PSM-1 — revisit with the owner's wording.`
- **D-presign-17** `[OPTIONS] What to do when relay policy changes under held transactions — options: (a) nothing (state the residual); (b) detect, skip unrelayable rungs, send parents as packages and raise an attention code; (c) (b) plus live re-signing when awake; (d) re-sign class F at a new R (needs every signer: a new factory) — choice (c) for 1.0 (PSM-3), (d) only through renewal — revisit after PSM-M2.`
- **D-presign-18** `[UNCLEAR] Sources at moving heads — the brief names COVER-1.0 at bff58fd6; the branch is at 5953a9fa (rounds 5 and 6) — position: rows 18 and 19 rest on 0W.6 (rungs at release), unchanged word for word between the two; 0W.5's delay changed (proposed, not assumed until MP-21) and is cited at 5953a9fa; AF-1 (#371) still says B2 is not in 1.0, against COVER-1.0 0R — choice: cite 5953a9fa, flag the AF-1 conflict — revisit when #369 and #371 settle.`
- **D-presign-19** `[OPTIONS] Tower storage for busy channels (375 MB per channel-year at 100 updates a day) — options: (a) accept within retention; (b) close finished sessions (pensize option 12); (c) a per-channel quota in tower_terms — choice (b) for 1.0 (PSM-8), (c) after — revisit after PSM-M5.`
