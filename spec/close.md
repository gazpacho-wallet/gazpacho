# The cooperative close: every signer signs one close

**Specification draft 3, 2026-12-09. Draft 2 had two independent reviews (revclosea, revcloseb: CHANGES, no Highs); draft 3 answers every Medium and the Lows accepted ("Changes after review"). Not itself reviewed again. No code is built from it before its confirmation.** SAFE lane (signing, transaction building, the safety rule). Built on tentative owner decisions (2026-12-07) and on decision register row 252 (the gap: `ended_how = all_signed_close` exists, nothing else does), to be compared with the owner's final answers. A marked, dated exception to the frozen proto specs, as `exit.md`'s S1 (`docs/design-2026-12/DESIGN-2-BUILD.md` D2B-19): it adds a document to `spec/`, which governs the code, and is to be carried into the new set.

It specifies the **cooperative close** of a 1.0.0 factory: one transaction, signed by the host and every member together, that spends the factory's funding output and pays each member exactly its channel balance on chain and the host the rest. It replaces `exit.md` 7.2 E-1 ("the friendly close"), which named the path without messages, checks, records or tests. `PROTOCOL.md` 5 lists `close.md` among the portable documents each operation needs: a format, a state machine, acceptance rules and vectors. This is that document.

Companion changes in the same pull request: `exit.md` (E-1, 6.1, 8, open point 12), `safety-rule.md` (C7, C10, C13, the new C40, section 5, H40), `signing-round.md` (5, 10), `messages.md` (kinds 518 to 516, `round_propose`'s close profile, reasons 137 to 142), `journal.md` (the close records), `local-api.md` (the factory's `close`, its calls, attention codes and activity), `PROTOCOL.md` (the numbers).

**Marks**, as `exit.md`: **[S]** a primary source (a design post, a BIP, Bitcoin Core), **[C]** read in the imported code at the pin `50f7fa13`, **[R]** reasoning, not checked by a source or a test, **[V]** a vector owed to `tools/spec-vectors.py` section CL (computed by hand here, 11). **Requirement words** as BOLT 0 (RFC 2119). Each section ends with its rationale.

## Changes, 2026-12-17: the solo tree (job solospec)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Not itself reviewed. New section **3.2**: the cooperative close of a solo-tree factory (`terms.md` 4.2b). The close spends the funding output, so its transaction, messages and checks are unchanged; only what the member compares with its held tree and what "a tree transaction seen" means are restated.

## Changes after review (draft 3, 2026-12-09)

Reviews of draft 2 at `4036616c`: **A** (revclosea: M1 to M3, L1 to L9, N1 to N3) and **B** (revcloseb: M1 to M4, L1 to L6, N1 to N4). Duplicates are merged; each row names every finding it answers.

