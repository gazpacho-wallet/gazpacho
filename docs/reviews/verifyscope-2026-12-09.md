# verifyscope: an independent check of the full-scope feature list

**Review `verifyscope`, 2026-12-09** (US Eastern evening; 2026-12-10 UTC). Every item of the full-scope feature list and gaps G1 to G21 were checked against four questions: is it correct, is it valuable, is it trustless, and is it on target (the SuperScalar designer's design). The review was read-only: the reviewer committed, pushed and posted nothing, and did not read the full-scope job's own work.

**This published copy** (2026-12-10) carries the review as written, with three edits: one gap item that concerns the repository's commit metadata, not the design, is left out; references to the coordinator's notes outside the repository are named in words instead of by file; and the section "Where each finding is recorded" is added at the end. Line numbers cite `main` at `9814e522` and the branches named, and may have moved since.

**Superseded (owner, 2026-12-09 and 2026-12-17):** there is no 1.1; 1.0 is the whole SuperScalar and today's build is its first milestone (`docs/SLICES.md`). Mentions of 1.1 or 1.1.0 below are history.

**What I read.**
- **The designer's posts, first-hand** (raw markdown fetched this session): Delving 1143/1, 1143/16, 1143/26, every other ZmnSCPxj reply in 1143 (3, 5, 7, 9, 11, 12, 13, 15, 19, 21, 22, 25, 27, 29, 31, 34), 1242/1, 1242/2, and topic 2705 (post 1 is upstream's implementation report; post 2 is the designer's two-line reply).
- **Our sources.** `main` at `9814e522`: `docs/DESIGN.md`, `docs/LIFECYCLE.md`, `docs/design-2026-12/*`, `spec/exit.md`, `specs/02-paths.md`, `docs/notes/big-factory.md`, `spec/discovery.md`, `docs/HOST-NODES.md`. On branches: `spec/close.md` (`coop-close-spec`, #210), `core/exit/exit_force.h` (`d2-g2h2`, #205), and `core/tower/*` (`tower-code`, `tower-code-2`).
- **Records outside the repository.** The coordinator's notes (the owner's decisions, the decision register, the corrections list), the trust audit report, and CI runs read with `gh`. "Register row N" below means a row of the coordinator's decision register.

**Marks.**
- [S]: the designer's own words, cited as post:line in the raw file.
- [V]: checked in our code or specs, as file:line.
- [I]: my inference.
- Gradings are High, Medium, Low or Nit. Where two readings are possible I took the stricter.

---

## Summary table

| # | Gap id | Item | Correct? | Valuable? | Trustless? | On target? | Verdict |
|---|---|---|---|---|---|---|---|
| 1a | G3 | Early leave: pay out over Lightning and walk away | Yes | Yes (zero cost to the member) | Yes | Yes | KEEP |
| 1b | G3 | Early leave: verify, then key handover | Mostly; the "release" wording blends two designer options | High for the host | Only if payment is final first | Yes (the designer's main exit) | NEEDS OWNER DECISION (1.1, with laddering) |
| 1c | G3 | Early leave: a departing output at the next rotation | Yes (ours, not the designer's) | Medium | Yes | Compatible | KEEP |
| 2 | G9 | Liquidity sales (K>1, K=1, pseudo-Spilman advances, spare, old states, poison, the 14 paths) | Paths: yes. Framing of "the poison" as the sale's protection: no | High (the designer's core value) | **No as written**: the stock's host CSV path (PA-PS4) | Yes for K>1; K=1 sales no | CHANGE (H1) |
| 3 | — | Timed Decker-Wattenhofer levels | Yes | Medium; costly | Needs the poison and fee care | Yes, if at most one layer | CHANGE (one layer at most, only with K>1) |
| 4 | G10, G2 | Rotation and laddering; reuse of the close round | Yes | Very high | Yes | Yes, with deviations | KEEP (with changes to windows and waking) |
| 5 | G8 | Lift the 23-member cap toward 127 | 127 is superscalar.win's figure, not the designer's | Medium | Unchanged | Yes | KEEP, staged (64 first) |
| 6 | G11 | Pay the wider Lightning network through the host's node | Yes | Essential | Host can censor, cannot steal | Yes | KEEP |
| 7 | G12 | Discovery | Spec far beyond the designer's need | Low for 1.0 | Censor or track only | Over-built | CHANGE (direct + Nostr; defer the overlay) |
| 8 | G13 | Waking phones through the host (LSPS5-style) | Yes | High on phones, nil on desktop | Privacy cost; safety must not depend on it | **Platform mismatch** | NEEDS OWNER DECISION |
| 9 | G4 | Host notices; the notice before forcing (lead 144) | Yes (ours) | Medium (UX) | A host courtesy, unenforceable; harmless | Compatible | KEEP |
| 10 | G15 | Covenant-ready interfaces (CTV/APO) | Nothing specified; the designer expects no covenants | Low | n/a | Off target | DROP for 1.0 |
| 11 | G14 | Release requirements (design 2, audit, owner timing, supply chain) | Yes | Required | n/a | Yes | KEEP; add the watch-interval disclosure |
| 12 | — | Current build: advanceless tree, K=1 | Yes, with stale wording | A safe milestone | Yes | **Partly**: the designer's "lousy" first version | KEEP as a milestone; do not call it full SuperScalar |
| 13 | G5 | The inversion (design 2, members paid at E) | Yes | Very high | Yes, except the leaf-kickoff output (M2) | Yes, one deviation | CHANGE (M2) |
| 14 | G1, G6 | The cooperative close (spec/close.md) | Yes; deviation documented | High for the host | Yes (pause lever only) | A justified deviation | KEEP |
| 15 | — | No key handover in the first build | Rationale at exit.md:219 is wrong | Costs the host a lot | Yes | Departs from the designer's primary exit | KEEP for 1.0; fix the rationale (M1); revisit with laddering |
| 16 | G20 | Fees at 0.1 sat/vB; P2A paid by whoever has an interest | Yes for test networks | Yes | Coinless member can be stalled (M2) | Partly (the designer wanted endogenous fees, 1143/13) | KEEP on signet; CHANGE for mainnet (R floor) |
| G2 | G2 | Close and rotation share one signing design | Yes | Yes | Yes | Yes | KEEP |
| G5 | G5 | exit.md puts the payout at E in Slice 3 | Label wrong | — | — | — | CHANGE (relabel) |
| G6 | G6 | Imported upstream close builder forbidden | Yes | Yes | Yes | — | KEEP; make the ban a code check |
| G7 | G7 | Receiving room fixed for a factory's life | Yes | Acceptable | Yes | Matches "account limit" per month | KEEP; let rotation resize it |
| G17 | G17 | Diagnostic trace's tree area; a red api_server test | Red api_server not reproduced; other CI reds found | — | — | — | KEEP (fix); see M6 |
| G18 | G18 | Tower not counted as a backup copy; `gz_tw_sign` outside signer/ | Yes | Yes | Boundary breach (M3) | Yes | CHANGE |
| G19 | G19 | Test-only MuSig signing into signer/ test helpers | Yes | Hygiene | Yes if build-gated | — | KEEP |
| G20 | G20 | Penalty fee levels (B6c) | Mislabelled Q1 (it is Q2 in SLICE-2-PLAN) | High | Rungs needed for a key-less tower | Matches 1143/21 | NEEDS OWNER DECISION (recommend rungs) |
| G21 | G21 | The member's channel limits in the node | `fee_ceiling` mapping is a category error | Yes | Must fail closed | Yes | CHANGE (M5) |

---

## 1. Cooperative early leave (G3)

### 1a. Pay out over Lightning and walk away

**CORRECT.** Yes. In the designer's words:
- "In a cooperative exit, the client simply sends out all its funds in the channel hosted inside the timeout tree over Lightning, possibly using a swap service to get onchain funds, or to a new timeout tree with the same LSP, or to another LSP" [S 1242/1:316].
- For a drained client who then disappears: "the LSP can always publish the timeout-tree path to that channel before the timeout. The LSP is thus obligated to publish *and pay for* the unilateral exit of the client" [S 1242/1:392-393].

Our table row matches this [V `docs/LIFECYCLE.md:462`]: "The member still holds its capacity payout at E, which it is not owed; the host recovers it only by forcing or a close with everyone".

**VALUABLE.**
- For the member: zero on-chain cost.
- For the host: the drained member's capacity is lost at E unless it forces the member out or closes with everyone. That is the designer's intended pressure.

**TRUSTLESS.** Yes [I]. With a zero balance, no revoked host state can pay the member less than now, so the walked-away member needs no watching. The host can refuse to route the payout, but that is ordinary Lightning censorship, and the member can still leave alone.

**ON TARGET.** Yes.

**Verdict: KEEP.** This is the designer's first-named exit and it costs the member nothing. The UI should say plainly that the member may later be paid its capacity at E. That is the host's penalty, not money the member is owed.

### 1b. Verify, then key handover

**CORRECT.** Partly. In the designer's posts, the "assisted exit" is always key handover:
- "in exchange for the client keys in this construction, the LSP assists the client to get an onchain UTXO, or to move to a new factory in the ladder. This is done by using PTLCs to swap, with the scalar being the private key" [S 1143/16:217-222].
- The same in 1143/12:63, 1143/15:114 and 1143/26:20.

Cooperative *signing* is a separate, second option, given only in 1242/1:396-412. Our docs blend the two:
- `docs/LIFECYCLE.md:464` and its L-3 call cooperative signing "the designer's assisted exit … by signature".
- LIFECYCLE:464 also says "the host reclaims early, with no forcing and no capacity payout at E". **That is imprecise.** The designer's release "replaces that node" only "once all clients in a particular node have done this cooperative exit" [S 1242/1:396-397]. Until then, the payouts above the member at E still pay it its capacity [V `spec/exit.md:271`]. So one member's release saves the host nothing unless the host also publishes (cuts) down to that member's own outputs before E. This is the "cut" of `LADDERING-DESIGN.md:330-347` [I]. (Low, L1.)

**VALUABLE.** For the host, very high. "Private key handover is ***AWESOME***" [S 1143/15:120]. It lets the host recover with "a simple 1-input 1-output tx with a single signature" [S 1143/15:116], and it lets the remaining clients reuse the leaver's liquidity [S 1143/12:65].

**TRUSTLESS.** Only if the member's payment is final before the key leaves. The designer makes it atomic with a PTLC, or does it "as a separate step after the client has drained" [S 1242/1:414-415]. Two further conditions [I]:
- Gazpacho has no PTLCs, so only the separate-step form is available.
- The handed-over key must never sign anything still live. A factory key that also signs the channel would let the host sign any channel state. `spec/exit.md:219`'s conditions (factory key only, everything under it Dead or closed and paid, buried) are the right ones.

**ON TARGET.** This is the designer's primary cooperative exit.

**Verdict: NEEDS OWNER DECISION** for 1.1, together with laddering (see 15). Correct the rationale first (M1).

### 1c. A departing output at the next rotation

**CORRECT.** This is ours, not the designer's [V `LADDERING-DESIGN.md:223-224, 232`], and it is accurately described as ours.

**VALUABLE.** Medium:
- The member gets its balance on chain with no fee, on its own output.
- The host saves a forced exit.
- It waits for a rotation day, so it is not "early".

**TRUSTLESS.** Yes. The member's check that the output pays exactly its balance, to its own payout script [V `LADDERING-DESIGN.md:236`], is local and complete.

**ON TARGET.** Compatible. It is the 1242/2 "assisted account closure" outcome (on-chain funds), without the HTLC swap [S 1242/2:985-1066].

**Verdict: KEEP.**

---

## 2. Liquidity sales: shared leaves, pseudo-Spilman, spare, old states, the poison, the 14 paths (G9)

**CORRECT.**
- The paths are right. The table at `specs/02-paths.md:194-205` follows 1242/1's chaining rule: "each new state must strictly depend on old state" [S 1242/1:524].
- Our documents correctly decline superscalar.win's per-step poison, because a chained ancestor is not stale (register row 181; `specs/02-paths.md:203`). The designer's poison applies only to *replaced* Decker-Wattenhofer states [S 1242/1:202-242, 828-850].
- **Imprecise framing, if made to the owner:** "the poison" is not what protects a sale. In 1143/16 the protection for a pseudo-Spilman step is the **burn** transaction, together with a stock whose host path is `L & CLTV` at the tree's timeout [S 1143/16:249-291]. 1242/1 changed the stock to `or(L&CSV)` [S 1242/1:722-731] and added an nLockTime'd redistribution [S 1242/1:799-826], but no burn.
- **K=1 sales.** The designer: "If there is only one client, such a construction is pointless, as all the money the LSP has in the construction can only go to that client" [S 1242/1:452]. `docs/DESIGN.md:79` still calls our leaves "Pseudo-Spilman leaves, one member per leaf". Under the designer's definition, a leaf with one member is not a pseudo-Spilman factory. (Nit, N1.)

**VALUABLE.** Very high. Selling inbound liquidity is the reason SuperScalar exists: "the LSP Last-Mile Problem" [S 1242/1:5-8], and "the only way for the LSP to provide actual inbound liquidity is to lock up funds in an `L`-only output" [S 1242/1:929].

The costs:
- Unilateral exit grows with each sale [S 1242/1:792].
- The client needs local multipath across several channels [S 1242/1:794-795].
- More online signers are needed [S 1143/7:41-47].

**TRUSTLESS.** **No, as 1242/1 draws it. High (H1).**
- The stock output `A&B&L or(L&CSV)` lets the host sweep stock S_k by its relative delay once its parent confirms. Every channel sold after step k then depends on the buyer getting step k+1 confirmed first.
- Our own path audit marks this CRITICAL: PA-PS4, "member must publish k + 1 within S_spare of S_k's confirmation … every channel bought after step k" [V `specs/02-paths.md:201`].
- A coinless buyer can push a step only to about 1 sat/vB through the 240-sat anchor-only child [I, from `spec/exit.md` 5.2]. In a fee spike it loses the channel it paid for, and any balance received in it.
- The 1143/16 form avoids this. There the host's path is CLTV at the tree timeout (no relative race), and the burn makes withholding the newest state cost the host its whole stock [S 1143/16:276-286].
- Fix: under design 2, the sold stock should carry **no host-alone path at all**, only its nLockTime payout to members at E (the inversion already gives the host nothing at E). If one is kept, it must be CLTV ≥ E, never CSV. Build the burn only if a step is 0-fee.
- With K>1, the "refuse to co-sign a second spend" defence [S 1143/16:121-127] is sound against sockpuppets, provided the refusal is durable across restore. Our record of exposures does this (safety-rule C7).

**ON TARGET.** Yes for K>1, with k² members per leaf and k sub-factories [S 1242/1:713-735]. K=1 sales are not on target.

**Verdict: CHANGE.**
- Specify sales only for K>1.
- Remove or convert the stock's CSV path before any sale is built (H1).
- Drop K=1 sales; a bigger initial channel does the same job.
- Keep "no sale until specified, fail closed", as today [V register row 181].

---

## 3. Timed Decker-Wattenhofer levels

**CORRECT.** Yes. `docs/DESIGN.md:78` defers them to 1.1.0.

**VALUABLE.** Medium.
- They let a leaf's stock be refilled from neighbours [S 1242/1:628].
- But each layer adds its nSequence ladder (432 blocks in the example) to every hosted HTLC's CLTV: "reducing the worst-case Decker-Wattenhofer locktime is always an advantage" [S 1143/16:142-143; 1242/1:784-788].
- The designer himself trims them: "Beyond a few layers away from the leaves, we could entirely remove state transactions" [S 1242/1:971].
- If the group that must be woken "is big enough … you would not bet on it anyway and would just fall back to onchain" [S 1242/1:970].

**TRUSTLESS.** Only with:
- the poison on every replaced state [S 1242/1:149-242];
- a P2A design that blocks the old-state race of 1143/13 [S 1143/13:85-110];
- the inversion, to force the kickoff on chain [S 1242/1:698-705].

The designer also advises dropping shachain for stored revocation keys in the multi-signer case [S 1143/34].

**ON TARGET.** One timed layer directly above pseudo-Spilman leaves is exactly 1242/1's shape [S 1242/1:715-731].

**Verdict: CHANGE.** At most one timed layer (the leaf state transaction that hosts K>1 sub-factories), introduced together with item 2, never alone. The CLTV cost must be shown on the join screen as part of the "account limit" terms.

---

## 4. Rotation and laddering (G10; G2 the shared round)

**CORRECT.** Yes. `LADDERING-DESIGN.md:107-125` quotes the designer accurately:
- 30 + 3 days;
- "The LSP funds the new mechanism from the mechanism that expires today";
- "single 1-input 1-output transaction per day" [S 1242/1:870-872].

Its note on 1242/1:868 ("via the timeout branch" is design 1 wording) is correct [V `LADDERING-DESIGN.md:129`].

**Fixed ladder or on demand, under the inversion.**
- The designer's ladder is fixed and daily: clients must come "on the specific times that the LSP is constructing the new factory" [S 1242/1:895]. Under the inversion, an absent client costs the host its capacity at E, or a paid eviction [S 1143/26:18].
- So a fixed cadence matters *more* under design 2: it gives the host D chances to collect each member before E [I].
- On-demand factories, formed when a lobby fills, cannot promise a renewal date [I].
- Our design (a daily window, D rotation days) follows the designer [V `LADDERING-DESIGN.md:160-162`].

**Reusing the close round** (G2). Correct and economical: "a close is exactly a rotation's tier 2 with no new funding output and every member departing" [V close.md:102 on `coop-close-spec`]. Tier 1 (the new tree with carried opening balances) is signed before tier 2. Tier 2 creates the new funding output, so the move is atomic by construction [I, from `LADDERING-DESIGN.md:231`].

**VALUABLE.** Very high.
- Moving is the designer's normal monthly event and the fee cadence [S 1242/2:437-461; 1242/1:897].
- Without it, every factory end is an on-chain payout per member, which is what SuperScalar exists to avoid [I].

**TRUSTLESS.** Yes. The member checks exactly its carried balance, a key never reused, and nothing paid to the host [V `LADDERING-DESIGN.md:136-140, 235-242`]. Upstream's rotation, which pays balances to the LSP, is correctly refused [V row 148].

The online requirement is the designer's ("due to a lack of covenants") [S 1242/1:895]. Missing every window costs time, not money [V `LADDERING-DESIGN.md:176`].

**ON TARGET.** Three deviations:
1. **Close-into-next is the main path.** The designer's main path is a per-client swap with key handover [S 1242/2:887-925]. This follows from item 15.
2. **The cut** for absent signers [V `LADDERING-DESIGN.md:330-347`]. Justified: it is how the designer's "the LSP would need to publish the path to its output" is done without handover.
3. **The window is a desktop app that must be open** [V `LADDERING-DESIGN.md:277, 284, 302`]. The designer wakes phones by push [S 1143/3:10]. See item 8; this is the weakest point.

**Verdict: KEEP**, with changes:
- several windows per day, or a window as long as a day;
- the waking decision of item 8 taken before the rotation build;
- the "Lightning path" kept as the fallback.

---

## 5. Lifting the 23-member cap toward 127 (G8)

**CORRECT.**
- The cap is 23 [V `docs/notes/big-factory.md:9`]: `GZ_SIGN_MAX_ITEMS` = 64, with 32-participant and 32-seat limits behind it.
- **127 is not the designer's number.** It is superscalar.win's "128 MuSig2 signers" [V superscalar.win's index page, "N=127 clients per factory (the design maximum — 128 MuSig2 signers)", as quoted in the coordinator's documentation comparison of 2026-12-06]. The designer gives 8-client examples, "several dozen clients" as the scale at which chained exits stay reasonable [S 1242/1:502], and "dozen millions" of users overall [S 1143/3:20].
- Our own bounds conflict:
  - `docs/DESIGN.md:86` says "Target size 512 members";
  - design 2's distribution transaction caps at 230 [V `core/tree/include/gazpacho/tree.h:839`];
  - `GZ_TREE_MAX_MEMBERS` is 256 [V `tree.h:35`].

  (Low, L2: fix DESIGN.md.)

**VALUABLE.** Medium. Bigger factories amortise the funding and the close [S 1242/1:7-8]. But:
- creation needs every member online at once (understudies help);
- one person's exit publishes more shared levels;
- a mass exit costs more.

The designer says the worst-case exit "requires publishing O(N) transactions" [S 1143/3:16].

**TRUSTLESS.** Unchanged by size. Every bound that is raised is a member-checked bound in the signing engine and wire format (SAFE lane) [V big-factory.md:74].

**ON TARGET.** Yes; tens of members.

**Verdict: KEEP, staged.** Go to 64 first. Reconcile 512, 256 and 230 to one stated maximum (230 while the distribution transaction is TRUC; that limit is our choice, since the designer's timeout transaction needs no TRUC [S 1242/1:351-384] [I]).

---

## 6. Paying the wider Lightning network through the host's node (G11)

**CORRECT.** Yes. The designer: "hooking into `htlc_accepted` for public-to-client forwardings, and just using `sendpay` for client-to-public" [S 1143/3:24]. Our adapter (pay, hold invoice, settle, cancel) [V `docs/HOST-NODES.md:6`] is the same idea.

**VALUABLE.** Essential. Without it the wallet can only pay inside the factory.

**TRUSTLESS.**
- The host can fail or delay payments (censorship).
- It cannot take them: HTLC atomicity holds.
- A hold invoice whose preimage the node lacks keeps the member's preimage private until it is fulfilled inside the factory.
- The designer's rule that a client "never forwards" [S 1143/27:178-182] is in our scope [V `spec/exit.md:217`].
- Privacy: the host sees every payment's amount and next hop [I].

**ON TARGET.** Yes. The incoming CLTV must cover the exit delay plus margin [S 1242/1:784-788]; that is G21.

**Verdict: KEEP.**

---

## 7. Discovery (G12)

**CORRECT.** The designer needs only "an interface to select one among multiple LSPs" [S 1242/2:393-394]. `spec/discovery.md` (1,129 lines) specifies a beacon gossip overlay, store nodes, Tor budgets and Nostr.

**VALUABLE.** Low for 1.0. A known host is enough for signet [V `docs/LIFECYCLE.md:479`]. The overlay is a large attack surface with its own DoS work (draft 4.1's table) [V `spec/discovery.md` §0].

**TRUSTLESS.**
- Listings are signed and terms are checked at signing, so discovery can hide hosts or track askers but cannot move coins.
- Tor-budget starvation is open "before mainnet" [V `spec/discovery.md` §0, N1 residual].

**ON TARGET.** Over-built relative to the design target.

**Verdict: CHANGE.** Ship direct query and Nostr. Park the beacon overlay until there are enough hosts to need it.

---

## 8. Waking phones through the host, LSPS5-style (G13)

**CORRECT.**
- The designer: "The mobile app is ***the*** target use-case" [S 1143/3:10]; "the LSP can simply expose [LSPS5]" [S 1242/2:61-66].
- `docs/LIFECYCLE.md:303` and `:525` call 1242/2 "secondary". It is the designer's own post, explicitly "very rough" [S 1242/2:3]. It is not secondary. (Nit, N2.)
- Gazpacho is "a local program, not a phone app" [V `docs/research/ux/gap-check.md:199`], Linux desktop first (row 243).

**VALUABLE.** On phones, high: it is what makes daily windows and leaf-partner signing work [S 1143/7:41-47]. On desktop, little: a closed app cannot be woken.

**TRUSTLESS.**
- A push through the host tells the host, and the push provider, when the device wakes [V `LADDERING-DESIGN.md:302`].
- Safety must never depend on it, as already ruled [V row 241]. Correct: every money deadline is held by the watcher, the tower and the inversion.

**ON TARGET.** **The platform is off target.** The whole liveness model of SuperScalar (leaf partners, daily windows) assumes woken phones [S 1242/1:16-18].

**Verdict: NEEDS OWNER DECISION** on whether a phone client (or a phone companion) is in scope for the "real 1.0". If not, rotation needs day-long windows (item 4), and liquidity sales (item 2) will mostly fall back to on-chain [S 1143/7:45].

---

## 9. Host notices and the notice before forcing (G4)

**CORRECT.**
- The designer does not specify notices beyond the push of item 8. "Evict" is the LSP's job [S 1242/2:457-461].
- Ours [V `core/exit/include/gazpacho/exit_force.h:12, 57` on `d2-g2h2`]: `notice_at(m) = host_spare_by(m) − FORCE_NOTICE_LEAD`, lead 144, "never shortened", and never told and forced in the same block.
- Kinds 256-319 are reserved and unspecified [V `docs/LIFECYCLE.md:288, 490`].

**VALUABLE.** Medium.
- It gives an online member a day to move before eviction.
- It costs the host nothing when on time.
- A host that wakes late may lose the right to force, and so loses capacity minus balance plus the spare at E. That is the host's own risk [V exit_force.h:24-30].

**TRUSTLESS.** A host courtesy, unenforceable by the member, and harmless. Forcing pays the member its real balance on the host's co-signed commitment [V `spec/exit.md:205`].

**ON TARGET.** Compatible.

**Verdict: KEEP.** Specify at least "dying period started", "close proposed", "rotation window open" and "you will be forced out at h" as kinds 256-319, and state in the UI that the notice may never come.

---

## 10. Covenant-ready interfaces (CTV/APO) (G15)

**CORRECT.** Nothing is specified. `CTV`, `APO` and "covenant" appear only in passing in three design notes [V grep]. The designer: "covenants will not achieve consensus in practice" [S 1143/1:14, 19]. He also notes that CTV-preadded clients who leave anyway lock the LSP's funds [S 1143/1:380].

**VALUABLE.** Low for 1.0. Keeping transaction building behind one builder already makes a later swap possible [I].

**TRUSTLESS.** n/a.

**ON TARGET.** No. The design target is explicitly covenant-free.

**Verdict: DROP for 1.0.**

---

## 11. Release requirements (G14)

**CORRECT.** Yes [V `docs/design-2026-12/ROADMAP.md:80-100`]:
- design 2 in code;
- an independent audit once design 2 lands;
- the owner's timing;
- supply-chain hygiene in its own section, per CORRECTIONS item 7.

**VALUABLE.** Required.

**TRUSTLESS.** n/a.

**ON TARGET.** Yes.

**Verdict: KEEP**, adding two requirements:
1. **Disclose the watch interval.** The designer promises "come online at least once in the lifetime of the factory" [S 1143/3:8]. Our member must run, or have a tower run, at least once per watch interval (121 blocks on signet) because of the channel's revoked host commitments [V `spec/exit.md:206`; `specs/02-paths.md` §5]. That is far stricter than the designer's promise, and is the unlisted gap M4.
2. **Fix the DESIGN.md wording.** It still describes INTERIM host timeouts as the exit deadline [V `docs/DESIGN.md:70`]. (Low, L2.)

---

## 12. The current build: advanceless tree, K=1

**CORRECT.** Yes [V `spec/exit.md:211, 217`; `docs/DESIGN.md:78-79`]. The wording "pseudo-Spilman leaf" for K=1 is not the designer's (N1).

**VALUABLE.** As a milestone, yes:
- no replaced state, so no poison or old-state race on the tree [V `spec/exit.md:221`];
- no nSequence ladder, so the smallest CLTV deltas;
- one tree per funding output.

As a product it lacks the designer's core: no in-factory liquidity sales. The designer described the plain timeout-tree version as "lousy … it ***sucked***" [S 1143/29:190].

There is also a cost [I]: a K=1 leaf's spare liquidity can never be sold in 1.0. It is host capital locked for the factory's life whose only effect is to enlarge the member's payout at E. Default terms should set it to the minimum the payout rule needs (unlisted gap M7).

**TRUSTLESS.** Yes. Every host-alone path is gone except the spare's relative delay [V `spec/exit.md:274-277`].

**ON TARGET.** Partly. It is a laddered timeout tree with inversion, not SuperScalar's mutable tree.

**Verdict: KEEP as the earlier milestone.** Name it so; do not present it as SuperScalar-complete.

---

## 13. The inversion: design 2, members paid at E (G5 is its label)

**CORRECT.** Yes:
- The designer: "we should use the 'inversion of timeout default' technique in actual implementations" [S 1242/1:615].
- "each node output … would instead have just `A & … & Z & L` and ***two*** transactions signed" [S 1143/26:11-16].
- Ours: a payout on every shared output, at least the capacity, nothing to the host [V `spec/exit.md:204, 268-277`].

The subtree split of the host's stock (row 216) is forced by one-transaction-per-output and still pays at least the capacity. That deviation is justified.

**VALUABLE.** Very high. It is the "deposit insurance" [S 1242/2:315-326], and it moves exit fees to the host [S 1242/1:44-46].

**TRUSTLESS.** Yes, with one exception. **Medium (M2):**
- The leaf kickoff's output into the leaf transaction has **no** payout. It is key-path only, by owner Q1 [V `spec/exit.md:272, 303`], citing 1143/1, a pre-inversion post.
- If the host publishes the leaf kickoff and stops, nothing pays the member at E. The leaf transaction's outputs are shared (channel A&L, spare), so a coinless member cannot fee-bump it from its own output.
- It can push only to about 1 sat/vB through the 240-sat anchor-only child [I, `spec/exit.md` 5.2]. In a fee spike its funds are frozen until fees fall.
- The designer puts the timeout transaction "at each transaction output of the tree" [S 1242/1:351], precisely so the coinless client never needs exogenous fees [S 1242/2:219-225].
- This is a freeze the host can cause at a cost to itself (its capital is frozen too), not a theft.
- Fix: restore a payout on that output (withdrawn row 2d). Or accept it explicitly in the join screen's worst-case cost, with a member R floor high enough for mainnet.

**ON TARGET.** Yes, apart from M2. G5 (exit.md placing E-6 and E-7 in Slice 3) is a label error [V `docs/LIFECYCLE.md:451, 529-533`]: CHANGE the label.

**Verdict: CHANGE (M2).** Otherwise KEEP.

---

## 14. The cooperative close as in spec/close.md (G1; G6)

**CORRECT.**
- The departure is honestly stated: "We fold the designer's two steps (drain the channel, then sign the funds to the LSP) into one transaction that pays each member its balance on chain" [V close.md:94].
- The designer's sentence ("Once all clients of the timeout tree have cooperatively exited, the LSP can recover the funds directly from the confirmed funding outpoint") is quoted accurately [V close.md:89; S 1242/1:396-398].
- Imprecise: close.md:173 says "The design relies on cooperation here (topic 1143 posts 12 and 15 …)". Those posts are about key handover, not an all-sign on-chain payout. (Nit, N3.)

**VALUABLE.** High for the host: its cheapest recovery under design 2 when no next rung is wanted. For the members: 0 fee, paid now. The cost is one on-chain output per member with a balance, which SuperScalar otherwise avoids [I]. It should be the ending when the ladder stops, not the monthly event.

**TRUSTLESS.** Yes:
- The member checks are local and complete: exactly b to its own key-only script; every other member's amount equals that member's signed answer [V close.md:181-196].
- The imported builder is banned [V close.md:106].
- One lever remains (Low, L3): a host can collect partial signatures and never finish, keeping the member's channel paused until the funding is spent. The member's remedy is to leave alone at a fee, or wait for E [V close.md:304]. That is the same power a host already has by refusing to forward, so it adds no new risk.
- A held close used after E pays b instead of the capacity. Accepted at close.md D12: the member still gets what it is owed.

**ON TARGET.** A justified deviation. It is atomic without PTLCs and needs no handover.

**Verdict: KEEP.** G6: turn close.md's "SHOULD list the three functions as forbidden" into a MUST, with a check in CI.

---

## 15. No key handover in the first build

**CORRECT.** The decision is accurately recorded (owner Q4). **The rationale given at `spec/exit.md:219` is wrong. Medium (M1).** It says: "Since every payout pays the member's payout_script, a handed-over tree key would not move the payouts anyway, so handover could not be added later without changing 3.4."

A handed-over key is useful to the host precisely because, with every key under a node, it can spend that node's output by key path **before E**, pre-empting the payouts: "the LSP can generate the signatures for an arbitrary spend of the funding outpoint or tree node outpoint" [S 1242/1:399-400]. The payout script is irrelevant to that. So handover can be added later without touching 3.4. This statement misleads any future owner revisit.

**VALUABLE.** Without handover, the host cannot reclaim a factory from drained members without:
- a close with everyone;
- a cut plus forcing; or
- losing capacity at E [V `LADDERING-DESIGN.md:349-353`].

This is the main cost of the laddering design. With handover the host gets early recovery and reuse [S 1143/12:65-67].

**TRUSTLESS.** Not handing over is the safe side:
- no nonce reuse risk;
- no second-factory exposure (row 25).

The designer's nonce warning [S 1242/1:405-407] concerns cooperative *signing*, not handover. Handover avoids that warning entirely, and the PTLC atomicity can be replaced by "after the drain is final" [S 1242/1:415].

**ON TARGET.** No. It is the designer's primary exit.

**Verdict: KEEP for 1.0** (the owner's decision). Fix M1. Revisit with laddering, under `spec/exit.md:219`'s conditions plus a fresh factory key per factory, never shared with the channel.

---

## 16. Fees at 0.1 sat/vB; P2A paid by whoever has an interest

**CORRECT.** Yes for test networks [V owner decisions, 2026-12-07; register row 193].

The designer, though, wanted endogenous, non-zero fees on tree nodes "because … the goal of SuperScalar is to be able to onboard people … who do not have an existing UTXO" [S 1143/13:77-81]. In 1242/1 he settles for "a fee … that is reasonable for most times" plus the inversion [S 1242/1:700-705].

**VALUABLE.** Yes. The principle stops do-nothing factories from costing anyone but the movers.

**TRUSTLESS.** Payouts pay the member's own key, so the member can bump them from its own output. That is fine [V `spec/exit.md:208`]. The exception is M2's frozen leaf transaction. The old-state P2A attack of 1143/13 does not apply: the tree is never replaced.

**ON TARGET.** Partly. On mainnet, R = 0.1 is effectively a zero fee.

**Verdict: KEEP on signet. CHANGE for mainnet:** a member R floor by default (the join condition already exists, row 193) and the worst-case cost on the join screen.

---

## Gap items without their own section above

### G2. The close and rotation share one signing design
Covered in items 4 and 14. **KEEP.**

### G6. The imported close builder is forbidden
Covered in item 14. **KEEP**, enforced by a check in CI.

### G7. Receiving room fixed for a factory's life
**CORRECT** [V `docs/LIFECYCLE.md:539-542`].
- The designer's account limit is set "at the start of the service month" and can be upgraded mid-month [S 1242/2:278-281, 745-758].
- With rotation, each new rung can be sized to a new limit, so a monthly upgrade needs no sales [I].

**KEEP**; let rotation carry a new limit.

### G17. The diagnostic trace's tree area, and a red api_server test
- I could not reproduce a red `api_server`: it passed in runs 48432801174 and 48426288157 [V].
- I found other reds, not in the register: `exit_mutants` failing on PR branches `d2-host` and `s14-regtest`, and the scheduled main CI of 2026-12-09 failing `node mutants` and `valgrind (shard 1 of 3)` (run 48331615352) [V].

**KEEP** (fix). See M6.

### G18. Watchtower follow-ups. Medium (M3)
- `gz_tw_sign(ctx, secret, digest, sig)` signs with a secret key in `core/tower/engine.c:245`, called from `core/tower/member.c:348-393` [V on `tower-code-2`], outside `signer/`.
- The project rule is that signer/ is "the one library allowed to hold secrets and sign" [V `tools/check-signer-boundary.sh` header].
- Even if the key only authenticates to the tower, a compromise of it lets an attacker act as the member toward its tower: delete or replace backups, exhaust quota [I].
- The wallet not counting a tower as its backup copy fails closed (balances stay at `UNPROTECTED_MAX`). Liveness only.

**CHANGE:** a signer path for the tower key, or a written exemption showing the key is non-seed and scoped, before any balance relies on the tower.

### G19. Test-only MuSig signing into signer/ test helpers
Hygiene. Safe while gated like `GZ_SG_VECTORS` [V `docs/notes/signer.md:125`]. **KEEP.**

### G20. Penalty fee levels (B6c)
**CORRECT** in substance. The label is wrong: the coordinator calls it "Q1"; `docs/SLICE-2-PLAN.md:437-450` has Q1 = the tower's timing and **Q2** = penalties (Nit, N4).

**VALUABLE / TRUSTLESS** [I]:
- A late penalty is a loss.
- A key-less tower and a coinless, locked member can raise a penalty's fee only by pre-signed rungs paid from the penalty itself. A P2A anchor needs a coin neither has, and lets anyone take the child slot [V `docs/reviews/deviation-audit-2026-11-18.md:228`].
- Owner decision 3's reasons (multi-party signing cost, pinning in the shared tree) do not apply: the member signs its penalties alone.
- The designer already accepts several fee versions on the client side [S 1143/21:146-152].

**NEEDS OWNER DECISION.** I recommend option (a), the rungs.

### G21. The member's channel limits in the node. Medium (M5)
Row 264's tentative mapping is:
- `fee_ceiling` = the member's absolute fee cap;
- `min_expiry_delta` from pay-api's formula;
- the chain tip passed to the engine.

[I] Problems:
- `fee_ceiling` bounds the commitment fee *rate* the host may set by `update_fee`, which drives trimming and dust exposure. That is a rate tied to the protection limit, not the cap on automatic spends. Tying the two lets a person raising their spend cap silently raise their dust exposure.
- `min_expiry_delta` must be at least the member's own worst-case exit time from its held tree's depth, (d + 3)·A + B + margins. This is the designer's "total … locktimes, plus margin" [S 1242/1:784-786]. It must not be a constant.
- The tip must be the counted, trusted tip (T_dl), never a single server's claim.

**CHANGE.** Give `fee_ceiling` its own term (exit.md open point 18, option c). Derive `min_expiry_delta` from the held tree. Fail closed on an unknown tip.

---

## Gaps missing from G1-G21

| Id | Gap | Where | Severity |
|---|---|---|---|
| **H1** | The pseudo-Spilman stock's host CSV path lets the host race chained sales; it needs CLTV ≥ E or no host path (item 2). Tracked as PA-PS4 inside G9, but not as its own gap | `specs/02-paths.md:201`; S 1242/1:722-731 vs 1143/16:249-291 | High (blocks building sales) |
| **M1** | Wrong rationale for "handover could not be added later" | `spec/exit.md:219` | Medium |
| **M2** | The leaf kickoff's output has no payout, so a coinless member can be frozen in a fee spike | `spec/exit.md:272, 303`; row 2d/30 | Medium |
| **M3** | A tower key signed outside signer/ (G18's second half, sharpened) | `core/tower/engine.c:245` (`tower-code-2`) | Medium |
| **M4** | The watch interval (121 blocks on signet) versus the designer's "once in the lifetime of the factory"; release must disclose it, and the tower is the only way to meet the designer's promise | `spec/exit.md:206`; S 1143/3:8; register row 156 | Medium |
| **M5** | `fee_ceiling` mapped to the absolute spend cap (G21) | register row 264 | Medium |
| **M6** | CI reds not in the register: `exit_mutants` on two PR branches; nightly node mutants and valgrind shard 1 on main | runs 48432801174, 48426288157, 48331615352 | Medium (stricter rule; a mutant survivor is a test that proves less than claimed) |
| **M7** | Spare liquidity in K=1 leaves with no sales is dead host capital; default terms should minimise it | `spec/exit.md:274` | Low |
| **M8** | Platform: phones are the designer's target, Gazpacho is desktop-first (item 8) | S 1143/3:10; gap-check.md:199 | NEEDS OWNER DECISION |
| L1 | "Host reclaims early" after one member's release is overstated | `docs/LIFECYCLE.md:464` | Low |
| L2 | DESIGN.md, "the one in force", is stale: 512 members, INTERIM timeouts as the exit deadline | `docs/DESIGN.md:70, 86` | Low |
| L3 | The close's pause lever | close.md 7.1 | Low |
| L4 | Branch collisions (journal codes, rule ids, field 42; two exitslot.c) are register rows 246, 259-262 but not in G1-G21 | register | Low |
| N1 | "Pseudo-Spilman leaf" for K=1 | `docs/DESIGN.md:79`; `spec/exit.md:211` | Nit |
| N2 | 1242/2 called "secondary" | `docs/LIFECYCLE.md:303, 525` | Nit |
| N3 | close.md cites 1143/12 and /15 (handover) for an all-sign close | close.md:173 | Nit |
| N4 | G20 labelled Q1; SLICE-2-PLAN calls it Q2 | `docs/SLICE-2-PLAN.md:437-450` | Nit |
| N5 | `spec/exit.md:221` marks topic 2705 post 1 as [S]; it is upstream's own report, not the designer | `spec/exit.md:221` | Nit |

---

## Top five findings

1. **H1 (item 2).** As drawn in 1242/1, the liquidity stock's `L & CSV` path lets the host claw back every channel sold after a step if a coinless buyer cannot confirm the next step in time. Before any sale is built, the stock must carry no host-alone path under design 2, or CLTV ≥ E, with the 1143/16 burn if steps are 0-fee.
2. **M2 (item 13).** The withdrawn payout on the leaf kickoff's output leaves a coinless member unable to finish its exit in a fee spike if the host publishes the kickoff and stops. Restore the payout, or put the case in the join screen's worst-case cost with a mainnet R floor.
3. **M1 (item 15).** `spec/exit.md:219` says handover could not be added later because payouts pay the payout script. Wrong: a handed-over key lets the host spend a node before E. The owner's Q4 should be revisited with the correct reasoning when laddering is built, since handover is the designer's primary exit and the main cost driver in our laddering.
4. **M8 and M4 (items 8 and 11).** The designer's liveness model assumes phones woken by push, and promises "online once per factory lifetime". Gazpacho is desktop-first and needs a run every watch interval. Without an owner decision on mobile and a default tower, rotation windows and sales will mostly fail over to on-chain, and the release must say so.
5. **Item 12 framing.** The current build (advanceless, K=1) is a sound milestone but is the designer's "lousy" timeout-tree version [S 1143/29:190], with no in-factory liquidity. Call it a milestone. Make K>1 sales with one timed layer, laddering and waking the definition of the real 1.0. Drop covenant interfaces and the discovery overlay from it.

**Verdict: NACK.** The feature list as framed is blocked by H1 (item 2 / G9: liquidity sales must not be specified or built with the stock's host CSV path). Every other item is acceptable at `9814e522` with the Mediums M1, M2, M3, M5 and M6 fixed or decided.

---

## Where each finding is recorded

Added 2026-12-10, when this review was published. Each finding is an open point in the specification it affects; no rule's text was changed. Stale text the review names was corrected, each with a dated change note.

| Finding | Recorded in | Text corrected |
|---|---|---|
| H1, and item 2's framing of the poison and of K = 1 sales | `spec/exit.md` open point 45 (beside open point 36, the poison) | — |
| M1 | `spec/exit.md` open point 41 | `spec/exit.md` 1.1, the handover rationale |
| M2 | `spec/exit.md` open point 42, pointing to open point 3, which the kickoff-payout work re-specifies | — |
| M3 (G18) | `spec/watchtower.md` WT-8 | — |
| M4 | `spec/exit.md` open point 43 | — |
| M5 (G21) | `spec/channel.md` CN-OP-14 | — |
| M6 | `docs/SLICE-2-PLAN.md`, closing note | — |
| M7 | `spec/terms.md` open point 9 | — |
| M8 | `docs/DESIGN.md` 18, `docs/LIFECYCLE.md` and `docs/SLICES.md` closing notes; an owner decision | — |
| Item 3, one timed layer at most | `spec/exit.md` open point 46 | — |
| Item 5, staging the size | `spec/exit.md` open point 47 | `docs/DESIGN.md` 7 (with L2) |
| Item 16, a mainnet floor on R | `spec/exit.md` open point 44 | — |
| L1 | — | `docs/LIFECYCLE.md` 4.4 |
| L2 | — | `docs/DESIGN.md` 6 and 7 |
| N1 | — | `docs/DESIGN.md` 7 (`spec/exit.md` 0 still says "pseudo-Spilman leaf"; left to its next pass) |
| N2 | — | `docs/LIFECYCLE.md` 1.2, step 9, L-4 |
| G5, L3, L4, N3, N4, N5, and the verdicts of items 7, 8, 9, 10 and the gap items | Here, for the coordinator; `spec/close.md` (L3, N3) is not changed by this record | — |