| Fix | Findings | Change | Where |
|---|---|---|---|
| R1 | A-M1, B-M2, A-L6 | **No deadlock after a restart.** The host may send `close_check` again with the same `check_id`; a member answers it afresh each time (re-pauses, signs a new answer with its current b), idempotently, whether it restarted, holds a partial signature out, or neither. CCL-4 now reads "answered ready to this `check_id` in this incarnation and still paused under it". Record 96 carries each member's latest answer; the host cancels if a new answer's b differs from `close_plan`. Test T-CL-8b and RD2-14c(1) | 6.1, 6.2, 6.5, CCL-4, 7.2, 7.3, H40, 12 |
| R2 | B-M1 | **One unpause rule.** A member unpauses only when no attempt of any close check of the factory holds its partial signature unresolved (not Dead, not Closed); every "unpaused" in 6.6 and 7 is bound to it. Test T-CL-18 | 2, 6.6, 7, 7.2 |
| R3 | A-M2, B-M4 | **The reorganisation that matters.** New regtest S14g: (1) the close at depth B − 1 reorganised out and mined again: watches and bundle present throughout, one `exit_ended` at depth B; (2) the close at depth B − 1 replaced by a chain carrying the root kickoff: every party records the close Dead, no `all_signed_close` is ever written, the factory ends as S2 and S1 exactly. T-CL-10 gains (2) and its design-2 counterpart (a revoked commitment after the replacement: penalised, the member ends with at least b) | 12.1, 12.2 |
| R4 | A-M3, B-M3 | **CCL-14 tested on its own.** Its own reason, **141**. T-CL-17: V-CL-6 from the seats of m2, m3 and m4, both directions (29,999 and 30,001), each refused with 135, no exposure anywhere; Slice 1.5 cases of S14e where CCL-9 passes and only CCL-14 can refuse (an answer missing, from an older `check_id`, from another factory, badly signed, or m1's signed 1 with every amount 0); the mutants "CCL-14 removed" and "equality weakened to ≤ or ≥" | CCL-14, 6.7, 11, 12 |
| L-a | A-L1, B-N1, B-N2 | `safety-rule.md` C40 says CCL-1 to CCL-14 and cites draft 3; `PROTOCOL.md` likewise | `safety-rule.md`, `PROTOCOL.md` |
| L-b | A-L2 | `messages.md` 7.2 gains a purpose-4 note and rows 90 to 96 | `messages.md` 7.2 |
| L-c | A-L3 | The check order stated: CCL-1 to CCL-4, then CCL-7, CCL-9's INTERIM rule and CCL-14, before the rebuild (CCL-5, CCL-6) | 5 |
| L-d | A-L4 | `signing-round.md` 10's "Unfinished … exits" gains the close's exception | `signing-round.md` 10 |
| L-e | A-L5 | A Held member answers its exit triggers by pushing the close; it leaves alone only if a payment date needs it or, design 2, the close cannot be buried before E (Slice 1.5: never for the close's sake), or the person insists | 8 |
| L-f | A-L7 | Record 96's privacy (every balance shown to every member) added to D15's revisit | D15 |
| L-g | A-L8 | Crash points MJ0 (answered ready, nothing saved) and MJ2b (result received, not saved) numbered and run in S14d | 7.2, 12.2 |
| L-h | A-L9 | The b > 0 branches (CCL-7, CCL-8, the raise, the payout-script output) run in Slice 1.5 on synthetic journals in the simulator: T-CL-1, -2, -5 to -9, -8b, -15, -17, -18 | 12.1 |
| L-i | B-L1 | A factory that failed the gate while holding a balance: the member answers not ready, reason 8, and leaves alone (`safety-rule.md` 12); CCL-7 no longer names it | CCL-7, 6.2 |
| L-j | B-L2 | Host crash before `close_plan`: nothing to cancel; members unpause at `pause_ms` (R2 permitting) | 7.3 |
| L-k | B-L3 | After HJ1 the host first sends `round_abort` for the lost attempt | 7.3 |
| L-l | B-L4, A-N3 | The signet ledger for the package path, and for a P2A taken by a stranger | 12.3 |
| L-m | B-L5 | S14f(3) with the nodes disconnected, then reconnected | 12.2 |
| L-n | B-L6 | The close gate closes when the close check it was opened for ends; the approval record stays | 4 |
| N | A-N1, A-N2, B-N3, B-N4 | Section 3's 230-member sentence; 6.5's wording; "anchor" dropped from 6.5; `messages.md`'s reasons in numeric order | 3, 6.5, `messages.md` 7.9 |
| Numbering | Coordinator decision C435 (not a review finding) | **Numbers only; no rule or amount changes.** Draft 2 used `0x00070024` (#181's `exit_hold`) and `0x00070022` (left unused by main's journal test). Every number and rule id this document introduces moved to one that main and every open branch leave unused: journal records `close_plan` `0x00070022` → `0x00070026`, `close_status` `0x00070024` → `0x00070028`, `close_approval` `0x000d0026` → `0x000d0028`; kinds 512, 514, 516 → **518, 520, 522** (still in `PROTOCOL.md` 10.1's range 512 to 575); `round_propose` records 66, 68, 70, 72 → **90, 92, 94, 96**; `round_abort` reasons 131 to 135 → **137 to 141**, the reserved 136 → **142** (131 to 136 are left unused); the safety-rule check C14 → **C40** and the host rule H23 → **H40** (a block clear of the next sequential numbers other specs may take); the member's checks CC-1 to CC-14 → **CCL-1 to CCL-14**; the journal points J0 to J6 and J2b → **MJ0 to MJ6, MJ2b** (member), K1 to K4 → **HJ1 to HJ4** (host), since J1 to J6 and K1 to K4 name other things elsewhere. Fields inside the new kinds and the new journal records keep their numbers: they are local to those new codes | throughout; `messages.md`, `journal.md`, `safety-rule.md`, `PROTOCOL.md`, `exit.md`, `local-api.md`, `signing-round.md` |

Not taken: none. Every finding is answered above.

## Changes in draft 2 (2026-12-09)

From the owner's decision of 2026-12-09 (the cooperative close is part of Slice 1.5, which graduates only with it) and the happy-path document's findings L-2, L-3 and L-6 (pull request #209, `docs/LIFECYCLE.md` 6). Not itself reviewed.

| Change | Where |
|---|---|
| **One design, two forms:** the Slice 1.5 form (INTERIM trees as Slice 1.5 runs them, no channel engine, nobody owed anything, the close pays the host alone) and the design-2 form (balances), with every rule marked for the form it binds | 3.1, 5, 9 |
| **Attested amounts:** each member's `close_answer` names the funding outpoint and its balance and is signed; the proposal carries every member's answer (record 96); every member refuses unless **every** member's amount equals that member's own signed answer (CCL-14). So a close underpaying any one member by 1 sat is refused by every member, and the host's signed proposal against the member's signed answer is evidence a third party can check | 5, 6.2, 6.3, D15 |
| The INTERIM host: no close once its recovery has started, none proposed too close to its automatic start, and its automatic start not delayed by an unresolved close | 9 H40 items 8 and 9 |
| The journal points numbered MJ1 to MJ6 (member) and HJ1 to HJ4 (host), for the crash tests | 7.2, 7.3 |
| **Rotation's tier 2 shares this document** (L-2); a cooperative early leave is out of scope (L-3); the imported `factory_build_cooperative_close` is not used (L-6) | 1.1, D16 to D18 |
| S14 rewritten as the six scenarios the owner named, with satoshi-exact assertions, for the Slice 1.5 form, each with its design-2 counterpart; the signet milestone `s14` with the anchor swept back | 12.2, 12.3 |
| Vectors V-CL-6 (an attested 1-sat underpayment) and V-CL-7 (the host's sweep of its close output and the anchor) | 11 |
| Open point 2 closed by the owner: Slice 1.5 | 14 |

## Contents

0. The close in brief
1. Sources, and where we depart from them
2. Terms
3. The close transaction
4. Who proposes, and when
5. The member's checks (C40)
6. The messages and the signing round
7. States, restart and crash
8. After the close confirms
9. The host's side
10. Requirements on other specifications
11. Test vectors
12. Tests
13. Design decisions
14. Open points

---

## 0. The close in brief

- **One transaction, every signer.** The close spends the funding output by its key path, the MuSig2 aggregate of the host and every member, so it needs every one of them. One silent or refusing member means no close, and nothing changes: every transaction each member holds stays valid, and every unilateral path stays open (`exit.md` U-1, H-1, E-6, E-7).
- **What it pays.** Each member exactly its balance, the main output of its current commitment pair (`channel.md` 4.5: 0, or the balance raised to 330 sat), to its own `payout_script` (`exit.md` 3.4). The host the rest, less the fee and a 240-sat pay-to-anchor (P2A) output. No HTLC may be in flight.
- **Who pays the fee.** The host, from its share, at a rate it chooses at or above the factory's exit-fee rate R (term 32, default 0.1 sat/vB, register row 193). Above that, whoever wants it confirmed sooner bumps through the P2A anchor (the host also through its own output).
- **Who proposes, when.** The host only, while the factory is Live and before the end height E. A member's wallet signs on its own from the start of the move window (E_life); before that only with the person's approval, because an early close ends the service the member joined for.
- **The member's checks.** Its own rebuild; its own output exactly its balance, to its own payout script, once; no output it cannot account for; the shape, fee and size inside fixed bounds; the channel quiet; the funding unspent; the tip before E. Section 5, `safety-rule.md` C40.
- **The round.** A pause check (`close_check`, `close_answer`), then a one-tier, one-item signing round, purpose 4, on the messages of `messages.md` 7. From a member's first partial signature until the funding output is spent and buried, its channel takes no payment (C13).
- **The end.** Buried at the member's depth B, the close kills everything pre-signed on the funding output: tree, payouts, distribution transaction, commitments. The wallet records `exit_ended`, `ended_how` 6 `all_signed_close`, with the amount, and drops the factory's watches only then.
- **Two forms, one design** (3.1). **Slice 1.5 form:** INTERIM trees, no channel engine, nobody owed anything (the zero-balance gate), so the close pays the host alone; Slice 1.5 graduates only with it (owner, 2026-12-09; S14, 12.2). **Design-2 form:** balances, from Slice 2. The messages, round, records and checks are the same; only what b can be differs.
- **Every member checks every amount against its owner's word.** Each member's signed `close_answer` states its balance; the proposal carries them all; a member signs only if every member's amount equals that member's own signed answer (CCL-14). One member underpaid by 1 sat: every member refuses.

[MILESTONE-ONLY] MT-26, The zero-balance gate's INTERIM parts. Here: the Slice 1.5 form (INTERIM trees, the close paying the host alone). Real 1.0: the INTERIM branch retired; the design-2 re-run stays. Designed: `docs/design-2026-12/DESIGN-2-BUILD.md` 2.4.

## 1. Sources, and where we depart from them

**The designer** (order of authority: `docs/design-2026-12/SOURCES.md` 1). Topic 1242 post 1, "Inversion of Timeout Default" [S]: an exiting client "may cooperately exit with the LSP", by **cooperative signing** ("provide a signature for transactions that puts the transaction outputs along the path to its channel to an output controlled solely by the LSP `L`, without any `nLockTime`. … Once all clients of the timeout tree have cooperatively exited, the LSP can recover the funds directly from the confirmed funding outpoint") or by **private key handover**. The client first drains its channel ("the cooperative signing or private key handover can be done as a separate step after the client has drained its funds"), and the LSP "is very incentivized to provide assisted exit" (topic 1143 post 26 [S]). For cooperative signing he warns that "the client has to persistently retain the scalars behind the `R` shares … client bugs or attempts to recover from old backups … may cause the client to reuse `R`" (1242/1 [S]). Topic 1143 posts 12 and 15 [S]: once the LSP holds every client's key, it can close "with just a simple 1-input 1-output tx with a single signature".

**The implementations, as evidence only.** The imported upstream code builds a cooperative close: `factory_build_cooperative_close` and `factory_build_cooperative_close_unsigned` [C: `src/factory.c:5003-5089`; `factory.h:1285-1304`] spend the funding output by the funding aggregate's key path, version 2, nSequence 0xFFFFFFFE, lock time the current tip (anti-fee-sniping), to outputs the caller gives, with no anchor and no check of any amount; `factory_verify_close_sig` skips its check when the funding carries a script tree [C: `src/factory.c:2928-2943`]. Upstream's ladder closes with keys it extracted from departed clients [C: `src/ladder.c:180-217`], that is by key handover. superscalar.win's exhibition shows a live 127-client close (one input, 128 outputs, one aggregate signature) and an 8-client close by rotation (its signet exhibition, Exhibits 5 and 6, as read on 2026-12-06).

**Where we depart** (each also in section 13):
- **One transaction paying balances, not drain-then-sign.** We fold the designer's two steps (drain the channel, then sign the funds to the LSP) into one transaction that pays each member its balance on chain and the host the rest, signed by all at once. It is atomic without a PTLC, the member's check is local (its own output, exactly its balance), and it needs no key handover, which Gazpacho never does (`exit.md` 1.1). The designer's per-node cooperative signing (a subtree's members sign that node's output to the host) is partial cooperation, not specified here (open point 1).
- **The nonce warning is met by not persisting nonces.** Secret nonces live in memory only and are never recreated (`signing-round.md` 8); a restart answers the round with `round_abort` reason 3 and the host starts a new attempt. A member that restored from a backup signs no close at all (C12; 5, CCL-2).
- **The transaction's shape follows our tree rules, not upstream's:** version 3 (TRUC), nSequence 1, lock time 0, a P2A anchor (3).

**Rationale.** The designer's goal for the cooperative exit is that the LSP recovers its funds early and cheaply, and that a client never loses by cooperating. A single close paid at each member's balance meets both with one transaction and one check per member, and it is the shape every implementation already uses.

### 1.1 Rotation, early leave and the imported builder (L-2, L-3, L-6)

**Rotation's tier 2 shares this document (L-2).** `exit.md` E-3's tier 2 spends the old funding output into the new factory's funding output, and `docs/design-2026-12/LADDERING-DESIGN.md` 5.3 pays departing members in the same transaction: a superset of this close. The rotation specification MUST reuse, for its tier 2: section 3's transaction rules (version 3, one key-path input with nSequence 1, lock time 0, P2A last, fee from the host's share at least R, the size bound), with one more output kind, the new funding output, placed before the host's output; section 5's checks for every **departing** member (CCL-7, CCL-8, CCL-14 as written: exactly b to its payout script, attested); 6.1, 6.2 and 6.6 for the pause; 6.5's retry rule; 7 and 8. It adds what a close does not have: tier 1 (the new tree, its payouts and the opening channel states, `signing-round.md` 14.2) before tier 2, and, for each **moving** member, a check that no output pays it and that its b is carried as its opening balance in the tier-1 tree it already holds signed. The purposes stay separate codes (4 close, 5 rotation, `PROTOCOL.md` 10.5) because the round identifier, the tier count and the moving member's check differ; a close is exactly a rotation's tier 2 with no new funding output and every member departing. Decision D16.

**A cooperative early leave is not in this document (L-3).** (The leaf release (b′) is on the roadmap as a spec to write, and the assisted account closure after 1.0 (OD-11): `docs/SLICES.md` "The spare".) A close needs every signer and ends the factory. A member leaving by choice while the factory goes on would need either key handover (excluded, `exit.md` 1.1), a swap-out (an owner decision, open), or a spend of a subtree's output after the tree above it is on chain (partial cooperation, open point 1). Until one is decided the member leaves alone (`exit.md` U-1) or asks the host to publish (`close_request`, CH-21), and its departing output on the next rotation day (L-3 option (a)) is a rotation's tier-2 member output under the rules above. Decision D17.

[MILESTONE-ONLY] MT-27, No cooperative close of a channel's output; `close_request` answered by forcing. Here: no cooperative early leave. Real 1.0: early leave: pay out over Lightning (a), `close_request` with a cooperative answer (c1), a departing output at rotation (c2). Designed: `docs/full-scope/01-early-leave.md` 4.4.

**The imported builder is not used (L-6).** Gazpacho builds the close itself, as it builds its payouts (`exit.md` 3.4 rationale). The program MUST NOT call `factory_build_cooperative_close`, `factory_build_cooperative_close_unsigned` or `factory_verify_close_sig`: they build version 2 with nSequence 0xFFFFFFFE and lock time the tip, add no anchor, take outputs unchecked, and the verifier returns success unchecked when the funding has a script tree [C: `src/factory.c:2928-2943`, `:5003-5089`]. It MAY use the import's transaction primitives with every argument explicit: `build_unsigned_tx_with_locktime_v` with version 3, nSequence 1 and lock time 0 [C: `src/tx_builder.c:65-77`], and the BIP 341 sighash with the input's real nSequence, each checked byte for byte against V-CL-1 and V-CL-2. A code check (as `tools/check-signer-boundary.sh`) SHOULD list the three functions as forbidden. Decision D18.

## 2. Terms

| Term | Meaning |
|---|---|
| **Close** | The transaction of section 3: one key-path input, the funding output; one output per member owed something; the host's output; a P2A anchor last |
| **Close check** | The host's question to every member before a close round: pause, and say whether you can sign (`close_check`, 6.1). Named by `check_id` |
| **Close round** | A signing round of purpose 4 (`messages.md` 7; `PROTOCOL.md` 10.5): one tier, one item, every participant a signer |
| **Attempt** | One close round. Attempts of one close check share its `check_id`; each has its own `host_random`, so its own `round_id` |
| **b** | The member's balance for the close: the member's main output on its current commitment pair, `channel.md` 4.5: 0 when B_m = 0, otherwise max(B_m, 330). With no HTLC pending, both commitments of the pair carry the same value |
| **Owed** | As `safety-rule.md` 5: from the member's own records. For a close, owed is b. Under the zero-balance gate (`safety-rule.md` 12) nothing is credited, so b = 0 in an INTERIM factory |
| **Paused** | The channel takes no update: no HTLC added, no fee change. Entered at `close_answer` ready (in memory) and, durably, at the member's first partial signature for a close (C13). **Unpaused only when no attempt of any close check of the factory holds the member's partial signature unresolved** (not Dead, not Closed), and then only by `close_cancel`, `pause_ms`, a restart, or an Aborted attempt (R2; review B-M1) |
| **R** | The exit-fee rate, term 32, the proposal's record 30 of the factory's creation (`terms.md` 4.4) |
| **E, E_life, E_wd, T_dl, B** | As `exit.md` 2 and 4.3 |

## 3. The close transaction

Built by every party from the same inputs, never received (C1):

| Field | Value |
|---|---|
| Version | 3 (TRUC, BIP 431) |
| Lock time | 0 |
| Input | Exactly one: the factory's funding outpoint, nSequence 0x00000001, key path of the funding output (the BIP 86 key of the MuSig2 aggregate of the participant keys in order, `safety-rule.md` C1), one 64-byte signature, the default hash type, no annex |
| Member outputs | In participant order (participant 1 first), one for each member whose amount in the proposal is above 0: that amount, to that member's `payout_script` from the factory's creation proposal (`messages.md` 7.2 record 64). A member whose amount is 0 has no output |
| Host output | At most one, after the member outputs: the host's share, to the 34-byte P2TR script the proposal names (record 92 of the close profile, 6.3). Omitted when the share is below 330 sat; the share then goes to the fee |
| Anchor | Last: a P2A output (`OP_1 0x02 0x4e73`) of 240 sat |
| Fee | ⌈rate × V / 1000⌉ sat, rate the proposal's `close_feerate` (sat/kvB), V the close's signed virtual size, exact before signing (one key-path input) |
| Host's share | funding amount − Σ member amounts − 240 − fee |

The leaves' spare outputs never reach the chain in a close: their value is inside the host's share. What the spare is, and who pays in each way a member leaves (the close, rotation, forcing out, E, the leaf release, the assisted closure): `docs/design-2026-12/SPARE-LIQUIDITY.md` 7 (OD-16 (b), 2026-12-13).

**Size.** With k pay-to-taproot outputs (members with a balance, plus the host's), V = 68 + 43·k + 13 vbytes: 51 bytes of transaction and input, 43 per P2TR output, 13 for the anchor, 17 for the witness [R; V-CL-3]. TRUC allows at most 10,000 vbytes (BIP 431 [S]), so **k ≤ 230**: at most 229 members with a balance beside the host's output, or 230 with none. A close above 10,000 vbytes MUST NOT be proposed and is refused (CCL-11). A design-2 factory has at most 230 members (`safety-rule.md` C8), so the one case with no close is a 230-member factory where every member holds a balance and the host's share is at least 330 (13, D8; review A-N1).

**Lock time and sequence.** Lock time 0 makes the close final at once and gives one encoding (upstream's anti-fee-sniping tip would add a field to agree on). nSequence 1 is `safety-rule.md` C8's rule for every pre-signed transaction someone other than the member can complete ("every cooperative close"); it costs nothing, since the funding output is buried before any close (CCL-3).

**Who can spend what.** Every member output is the member's own key-path-only P2TR script (`exit.md` 3.4): no other key, no script path, no time lock. The close creates no shared output and nothing the host can take from a member, early or late. The anchor is anyone's, for its 240 sat only.

**Rationale.** Paying the payout script keeps one destination per factory: either the close or the end-date payouts pay it, never both, since both spend from the funding output (a payout's input exists only if the root kickoff confirmed, which the close's confirmation rules out). A restored wallet finds it by its ordinary gap-limit scan (`exit.md` 3.4). The 330-sat raise is the commitment's own (`channel.md` 4.5): the member is never paid less on the close than on its commitment. TRUC and a P2A keep the fee rules of the tree (`exit.md` 5): a fee child of at most 1,000 vbytes, one package, pinning bounded.

### 3.1 The two forms

| | **Slice 1.5 form** (INTERIM) | **Design-2 form** |
|---|---|---|
| Tree | The INTERIM tree as Slice 1.5 runs it: host-only timeouts below the root (`exit.md` 3.2), no payouts, no distribution transaction; the funding output itself has none | Design 2 (`exit.md` 3.1): payouts on every shared output, no host-only path |
| Channels | None: Slice 1.5 has no channel engine (`signing-round.md` 15) | One per member (`channel.md`) |
| b | 0 for every member (the zero-balance gate, `safety-rule.md` 12) | The current commitment's main output (`channel.md` 4.5) |
| Member outputs | None (every `close_amounts` entry 0; the factory has no `payout_scripts`) | One per member with b > 0, to its `payout_script` |
| The close | Host output and anchor only: funding − 240 − fee | As section 3 |
| CCL-4 (channel quiet) | Holds vacuously: no channel | As written |
| The competing ends | The host's INTERIM recovery (`exit.md` E-5, 6.8): its root kickoff kills the close | A member's or the host's tree step, the payouts and distribution from E |
| An Unfinished close | Wait: nothing is owed; it ends Dead when the host's recovery publishes the root kickoff, or Closed | An offer: leave now or wait (7.1) |
| What a member risks by signing | Nothing (owed 0, C4(a)); the checks still bind, so that one code path, checked on regtest now, carries balances later | Nothing beyond the pause (5, "Why this is safe") |

A member derives the form from its held tree's bytes (the profile of `safety-rule.md` 12, recorded at C11), never from a slice flag. For a design-2 factory that byte profile must also equal the tree form its saved, signed proposal's records give (`docs/design-2026-12/SOLO-TREE.md` 2); a disagreement refuses the factory and nothing is signed (2026-12-17, revssb M5).

### 3.2 The solo tree (2026-12-17)

For a factory whose saved proposal carries record 54 = 1 (`terms.md` 4.2b), the close is the design-2 form of 3.1, unchanged: it spends the funding output, pays each member b to its payout script and the host the rest, and voids the tree and every payout. Restated for this tree:
- **The form** is SOLO from both sources: the held bytes (`gz_tree_profile`'s SOLO profile) and record 54 of the saved proposal; any disagreement refuses (3.1's last paragraph).
- **The held tree** compared at CCL-1 to CCL-3 is the solo tree: no leaf kickoff, leaf transaction or spare; its "tree transactions" are the root and every node down to each last tree transaction.
- **"No tree transaction seen"** (C40) means no transaction of the held tree, the root included, in a block or a mempool the member watches. A sibling's commitment cannot appear before its last tree transaction confirms (`channel.md` CN-1b), so it implies one.
- **The channel's funding outpoint** for CCL-4 (channel quiet) and for b is `channel.md` CN-1a's.
- **A proposal carrying record 54 or 56** in purpose 4 is refused (reason 9), as for every tree-building record (`messages.md` 7.2).

## 4. Who proposes, and when

**The host proposes; a member does not.** A member that wants out alone leaves alone (`exit.md` U-1) or moves (`exit.md` E-2); it has no message asking for a close of the whole factory, which would bind every other member (13, D2).

**When the host may propose** (writer). Only while all of these hold: the factory is Live (C11) and its funding output is unspent, with no tree transaction of the factory in its view or its mempools; its counted tip is below E − 6; every member's channel is quiet (no HTLC pending, every revocation exchanged, no update outstanding); and no other round touching the funding output is in progress, except an earlier close attempt of the same close check (6.5). Typically this is in the move window, from E_life, for the members that do not move, or when every member is leaving.

**When the member's wallet signs** (reader). It answers a close check, and signs, only while its own counted tip T_dl is below E (CCL-3). Then:
- from E_life on, on its own, without asking the person, subject to its signing gate (below);
- before E_life, only if the person has approved a close of this factory (`local-api.md` 16.5, `POST …/close/approve`); otherwise it answers `close_answer` not ready, reason 3, and raises `close_offered`.

**The signing gate.** The close is signed with the member's factory key, so it needs the key port to hand that key to the close round (`local-api.md` 14.3). Under `member_signing = auto` the gate is always open. Under `at_join` or `when_unlocked` it is closed after the creation round; the member then answers not ready, reason 2 ("locked"), and raises `close_offered`. The person's approval with the passphrase (`POST …/close/approve`, kind A) opens a **close gate** scoped to this factory and its close rounds only, until the close check it was opened for ends (Closed, Dead, cancelled, or `pause_ms` passed with no proposal), the person withdraws, or the program stops (review B-L6). The approval itself (`close_approval`) stays, so before E_life a later check needs only the passphrase again under `at_join`, and nothing under `auto`.

**Honest wallets co-sign.** Under design 2 a member gives up nothing of value by co-signing a close that passes C40: it is paid b now; waiting for E would pay at least its capacity, but only because the host failed. The design relies on cooperation here (topic 1143 posts 12 and 15, topic 1242 post 1 [S]). A member wallet MUST NOT refuse a close that passes C40 from E_life on with its gate open, except at the person's explicit `close/decline`.

**Rationale.** The host carries the end date (`exit.md` 0) and the cost of not closing (H20), so it decides when; a close it never offers costs a member nothing. Signing before E_life ends the service early, which the member's terms did not promise, so that needs the person. From E the payouts are the member's exit (`exit.md` 6.1 `payout`): a close signed after E would race the member's own payouts for no gain to it.

## 5. The member's checks (C40)

These are `safety-rule.md` C40. The member (reader) runs them on `close_check` (CCL-1 to CCL-4, as far as no proposal is needed), on `round_propose` (all), and again on `round_all_nonces`, before it saves its exposure record and releases its partial signature (`signing-round.md` 6, step 5). Any failure: it sends nothing that signs, answers `round_abort` with the reason, and keeps its sets unchanged. Every value is computed from the member's own records and its own rebuild, never from the request. **Order** (review A-L3): CCL-1 to CCL-4, then CCL-7, CCL-9's INTERIM rule and CCL-14, then the rebuild (CCL-5, CCL-6), then CCL-8 to CCL-13; the first failure gives the reason.

| # | The member MUST refuse unless | Reason (`messages.md` 7.9) |
|---|---|---|
| CCL-1 | The factory is Live for it (C11), its seat's factory key is of its current restore epoch (C12), and it re-derives the factory's profile from its held set (design 2 or INTERIM, `safety-rule.md` 12) and finds the one recorded at C11 (`journal.md` `tree_profile`) | 9 |
| CCL-2 | The proposal's `purpose` is 4; its participants (factory and contribution keys, in order), funding outpoint, amount and script equal those of the factory's held tree exactly | 9 |
| CCL-3 | Its counted tip T_dl < E; the funding output is unspent in its trusted view and buried; no transaction spending the funding output is seen in any mempool except an earlier close attempt of 6.5; no tree transaction of the factory is seen; before E_life, the person's approval is recorded | 139 (approval), 140 (time or chain) |
| CCL-4 | It answered `close_answer` ready to this `check_id` **in this incarnation, and is still paused under it** (R1; reviews A-M1, B-M2, A-L6). And (design-2 form; in the Slice 1.5 form there is no channel and this part holds) its channel is quiet: no HTLC pending in either direction, both commitments at the same number with every revocation exchanged, no update outstanding, the channel not failed | 138 |
| CCL-5 | It rebuilt the close itself (section 3) from the proposal's amounts, `close_host_script` and `close_feerate`, the factory's held `payout_scripts`, and its held funding data; the round identifier it computes over that one item (key path, BIP 86 tweak, every participant a signer) equals the proposal's | 2 |
| CCL-6 | Version 3; lock time 0; exactly one input, the funding outpoint, nSequence 1; outputs exactly as section 3, in that order, the P2A of 240 sat last | 137 |
| CCL-7 | **Its own amount**: the proposal's amount at its own position equals exactly **b**, the main output of its current commitment pair (`channel.md` 4.5), read from its journal; under the zero-balance gate b = 0. A member in a factory that failed the gate while holding a balance does not reach this check: it answers not ready, reason 8, and leaves alone (`safety-rule.md` 12; review B-L1) | 137 |
| CCL-8 | **Its own output**: if b > 0, exactly one output pays its `payout_script`, with value b; if b = 0, no output pays it. No output pays any script it derives as its own except that one | 137 |
| CCL-9 | **No output it cannot account for**: every non-anchor output is exactly `OP_1 0x20 <32 bytes>` and at least 330 sat; the member outputs' scripts are the held `payout_scripts` of their members, pairwise distinct; the host's script is none of them; in an INTERIM factory every member amount is 0 | 137 |
| CCL-10 | **The fee**: the outputs plus the fee equal the funding amount; the fee is exactly ⌈`close_feerate` × V / 1000⌉, plus a host share below 330 when the host output is omitted; `close_feerate` is at least max(R, 100, its `min_tree_feerate`) and at most its rate ceiling (`safety-rule.md` C8 tree fee rate row) | 137 |
| CCL-11 | V ≤ 10,000 vbytes | 137 |
| CCL-12 | No other round touching the funding output is in progress for it (C10), except attempts of 6.5 whose member output (script and amount) is identical to this one's | 6 |
| CCL-13 | Its signing gate or close gate is open for this factory | 139 |
| CCL-14 | **Every amount attested.** The proposal's record 96 carries one `close_answer` per member, in participant order, each ready, naming this factory's funding outpoint and this `check_id`, signed by that member's contribution key (held since creation); its own verifies under its own contribution key and states its own b (it need not have kept the bytes: a restart loses nothing); and **every** member's `close_amounts` entry **equals** (neither more nor less) the `balance_sat` of that member's answer. In the Slice 1.5 form every answer's `balance_sat` is 0 | **141** (R4; reviews A-M3, B-M3) |

**The gate before balances** (second-opinion audit of #382, M-3; of the exit engine, F-cl-1; 2026-12-25; decision D-axfix-4). It exists only for MT-26's form of the close (section 0). In this build the member's wallet does not read b, or whether the channel is quiet, from its channel: both are fixed values (b = 0, quiet) while every factory is INTERIM and no member can hold a balance (`safety-rule.md` 12), and the close is signed with the factory key the key port hands out, outside the signer. So that those fixed values can never meet a real balance, the member MUST refuse while its wallet records any balance of its own in this factory: the channel part's record or the channel state the leave gate reads, whichever is larger; one satoshi counts. The channel part's record is read for every channel of the factory in whatever state it is saved in (a channel left inactive at a start is read from its saved state), and counts its balance and every payment in flight on it, whoever offered it: a payment on either side's latest state or an update still outstanding refuses even at balance 0 (the channel is not quiet), and so does a saved channel whose record cannot be read (fix round 1 of the reviews of #422). On `close_check` it answers not ready, reason 9, and logs `close-refused-balance-held` or `close-refused-payment-in-flight` with the amount, or `close-refused-channel-unreadable`. On `round_propose`, and again on `round_all_nonces`, it refuses before CCL-1 with reason 137, also when the proposal pays it exactly that amount. Nothing is built, saved or signed. The host is not held by this check (it pays from its own record, 6.2). The gate goes only in the change that makes CCL-7 read the real b: the list is M5's close gate in `docs/MILESTONE-PLAN.md` 9, and `tools/check-milestone-marks.py` refuses a build in which MT-26's marker stands and the refusals are gone. Tests: `test_close` (`test_ready`, `test_balance_held_at_proposal`), `test_node_close` (`test_balance_held_not_ready`, `test_balance_held_before_signing`, `test_balance_held_channel_part`, `test_balance_zero_signs`).

**What it does not check.** Whether another member's own answer is true: only that member knows its balance, and it checks its own (CCL-7). CCL-14 makes the host's proposal agree with what each member said; a member that lies about its own balance in its answer is refused by the host (its records differ, H40), not by the other members. The host's script and fee rate within the bounds above: the host's money. The host's share being "fair": the host's business.

**Why this is safe** (C3 to C5 with the close in the exposed set). The close pays the member exactly what it is owed, to a key only it controls: class C4(a), harmless, if it confirms. Signing it changes nothing in the held set: the tree, the payouts, the distribution transaction and the commitments stay valid while the funding output is unspent, so every exit the member had before signing, it still has (C3). While the close is unresolved the member's balance must not change, or the close would pay the old b: C13 keeps the channel paused (6.5). Once the close is buried, everything else on the funding output is dead (C4(d)). If it never confirms, the member is where it was, paused (section 7).

**Rationale.** Exactness both ways (not "at least b") catches a disagreement about the balance at once, and a host paying a member more than its balance is a host bug, which a member should not sign over. Checking every output's form and the size, though only its own output is the member's money, is what lets the member trust that the close it signs can relay: a non-standard output would leave it paused with a close that never confirms.

## 6. The messages and the signing round

### 6.1 `close_check` (518), host → member

Kind 518 of `PROTOCOL.md` 10.1's cooperative-close range. Scope: the factory's lobby scope, as the round messages.

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `funding` | 36 | Yes. The factory's funding outpoint |
| 4 | `check_id` | 32 | Yes. Fresh, random |
| 6 | `answer_due_ms` | `u32` | Yes. At most the terms' step timeout |
| 8 | `pause_ms` | `u32` | Yes. The longest the host asks the channel to stay paused before a proposal: at most 10 × the terms' step timeout |
| 240 | `sig` | 64 | Yes. Host's long-term key |

Member: verifies the signature and that `funding` is a factory it is Live in; runs CCL-1, CCL-3, CCL-4 (except the `close_answer` it is about to send), CCL-13 and the approval part of CCL-3; computes b. If they pass, it stops sending and accepting channel updates on that channel (paused, in memory), then answers ready. Otherwise it answers not ready with the first failing reason. A second `close_check` with a new `check_id` replaces the first while no close round of the first has a partial signature of this member out (otherwise 6.5 rules). **The same `check_id` may come again** (R1; reviews A-M1, B-M2): the host resends it to a member that restarted, or to every member before a new attempt. The member answers it afresh each time, idempotently: it runs the same checks, re-pauses (a member with a partial signature out is paused already), and signs a new `close_answer` stating its current b. A member with a partial signature out under that check states the same b, since its channel has been paused since; a member that restarted states its b now, which the host compares with `close_plan` (H40).

### 6.2 `close_answer` (520), member → host

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `check_id` | 32 | Yes |
| 3 | — | | Not used |
| 4 | `ready` | `u8` | Yes. 1 ready (paused), 0 not ready |
| 6 | `reason` | `u16` | When not ready: 1 a payment in flight or an update outstanding; 2 locked (signing gate closed); 3 not approved before E_life, or declined by the person; 4 restored (no current-epoch key, C12); 8 the factory failed the zero-balance gate while holding a balance: the member leaves alone (review B-L1); 9 its wallet records a balance of its own in this factory, which this build's close does not read from the channel: it signs no close (section 5, the gate before balances); 5 a tree transaction or a spend of the funding seen; 6 too late (T_dl ≥ E); 7 another round in progress |
| 8 | `balance_sat` | `u64` | Required when ready: b as the member computes it (0 in the Slice 1.5 form). **Binding** (draft 2): the proposal must carry this answer and pay exactly this amount (CCL-14); the member's own check against its journal is CCL-7 |
| 10 | `funding` | 36 | Yes. The factory's funding outpoint, so an answer cannot be replayed into another factory's close |
| 240 | `sig` | 64 | Yes. Contribution key |

Not ready ends nothing: the member stays unpaused and nothing is saved. The host learns who blocks the close. The member saves nothing for its answer: CCL-14 checks its own answer in record 96 by its signature and its amount against its b. After a restart CCL-4 needs a fresh answer in this incarnation, which the host obtains by resending the same `check_id` (6.1). Two signed answers of one member to one `check_id` stating different balances are the member's evidence against itself only if the channel was paused between them; the host keeps both and cancels (H40 item 9).

### 6.3 `round_propose` (64) with purpose 4: the close profile

`messages.md` 7.2's records, with these rules for purpose 4:

| Type | Field | Purpose 4 |
|---|---|---|
| 2 | `round_id` | Required: `messages.md` 7.1 over one item (index 0, `spent` the funding outpoint, the close's sighash, mode 0, `mode_data` the BIP 86 tweak, every participant a signer), `purpose` 4, `n_tiers` 1, `tier_sizes` [1] |
| 4 | `check_id` | Required: the close check the member answered ready to |
| 6 | `purpose` | 4 |
| 8, 10 | `terms_version`, `terms_digest` | Required: the factory's frozen values, unchanged since creation |
| 12, 14, 16 | `funding`, `funding_amount`, `funding_script` | Required: equal to the held tree's (CCL-2) |
| 20 | `participants` | Required: equal to the held tree's list (CCL-2). Bindings verify as at creation |
| 22 | `tier_sizes` | Required: [1] |
| 46, 48, 50 | `host_random`, `nonces_due_ms`, `sigs_due_ms` | Required, as 7.2 |
| 90 | `close_amounts` | Required: `u64` per member, participant order, the host excluded: exactly participants − 1 values |
| 92 | `close_host_script` | Required: 34 bytes, `OP_1 0x20 <32 bytes>`. Present also when the host's output is omitted (then unused) |
| 94 | `close_feerate` | Required: `u64`, sat/kvB |
| 96 | `close_answers` | Required (draft 2): every member's latest ready `close_answer` for this `check_id` (draft 3: an answer re-sent after a resent check replaces the earlier one), as its signed record bytes, in participant order, each length-prefixed (`u16`). Every member checks each (CCL-14) |
| 240 | `sig` | Required: host's long-term key |

Every other record of 7.2 (18 `funding_tx`, 24 to 44, 52 `spare_rule`, 64 `payout_scripts`) MUST be absent under purpose 4; a member refuses a purpose-4 proposal carrying one (reason 9). The payout scripts are the factory's, held since creation; they are not sent again. Records 66, 68, 94 and 96 are even: a member that does not understand them refuses.

### 6.4 The round

`signing-round.md` 6 and 7, with one tier and one item:
1. **Pause.** The host sends `close_check` to every member and waits for every `close_answer` ready, up to `answer_due_ms`. Any not ready, or silent: it sends `close_cancel` (6.6) and stops; no proposal.
2. **Propose.** The host saves its close plan (`journal.md` `close_plan`) and sends each member `round_propose` with purpose 4.
3. **Check, nonces.** Each member runs C40, saves `round_started` and `round_proposal` (rule S1), makes one fresh secret nonce in memory (`signing-round.md` 8), sends `round_nonces`.
4. **Distribute, sign.** On `round_all_nonces` the member runs C40 again, then saves in one batch its exposure record (purpose 4, `journal.md`) and the `round_partial_sigs` bytes, and only then sends them. **From this batch on, its channel is paused durably** (C13).
5. **Result.** The host verifies each partial signature, combines, verifies the final signature against the close's bytes, saves it, and sends `round_tier_result` (one final) and then `round_complete` to every member. It broadcasts the close at once; it does not wait for any member.
6. **Hold.** Each member verifies the final signature against the close it built, saves it (`round_signed`, and `close_status` held), and broadcasts the close itself (section 8). No `round_ack` is sent for purpose 4: nothing waits on it.

### 6.5 A failed attempt, and the next

Before any partial signature was released: the attempt fails as any round (`round_abort` reason 4 or the step's own); members Aborted; the host either proposes a new attempt under the same `check_id` (members still paused) or sends `close_cancel`.

After some partial signature was released: a member that released its own is **Unfinished** (`signing-round.md` 7), and the close of that attempt stays in its exposed set: the host, or anyone holding every partial signature, may still complete it. The member stays paused (C13). The host MAY propose a new attempt under the same `check_id`; the member signs it only if its own output, script and amount, is identical to the Unfinished attempt's (CCL-12): then whichever attempt confirms pays it b. The host's output and fee rate may differ (for example a higher fee); the anchor is fixed (CCL-6), and every member amount is the same in every attempt of one check (H40 item 2), which each member checks for its own (reviews A-N2, B-N3). Before attempt 2 the host resends the same `close_check` to every member, so CCL-4 holds for a member that restarted (R1). A member whose b would differ (it cannot, while paused) refuses with reason 6.

**Rationale.** This is creation's H11 rule turned around: a creation retry must move to a new outpoint, because an old tree on the same outpoint could pay differently; a close retry must stay on the same outpoint and pay the member the same, because an old close on that outpoint may still confirm.

### 6.6 `close_cancel` (522), host → member

| Type | Field | Size | Required |
|---|---|---|---|
| 2 | `check_id` | 32 | Yes |
| 4 | `reason` | `u16` | Yes. 1 a member not ready or silent; 2 a member refused the proposal; 3 the host withdrew; 4 a deadline passed |
| 240 | `sig` | 64 | Yes. Host's long-term key |

A member with no partial signature out on any unresolved attempt of any close check of the factory unpauses and resumes payments (R2; review B-M1). A member with one out stays paused (C13): a cancel is the host's word, not a proof that the attempt can never complete. A member also unpauses by itself when `pause_ms` passes with no proposal, or the round ends Aborted, under the same condition: never while one of its partial signatures is out on an unresolved attempt.

### 6.7 Reasons

New `round_abort` reasons, operation-specific (`PROTOCOL.md` 10.6), the close's: **137** the close's shape, amounts or fee fail C40 (CCL-6 to CCL-11); **138** the channel is not quiet (CCL-4); **139** not approved, or the gate is closed (CCL-3, CCL-13); **140** too late, or the funding is spent or a tree transaction is seen (CCL-3); **141** an amount differs from its member's signed `close_answer`, or an answer in record 96 is missing, for another check or factory, or badly signed (CCL-14; reviews A-M3, B-M3); **142** reserved. Reasons 2, 6 and 9 keep their meanings.

## 7. States, restart and crash

**Member, per close attempt** (the round's states of `signing-round.md` 7, then the close's own):

| State | Meaning | Leaves on |
|---|---|---|
| Paused (in memory) | Answered ready | Proposal → Checking; `close_cancel`, `pause_ms` passed, a restart → unpaused |
| Checking, Nonces sent | As `signing-round.md` 7 | Partial signature saved and sent → Signed; any failure → Aborted (unpaused only under R2: not while another attempt holds its partial signature unresolved) |
| Signed | Partial signature out; exposure saved; durably paused | Valid result → Held; step timeout, `round_abort` → Unfinished |
| Unfinished | Result missing | Valid result → Held; another attempt's close buried → Closed; the funding spent otherwise and buried → Dead; the unfinished deadline → 7.1 |
| Held | Holds the fully signed close | Broadcast at once and at every tip; buried → Closed; the funding spent otherwise and buried → Dead |
| Closed | The close is buried at depth B | Terminal: `exit_ended`, `ended_how` 6 `all_signed_close` |
| Dead | Something else spent the funding output and is buried (the root kickoff, another attempt) | Records kept, not consulted; the pause on this close ends; the factory continues by whatever spent the funding (`exit.md` U-2, or another attempt's Closed) |

### 7.1 A close left Unfinished

The unfinished deadline (the member's condition, `safety-rule.md` 4.1 rule 5) raises `round_unfinished` (`exit.md` 6.1). **Under design 2 the wallet does not leave alone automatically for it** (a change to `exit.md` 6.1's row, 13, D9): it raises `close_unfinished` and offers the person a choice, as for `host_silent`: leave now at a fee (`exit.md` U-1), or wait. Waiting costs nothing: the close, if it ever confirms, pays b; the payouts from E pay at least the capacity; the channel stays paused, so b cannot grow. It keeps asking for the result (`round_status_request`) at every reconnect, and a later result is accepted. Under INTERIM rules (nothing owed) it waits.

### 7.2 Restart and crash, member

Every step's durable effect comes from the journal batch named; nothing else is assumed to survive.

| Crash after | On restart |
|---|---|
| **MJ0** `close_answer` ready, nothing saved | Unpaused (R2 permitting); answers the host's resent check afresh (R1). A proposal under the old answer fails CCL-4; nothing is signed |
| **MJ1** `round_started` and `round_proposal` saved (one batch), nonce sent or not | Secret nonce gone: the attempt is answered only with `round_abort` reason 3 (`messages.md` 7.2); Aborted; unpaused only under R2; it answers the resent check afresh and signs the next attempt (R1) |
| **MJ2** The exposure-and-partials batch confirmed, before or after the send | Signed: durably paused; resends the saved `round_partial_sigs` bytes after `hello`, then `round_status_request` (rule S3) |
| **MJ2b** The result received, before `round_signed` confirmed | Signed or Unfinished: asks again (`round_status_request`); the host's saved result comes back |
| **MJ3** `round_signed` and `close_status` 1 held saved (one batch) | Held: broadcasts the close at start, rearms the watches of section 8 |
| **MJ4** `close_status` 2 sent (before the first broadcast), and **MJ5** 3 seen or 4 confirmed | Held: rebroadcasts at every tip |
| **MJ6** Burial: before the batch of `close_status` 5, `exit_ended` and the bundle's removal, or after it | The watch engine finds the funding output spent by the held close, buried: writes that batch once (8); after it, nothing is left to do and the factory shows `ended` |

### 7.3 Restart and crash, host

| Crash after | On restart |
|---|---|
| `close_check` sent, before `close_plan` | Nothing saved, so nothing to cancel: the members unpause at `pause_ms` (R2 permitting); the host may start a new check (review B-L2) |
| **HJ1** `close_plan` and `round_started` saved, before any partial signature collected | Its own secret nonce is gone (memory only), so that attempt can never complete: it first sends `round_abort` for it (members go Aborted, or stay Unfinished if their partial is out; review B-L3), resends the same `close_check`, then proposes a new attempt under the same `check_id` with the same member amounts (H40) |
| Some partial signatures collected | The same: `round_abort`, the check resent, a new attempt with identical member outputs, so each member's CCL-12 passes; members with partial signatures out sign it |
| **HJ2** `round_signed` (the final signature) saved | Sends the saved `round_tier_result` and `round_complete` to every member again, and broadcasts the close |
| **HJ3** `close_status` 2 sent, before or after the broadcast | Rebroadcasts at every tip; bumps by its own output or the anchor as it chooses |
| **HJ4** Burial, before or after the batch of `close_status` 5 and `exit_ended` | Writes that batch once; the factory `ended`, `all_signed_close`, `host_sat` recorded |

**Paused across a restart.** A member whose journal holds a purpose-4 `exposure` record of an unresolved attempt is paused from its first step after a restart, before any channel message is answered (C13, R2).

**Rationale.** Secret nonces are never saved, by `signing-round.md` 8 and in answer to the designer's warning about reused `R` after a backup (1242/1 [S]). So a crash before the partial signature always ends that attempt; the identical-output rule of 6.5 lets the next attempt finish the job without any member risking two different closes.

## 8. After the close confirms

**Broadcasting and fees.** The host broadcasts first (6.4 step 5); every member that holds the close broadcasts it too, at once and at every new tip until it is buried, to every right-network server (`exit.md` 6.2). The fee is the host's, already in the close at `close_feerate` ≥ R. A server that refuses the close alone at that rate gets it as a one-parent-one-child package with the anchor-only child (`exit.md` 5.2), which a member sends; a member pays a further fee from its own coins only at the person's request (`local-api.md` 16.4, speed-up). The host, which benefits most, bumps by its own output or the anchor.

**What is watched, and until when.** From its first partial signature, the member watches the funding output for its spender (already armed since Live, `exit.md` 8), the close's txid (every attempt it signed), and, unchanged, everything it watched before: its path, the channel output, its penalty duty (at least once per watch interval, `exit.md` O-1), and from E the payouts (`exit.md` 6.4). Seen spending the funding output, the close is class S6 (`exit.md` 8): recorded, nothing to sweep.

**At burial** (the close at depth B in the trusted view, `exit.md` 4.6): no transaction pre-signed on the funding output can confirm any more. The root kickoff, every tree transaction, every payout, the distribution transaction and every commitment of the factory spend the funding output or descend from it [R]. The member, in one batch:
- writes `close_status` buried and `exit_ended` with `ended_how` 6 `all_signed_close` and its amount (b, or 0 when it had no output);
- marks the channel closed (no further commitment, no revocation, no update);
- drops every watch of the factory but the payout script's own output, which the on-chain wallet now owns;
- removes the factory's records from the bundle (`storage-encryption.md` 8.7), so the watcher stops;
- tells the tower nothing new; the factory's blobs simply never match again (`watchtower.md`).
The penalty records and the held tree stay in the journal, not consulted.

**A Held member's own exit triggers** (review A-L5). While the member holds the signed close and the funding output is unspent, a trigger of `exit.md` 6.1 (`host_silent`, `round_unfinished`, `host_fault`, `user`) is answered first by pushing the close: rebroadcast, the anchor-only child where a server refuses it alone, and a speed-up from the member's coins at the person's request. It leaves alone (publishing the root kickoff, which kills the close) only if a payment date needs it, or, in the design-2 form, if the close cannot be buried before E; in the Slice 1.5 form never for the close's sake (nothing is owed). The `user` trigger still leaves alone when the person insists, after being shown that the close pays the same b for no fee.

**Not before burial.** Until then every duty stays, including after a reorganisation removed the close. A close not buried by E is overtaken by the member's own 6.4 at E (the distribution transaction or the payouts), unchanged: whichever confirms, the member receives at least b (13, D12).

**Rationale.** Burial is the one point at which the funding output's spend is treated as final everywhere else in Gazpacho (`exit.md` 4.6); a watcher that stopped at the first confirmation would drop the penalty duty while a reorganisation could still bring the tree back.

## 9. The host's side

**H40. The cooperative close** (proposed, a host rule; `safety-rule.md` 10). The host's software:
1. proposes only as section 4 allows, and only after every member answered ready to the same `check_id`;
2. takes each member's amount from its own record of that member's current commitment pair, `channel.md` 4.5, saved in `close_plan` before the proposal; every attempt of one close check uses the same member amounts;
3. stops forwarding to and from every paused channel from its `close_check` until `close_cancel` or the close's end;
4. chooses `close_feerate` ≥ R (default R, the owner's 0.1 sat/vB rule) and a fresh host script from its wallet's receive chain through the single allocator (`exit.md` 3.4, as `exit_destination`);
5. broadcasts the close as soon as it holds the final signature, sends the result to every member, and keeps the close confirming (H7's fee reserve covers its anchor child);
6. after a failure with partial signatures out, retries only with identical member outputs (6.5), or stops; it MUST NOT resume payments on a channel whose member has a partial signature out on an unresolved close;
7. (design-2 form) treats a close not buried by E as lost to the payouts (H20): it starts its close checks early enough to bury the close before E, and starts H6's forcing for any member that would not sign;
8. (Slice 1.5 form) proposes only while its tip is below its automatic recovery start (`exit.md` 6.8, E − 5 − A) less B + 2, and never once its recovery has started (`exit_started`); its automatic start is **not** delayed by an unresolved close: the root kickoff it publishes then kills that close (members record it Dead) and the recovery runs as `exit.md` E-5;
9. before every attempt after the first, and to any member that restarted, resends the same `close_check` and waits for a fresh ready answer; puts each member's latest answer in record 96; cancels the check if a fresh answer's b differs from `close_plan` (R1);
10. refuses its own proposal unless every member's amount equals both its own record and that member's ready answer (CCL-14); a member whose answer differs from the host's records is answered `close_cancel` reason 2, and the evidence (the member's signed answer, the host's record) is kept.

**Rationale.** H6 says the host forces "if m has not moved, left or co-signed a close": this is the close it means. A host that fails H40 hurts its own liveness, never a member's money: C40 is the member's protection.

## 10. Requirements on other specifications

Made in this pull request:

| Document | Change |
|---|---|
| `exit.md` | E-1 points here; 6.1's `round_unfinished` row under design 2 for a close (7.1); S6 names the close; open point 12 points here and to open point 1 below |
| `safety-rule.md` | C40 (section 5); C7's one-tree rule bound to creation rounds; C10's exception for close attempts (6.5); C13 restated (the pause); section 5's close row; H40 (9) |
| `signing-round.md` | 5 and 10: the close's tier and completion point here |
| `messages.md` | Kinds 512, 514, 522; `round_propose`'s close profile (6.3); reasons 137 to 142 |
| `journal.md` | `close_plan`, `close_status`, `close_approval`; `exposure` and `round_signed` for purpose 4 |
| `local-api.md` | The factory's `close` object and `closing` state; `GET …/close`, `POST …/close/approve`, `…/close/decline`; the host's `POST …/close/preview` and `POST …/close`; attention `close_offered`, `close_unfinished`; activity `close_signed`, `close_confirmed` |
| `PROTOCOL.md` | 10.1 kinds 518 to 522; 10.5 purpose 4 specified (draft); 10.6 reasons 137 to 142; 5's row |

Not made here, owed: the vectors of section 11 in `tools/spec-vectors.py` section CL; the program switches of 12.2.

## 11. Test vectors

Computed by hand [R]; owed to `tools/spec-vectors.py` section CL [V], which wins over this text when it disagrees.

**V-CL-1. A design-2 close, T1-4, R = 100 sat/kvB.** Funding 804,835 (`exit.md` X13). Balances: m1 B_m = 30,000; m2 12,345; m3 0; m4 200. So b = 30,000, 12,345, 0, 330 (raised). `close_amounts` = [30,000, 12,345, 0, 330]; `close_feerate` 100.
- Outputs: m1 30,000; m2 12,345; m4 330; host 761,894; P2A 240. k = 4, V = 68 + 172 + 13 = 253 vbytes; fee ⌈25.3⌉ = 26.
- Sum: 30,000 + 12,345 + 330 + 761,894 + 240 + 26 = 804,835.
- Unsigned bytes, txid and sighash: owed (they need the vector's keys and scripts).

**V-CL-2. The zero-balance close (INTERIM, Slice 1.5's S14).** Every b = 0. Outputs: host F − 253, P2A 240. k = 1, V = 124, fee 13 at 100 sat/kvB. With Slice 1.5's run-1 funding of 82,811: host 82,558.

**V-CL-3. Size.** V = 68 + 43·k + 13. k = 230: 9,971 vbytes, accepted. k = 231: 10,014, refused (CCL-11). So 229 members with a balance and the host's output, or 230 members and no host output, fit; 230 members with a balance and a host share above 330 do not.

**V-CL-4. Refusals**, each on V-CL-1 with one change, as m1 (except where named), each refused with the reason shown and nothing signed:
| Change | Reason |
|---|---|
| m1's amount 29,999, or 30,001 | 137 |
| m4's amount 200 (not raised), as m4 | 137 |
| m1's output to another script; a second output to m1's script; the host's script equal to m2's payout script | 137 |
| No anchor; anchor 330; anchor not last | 137 |
| Version 2; lock time E; lock time 1; nSequence 0xFFFFFFFE; a second input | 137 |
| `close_feerate` 99 with R = 100; or above the member's ceiling | 137 |
| A fee one satoshi off its rule (with the host output adjusted to keep the sum) | 137 |
| 230 member outputs and a host output | 137 |
| An HTLC pending on m1's channel | 138 |
| T_dl = E; the root kickoff in a mempool | 140 |
| Before E_life with no approval; gate closed | 139 |
| Record 18 `funding_tx` present | 9 |
| A second attempt with m1's amount changed while m1's first is Unfinished | 6 |

**V-CL-6. An attested 1-sat underpayment.** V-CL-1 with m1's signed answer `balance_sat` 30,000 and `close_amounts`[m1] = 29,999 (the host's output 761,895). m1 refuses by CCL-7 (reason 137), the first failing check in the order of 5; m2, m3 and m4 refuse by CCL-14 (reason **141**, draft 3, R4); no partial signature exists. The Slice 1.5 form's counterpart (no member is owed anything there, so no member can be underpaid; decision D19): m1's signed answer 0 and `close_amounts`[m1] = 1, or 330: every member refuses with 131, m1 by CCL-7 and the others by CCL-9's INTERIM rule, which runs before CCL-14, all before any rebuild (the factory has no payout script to pay it to).

**V-CL-7. The host's sweep after the Slice 1.5 close** (the signet milestone, 12.3). Inputs: the close's host output 82,558 (P2TR key path) and its P2A 240 (empty witness); one P2TR output to the host's wallet. Size 135 bytes without witness, witness 69 weight units: 609 weight, V = 153; fee at 100 sat/kvB ⌈15.3⌉ = 16; output 82,782. So of the 82,811 funded, 82,782 return to the host's wallet and 29 are fees (13 + 16) [R].

**V-CL-5. The raise.** m4 at B_m = 200 is paid 330; the host's output is 130 sat less than with m4 at 200, as on m4's commitment (`channel.md` 4.5's `topup`).

## 12. Tests

Every test asserts outcomes: amounts to the satoshi in each payout script and in the host's output, txids, who can spend what; and an independent chain ledger (`tools/chain-ledger.py`) accounts every satoshi of the funding.

### 12.1 Unit and simulator

| # | Test | Passes when |
|---|---|---|
| T-CL-1 | The honest close, V-CL-1 | Each member's payout script holds exactly b (30,000; 12,345; none; 330); the host 761,894; fee 26; anchor 240; the members' `exit_ended` is 6 with those amounts; the root kickoff, a payout and the distribution transaction are each refused by the node as spending a spent output |
| T-CL-2 | Every row of V-CL-4 | The reason shown; no partial signature; the exposure set unchanged; after `close_cancel` the channel pays again and the balance is unchanged |
| T-CL-3 | A member silent at `close_check` | No proposal; `close_cancel`; every channel unpaused; balances unchanged; that member leaves alone afterwards (U-1) and gets its balance |
| T-CL-4 | A member silent after the nonces (no partial out) | Others Aborted and unpaused; nothing exposed |
| T-CL-5 | A member silent after others' partial signatures | Those members Unfinished and paused; a payment to them is refused; the host's second attempt with identical member outputs is signed by them and confirms: each paid exactly b; a second attempt with one of their amounts changed is refused (reason 6) |
| T-CL-6 | The host withholds the result, all partials collected, then broadcasts late | The members' outcome is exactly b; if one left alone in between, the root kickoff and the close race and the member ends with at least b either way |
| T-CL-7 | The host never broadcasts a close the members hold | A member broadcasts it; buried; each paid exactly b |
| T-CL-8 | Crash at every row of 7.2 and 7.3 | Each restart as the table says; at the end every member paid exactly b, or nothing signed and nothing changed |
| T-CL-9 | The close unconfirmed at E (design 2) | Members publish the distribution transaction at E; whichever confirms, each member ends with at least b (exactly b by the close; 201,142 or 201,143 by the distribution, `exit.md` X12) |
| T-CL-10 | A reorganisation of depth B − 1 removing the close: (1) the same close mined again; (2) the root kickoff confirmed in its place (R3; reviews A-M2, B-M4) | (1) Watches and bundle armed and the penalty duty kept throughout; at depth B the watches drop and `exit_ended` is written once. (2) Every party records the close Dead (`close_status` 6); no `exit_ended` `all_signed_close` is ever written; the member follows U-2 and, design-2 form, penalises a revoked host commitment published after the replacement, ending with at least b by the ledger (exactly: the commitment's member output, or the penalty's sweep, less its fees) |
| T-CL-11 | A restored member | Answers not ready, reason 4; no close; the host falls back to H6 |
| T-CL-12 | `at_join` member, gate closed | Not ready, reason 2; `close_offered`; after `close/approve` with the passphrase it signs the next check |
| T-CL-13 | Before E_life | Without approval: not ready, reason 3; with it: signed and paid exactly b |
| T-CL-14 | A revoked host commitment offered after the close is buried | The node refuses it (its tree is dead); the member's ledger is unchanged |
| T-CL-15 | 229 members with balances and the host (k = 230) | Proposed, signed and relayed: V = 9,971 |
| T-CL-16 | INTERIM factory, a member amount 1 | Refused by every member with 137: m1 by CCL-7, the others by CCL-9's INTERIM rule, which the order of 5 runs before CCL-14; with all amounts 0 the close pays the host F − 253 |
| T-CL-8b | Design-2 form: m3 crashes at MJ1 while m1, m2 and m4 have partial signatures out on attempt 1 (R1; reviews A-M1, B-M2) | The host resends the same `close_check`; m3 answers afresh with the same b; attempt 2 under the same `check_id` is signed by all four; it confirms; each payout script holds exactly V-CL-1's b; no member ever unpaused |
| T-CL-17 | V-CL-6 from the seats of m2, m3 and m4: `close_amounts`[m1] = 29,999, then 30,001, against m1's signed 30,000 (R4; reviews A-M3, B-M3) | m2, m3 and m4 each refuse with **141**; m1 refuses with 137 (CCL-7); no `exposure` record anywhere; the honest proposal then pays exactly 30,000, 12,345, none and 330, the host 761,894. Also: m2's answer missing from record 72, replaced by its answer to an older `check_id` or to another factory, or with one bit of its signature flipped: m1, m3 and m4 refuse with 141 |
| T-CL-18 | m1 Unfinished on attempt 1 (partial out), Aborted on attempt 2 (crash at MJ1, or another member's abort), then `close_cancel` (R2; review B-M1) | m1 stays paused: an incoming payment of 5,000 is refused; when the host completes attempt 1, m1's payout script holds exactly its old b (30,000), not 35,000 lost |

**Which slice runs them** (review A-L9). Every T-CL row runs in Slice 1.5 in the simulator, the b > 0 rows (T-CL-1, -2, -5 to -9, -8b, -15, -17, -18) on synthetic journals holding channel states, so the code shipped in Slice 1.5 is tested on its b > 0 branches; their regtest counterparts are the RD2-14 rows (Slice 2).

Mutants of the changed lines once code exists: **CCL-14 removed; CCL-14's equality weakened to ≤ or to ≥** (R4); CCL-4's "in this incarnation, still paused" dropped (R1); the unpause allowed while a partial is out (R2); the watches dropped at the first confirmation (R3); each CC check removed or off by one (amount ±1, 329 for 330, V ≤ 10,001, rate ≥ R − 1, nSequence, lock time, output order), the pause not entered or lifted early, the identical-output rule of 6.5 dropped. Each must make a test above fail.

### 12.2 S14 on regtest (Slice 1.5 form; each with its design-2 counterpart)

**The owner's decision (2026-12-09): the cooperative close is part of Slice 1.5, which graduates only with S14 passing.** Common ground for every scenario: host + 3 on T1 with `channel_sat` 10,000 (`docs/SLICE-1.5-PLAN.md` 1.5), funding **F = 82,811** [M: Slice 1.5 run 1], depths 1, 2, 2, E = begin + 180, regtest with two nodes as two operators, every party its own process, the independent ledger (`tools/chain-ledger.py`) from the host's coin. The members approve the close (`close/approve`, the close is before E_life) unless a scenario says otherwise. "Exactly" means to the satoshi.

The honest close's numbers (V-CL-2): one input (the funding outpoint, nSequence 1), version 3, lock time 0, V = 124; outputs **host 82,558** to the script in `close_plan`, **P2A 240**; **fee 13**. 82,811 = 82,558 + 240 + 13.

Program switches (test builds only, P6-style): `--test-close-amount M=X` (host proposes X for member M), `--test-close-stop-after-nonces` (a member exits after sending its nonce), `--test-crash-at MJ1`…`MJ6` and `HJ1`…`HJ4` (SIGKILL just after that batch is confirmed), `--test-close-hold` (the host, and with `--test-close-no-broadcast` the members, hold the signed close unbroadcast), `--test-close-force-propose` (the host proposes past its own refusal), `--test-close-refuse` (a member refuses the proposal with `round_abort` 1, before its nonce); for S14e(2) `--test-close-drop-answer`, `--test-close-stale-answer`, `--test-close-bad-answer`, `--test-close-skip-h23` (host) and `--test-close-answer-balance` (member).

| # | Scenario | Steps | Passes when (every amount exact) |
|---|---|---|---|
| **S14a** | All sign and close | Live; the host's `close/preview`, then `close`; one check, one attempt | Preview: members 0, 0, 0; host 82,558; fee 13; anchor 240; V 124. The close's txid is the same at all four parties and equals the preview's. Mined; at depth B every member shows `ended`, `ended_how = all_signed_close`, amount 0, its bundle empty and its watches dropped; the host shows `host_sat` 82,558. Both nodes refuse the root kickoff from any member's held tree (input spent). The host never wrote `exit_started`. Ledger: F = 82,558 + 240 + 13, and the funding output is spent once, by the close |
| **S14b** | A member refuses | (1) m2's person declines (`close/decline`); (2) again, with m2 refusing the proposal (`--test-close-refuse`: m2 answers `round_abort` 1 before its nonce) | (1) m2 answers not ready, reason 3; the host sends `close_cancel` reason 1 and no `round_propose`: no party holds a purpose-4 `round_started`. (2) The host aborts the attempt; m1 and m3 erase their nonces and are Aborted; no purpose-4 `exposure` record exists at any member, and both are free to sign the next check. In both, no close exists; the factory then ends by the host's INTERIM recovery exactly as S1: 82,811 = 17 + 240 + 26 + 82,528 |
| **S14c** | A member goes silent mid-round | m3 with `--test-close-stop-after-nonces`; m1 and m2 send their partial signatures (MJ2) | m1 and m2 are Unfinished (`close.state = unfinished`, `payments_paused`); the host holds no final signature. (1) m3 restarted: it answers the attempt with `round_abort` reason 3; the host's second attempt under the same `check_id` pays the same outputs (none to members, host 82,558, fee 13), so its close has **the same txid** as attempt 1's; m1 and m2 sign it (CCL-12); it confirms; every number as S14a. (2) m3 never returns: m1 and m2 stay Unfinished, record nothing owed, and when the host's automatic recovery publishes the root kickoff they record the close Dead (`close_status` 6); the factory ends as S1, with S1's exact numbers |
| **S14d** | A crash at every journal point | One run per point: m1 at MJ0, MJ1, MJ2, MJ2b, MJ3, MJ4, MJ5, MJ6, the host at HJ1 to HJ4 (`--test-crash-at`), each restarted at once (review A-L8) | MJ0: m1 answers the resent check afresh; the close completes. MJ1: m1 answers `round_abort` 3, then the resent check (R1); a second attempt closes. MJ2: m1's resent `round_partial_sigs` are byte for byte the saved ones; attempt 1 closes. MJ2b: m1 asks again and gets the saved result. MJ3: m1 broadcasts the held close at start. MJ4, MJ5: the same txid rebroadcast, never a second. MJ6: exactly one `exit_ended` record. HJ1: `round_abort`, the check resent, a new attempt with identical outputs closes. HJ2: the host resends the saved result and broadcasts. HJ3, HJ4: one broadcast txid, one `exit_ended`. In every run: S14a's ledger exactly, and no member journal names two different closes of the factory that are not Dead |
| **S14e** | The host underpays one member and every member refuses | (1) `--test-close-amount m1=1` (Slice 1.5 form: nobody is owed anything, so the nearest case is a member output its owner did not attest, D19). (2) **Only CCL-14 can refuse** (every amount 0, so CCL-7 and CCL-9 pass; R4, review B-M3): m2's answer left out of record 96 (`--test-close-drop-answer m2`); replaced by its answer to an older `check_id` (`--test-close-stale-answer m2`); one signature bit flipped (`--test-close-bad-answer m2`); m1 answering `balance_sat` 1 (`--test-close-answer-balance 1` on m1) with the host's own records check skipped (`--test-close-skip-h23`). Then an honest proposal | (1) Every member refuses with 137: m1 by CCL-7, m2 and m3 by CCL-9's INTERIM rule (order of 5). (2) In the first three cases m1 and m3 refuse with **141**; in the last, m1, m2 and m3 all refuse with **141** (m1 because its own answer does not state its b). No purpose-4 `exposure` anywhere; no transaction. The honest proposal then closes exactly as S14a. **Design-2 counterpart RD2-14e** (T1-4 with V-CL-1's balances, from Slice 2): `close_amounts`[m1] = 29,999 against m1's signed 30,000; m1 refuses with 131, m2, m3 and m4 with 141; the honest proposal pays exactly 30,000, 12,345, nothing and 330, the host 761,894, fee 26, anchor 240 |
| **S14f** | A close racing a unilateral step already on chain | (1) m1 leaves alone (S2's command): its root kickoff is mined; then the host previews a close. (2) The close signed and held (`--test-close-hold`, members `--test-close-no-broadcast`); m1's root kickoff sent to node A and mined there; then the close broadcast. (3) The nodes disconnected (`setnetworkactive false`); the close sent to node B and m1's root kickoff to node A; node B mines a block; the nodes reconnected (review B-L5) | (1) The preview fails `tree_on_chain`; with `--test-close-force-propose` every member refuses with 134. (2) Both nodes refuse the close (input spent); every party records it Dead (`close_status` 6); the factory goes on as S2 and S1, with their exact numbers. (3) The close confirms: S14a's ledger exactly; when node A receives node B's block, the root kickoff leaves its mempool as a conflict; m1's held root-kickoff step is recorded dead; m1's exit records its root-kickoff step dead and ends `all_signed_close`, amount 0 |

| **S14g** | The close reorganised (R3; reviews A-M2, B-M4) | Two nodes as S14f. (1) The close mined on node B to depth B − 1; `invalidateblock` on its first block at both nodes, then the same close mined again to depth B. (2) The close signed and broadcast to node B only, mined there to depth B − 1 with the nodes disconnected; m1's root kickoff mined on node A to depth B + 1; the nodes reconnected, so node A's longer chain wins | (1) Throughout: every member's watches and bundle present (`GET …/close` never `buried` before depth B; the bundle file still holds the factory); at depth B of the second mining exactly one `exit_ended` `all_signed_close` per party; S14a's ledger. (2) Every party records the close Dead (`close_status` 6); no `exit_ended` `all_signed_close` is ever written by anyone; the factory goes on as S2 (m1's path) and S1 (the host's recovery) with their exact numbers. **Design-2 counterpart RD2-14g**: after (2) the host publishes a revoked commitment of m2's channel; m2's watcher penalises it and m2 ends with at least its b by the ledger |

Regtest: about 2 minutes per scenario, S14d about 25 minutes for its twelve runs, S14g about 4 minutes. **Design-2 counterparts RD2-14a to RD2-14f** (`DESIGN-2-BUILD.md` 4.2) run the same steps on T1-4 with V-CL-1's balances once the channel engine is in (Slice 2): each member's payout script holds exactly b and the host exactly V-CL-1's 761,894; in RD2-14c the Unfinished members refuse a payment while paused; in RD2-14f (2) the members then go on to E and the payouts (`exit.md` E-7); RD2-14c(1) asserts that the restarted m3 answers the resent check, signs attempt 2, and every member is paid exactly b (R1).

### 12.3 Signet milestone `s14`

One case, for `tools/signet-milestones.py` (`s14`, host + 3, fund 100,000 as `s1`) and `docs/runbooks/slice-1.5-signet.md`. After S12 (which servers take a 0.1 sat/vB TRUC transaction alone; otherwise a member sends the close as a package with the anchor-only child).
1. The host's coin of 100,000 funds F = 82,811 (change 17,173, fee 16, as run 1 [M]); every party Live at B.
2. Every member approves; the host closes as S14a: outputs 82,558 and 240, fee 13.
3. At depth B the host sweeps its close output **and the P2A** back to its wallet in one transaction (V-CL-7): 82,782, fee 16.
4. Passes when the close's txid and outputs equal the preview's, every member ends `all_signed_close` with 0, and the record shows, on the **alone** path, 100,000 = 17,173 + 82,782 + 16 + 13 + 16: every coin back to the host's wallet but 45 sat of fees.
5. **The package path** (review B-L4): if no server takes the close alone at 0.1 sat/vB, a member sends it with the anchor-only child, which spends the P2A and pays its 240 sat as fee; step 3 then sweeps the host's output alone (one key-path input, one output: V = 111, fee 12, output 82,546). The record then shows 100,000 = 17,173 + 82,546 + 16 + 13 + 240 + 12.
6. **A P2A taken by a stranger** (review A-N3): if anyone else spends the 240-sat P2A first, step 3 sweeps the host's output alone as in step 5, and the record shows the 240 sat as taken by another party. The funds record names which of the three paths ran, with every txid. Each movement goes in the funds record. Capital about 82,811 sat for about an hour (burial, the close, burial).

## 13. Design decisions

- `[DEVIATION] D1 One close paying balances, not drain-then-sign — designer 1242/1: the client drains its channel, then signs the path's outputs "to an output controlled solely by the LSP", or hands over its key; 1143/26: assisted exit by PTLC and key handover — options: (a) one all-signed close paying each member its balance on chain; (b) drain over Lightning, then sign everything to the host; (c) key handover — (a): atomic without a PTLC, a local exact check per member, no key handover (exit.md 1.1), and the shape upstream and superscalar.win already run — revisit with rotation (M4) and partial cooperation (open point 1).`
- `[OPTIONS] D2 Who proposes — designer: the LSP offers, the client initiates its own assisted exit — options: host only; a member's request message — host only: the close binds every member, a member already has leave-alone and moving — revisit if the interface needs "close this factory now" for a host's whole group.`
- `[OPTIONS] D3 When a member signs — exit.md E-1 said "before host_force_by", no member rule — options: any time Live; only in the move window; from E_life on its own, before only with the person's approval — the last: an early close ends promised service, a late one races the member's own payouts; refuse from E — revisit with the owner's view of early closes.`
- `[OPTIONS] D4 The amount — safety-rule.md 5: "the balance" — options: exactly b; at least b — exactly b, with channel.md 4.5's raise to 330: catches every disagreement; the member never gets less than on its commitment — revisit never.`
- `[OPTIONS] D5 The member's destination — exit.md E-1: "a script its own software derived" — options: the factory's payout_script; a fresh script named in the close — the payout script: one destination per factory, already scanned for after a restore, never paid twice — revisit with an outside address (ux-decisions).`
- `[OPTIONS] D6 Fees and the anchor — register row 115 recommended the host's own output as the bump handle and a P2A only when the host has no share; row 193: R is the floor, above it whoever has an interest pays through the anchor — options: P2A always; host output only — P2A always (240 sat of the host's): one shape, and a member can push a close it holds without the host — revisit if the 240 sat or the P2A's fingerprint matters.`
- `[DEVIATION] D7 The close's shape against upstream — upstream: version 2, nSequence 0xFFFFFFFE, lock time the tip, no anchor, any outputs — options: as upstream; version 3, nSequence 1, lock time 0, P2A — ours: safety-rule.md C8's nSequence rule names every cooperative close; TRUC and P2A as the tree; lock time 0 is one encoding — revisit never.`
- `[UNCLEAR] D8 TRUC's 10,000-vbyte limit at 230 members — C8 allows 230 members; the close then fits only if at most 229 hold a balance — options: refuse that close (fail closed); lower the design-2 member limit to 229; a version-2 close above the limit — refuse, and keep 230: rare, and the host's fallbacks (forcing, E) stay — revisit if hosts run 230-member factories.`
- `[DEVIATION] D9 An Unfinished close under design 2 — exit.md 6.1: round_unfinished means leave alone — options: leave alone; offer leave-or-wait — offer: waiting costs nothing (the close pays b, the payouts at least the capacity, the channel is paused so b cannot grow), leaving costs fees — revisit never.`
- `[OPTIONS] D10 Payments in flight — safety-rule.md C9 allows a close with a payment that stays claimable — options: allow; none in flight — none: no HTLC output in the close, nothing to claim afterwards, the check is one line — revisit if closes stall on busy channels.`
- `[UNCLEAR] D11 A restored member blocks every close — C12: a restored node never derives an old epoch's key — options: accept; a recovery close (purpose 6) — accept (fail closed): the host forces that member out (CH-21, H6) and the rest wait for E or move — revisit with the recovery procedure (C12).`
- `[OPTIONS] D12 A signed close unconfirmed at E — exit.md 6.1: the payout trigger fires whatever the balance — options: keep it; hold the payouts while a signed close is in a mempool — keep it: both pay at least b, and the payouts are what makes a late host lose (H20) — revisit never.`
- `[OPTIONS] D13 The signing gate — local-api.md 14.3: under at_join the factory key is out of reach after creation — options: sign closes only under auto; a per-factory close gate opened by the person's approval with the passphrase — the close gate — revisit with the owner's signing-mode decision.`
- `[OPTIONS] D14 A failed close keeps the member paused — signing-round.md 10: the channel stays paused until the funding output is spent or the round resolved — options: resume after the host's cancel; stay paused while the member's partial signature is out — stay paused (fail closed): the host may hold every partial signature; a retry with identical outputs (6.5) or E releases it — revisit if a proof that an attempt cannot complete is ever designed.`

- `[OPTIONS] D15 Attested amounts (draft 2) — owner (2026-12-09): a close underpaying one member by 1 sat must be refused by every member; draft 1 had each member check only its own output — options: own output only; every amount against that member's signed close_answer carried in the proposal — attested: every member refuses, and the host's signed proposal against a member's signed answer is evidence a third party can check; cost about 150 bytes per member in the proposal — revisit if proposals at 230 members grow too large, or for privacy: record 96 shows every member every other member's balance, even in an attempt that aborts, which with the P2A's fingerprint (D6) leaks more than draft 1 did (review A-L7).`
- `[OPTIONS] D16 Rotation's tier 2 shares this document (L-2) — LIFECYCLE L-2 and LADDERING-DESIGN 5.3: departing outputs equal E-1's — options: one purpose with an optional new funding output; two purposes sharing sections 3, 5, 6 and 7 — two purposes, shared rules (1.1): the round identifier, tiers and the moving member's check differ, the departing member's check is the same — revisit with the rotation specification.`
- `[UNCLEAR] D17 A cooperative early leave (L-3) — designer: swap-out or key handover; Gazpacho: no key handover in 1.0.0, swap-out undecided — options: close_request plus a departing output at the next rotation; a swap-out; a subtree spend — out of this document; recommend L-3 option (a), whose departing output is a rotation tier-2 member output under 1.1 — revisit when the owner decides swap-out or rotation is built.`
- `[DEVIATION] D18 The imported close builder is not used (L-6) — upstream: factory_build_cooperative_close and its unsigned twin and verifier exist — options: use, wrap, or build our own — our own, from explicit primitives, with the three functions forbidden: they build version 2, 0xFFFFFFFE, the tip's lock time, no anchor, unchecked outputs, and the verifier skips on a script tree — revisit if upstream's builder takes version, sequence, lock time and an anchor and is checked against V-CL-1.`
- `[UNCLEAR] D19 The 1-sat underpayment in the Slice 1.5 form — owner: S14 includes a close underpaying one member by 1 sat — Slice 1.5 credits nothing, so no member can be underpaid — options: test only in Slice 2; test the attestation in Slice 1.5 with an unattested member output (1 sat) and the exact 1-sat underpayment as RD2-14e — both: the Slice 1.5 run proves every member checks every amount; RD2-14e proves the 1-sat case once balances exist — revisit if the coordinator wants a test-only balance in Slice 1.5 (it would weaken the zero-balance gate, so not recommended).`
- `[OPTIONS] D20 The Slice 1.5 host's recovery against an unresolved close — exit.md 6.8: the automatic start at E − 5 − A — options: delay the recovery while a close is unresolved; let the recovery win — the recovery wins: nobody is owed anything, its root kickoff kills the close, and a delay would let a silent member push the host past its timeouts — revisit with design 2, where the payouts replace the recovery.`

## 14. Open points

| # | Point | Owner | Recommendation |
|---|---|---|---|
| 1 | Partial cooperation: a close of a subtree's output when some members are absent (designer 1242/1's per-node cooperative signing; register row 134; `exit.md` open point 12) | Owner; M4 | Specify with rotation (M4): on our key-path subtree outputs it needs the root kickoff on chain first |
| 2 | **Closed (owner, 2026-12-09): Slice 1.5**, which graduates only with S14. Was: which slice (register row 252) | — | — |
| 3 | The vectors of section 11 in `tools/spec-vectors.py` section CL, with keys, bytes, txids and sighashes | This spec | With the code |
| 4 | Combined close-and-fund (the old funding output into a new factory's): `exit.md` E-3 | M4 | With rotation |
| 5 | The member's own deadline for answering `close_check` while the app is closed: today a close happens only with the app running | Owner | Accept for 1.0.0; the host's fallback is H6 |
