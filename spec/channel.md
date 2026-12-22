# The channel inside the leaf

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

**Specification draft 1.3, 2026-12-08** (draft 1.3 answers the further review round, revcha and revchb, both NACK; see the dated change section below). **Draft 1.2, 2026-12-07.** Draft 1 was reviewed once (reviews rev152a and rev152b of pull request #152, both NACK); draft 1.1 answered every High and Medium finding and the Lows; draft 1.2 answers round 2 (rev152b R2-M1: BOLT 2's send order restored and the irrevocably-committed rule made explicit; R2-L1, R2-L2, R2-N1). Each change names its finding. It is not itself reviewed. It is the first piece of Slice 2 ("a payment", `docs/SLICES.md`) and it drives the money rules, so it is SAFE-lane work. Nothing should be built from it before a further review round. It builds on the watchtower specification (pull request #145, merged) and the exit-fees note (pull request #150, merged).

This document specifies the Lightning channel between the host and the one member of a 1.0.0 leaf (pseudo-Spilman in name only: one member, no shared stock, no chaining, D22): its funding output, its commitment and HTLC transactions and their keys, revocation and the penalty record, fees, the in-flight limits, the update protocol, reconnection and restore, what the watchtower receives at each update, and the zero-balance gate. It records every departure from BOLT 2, 3 and 5, from the simple taproot channels extension, from upstream SuperScalar and from the designer.

It rests on these decisions, all tentative as of 2026-12-07 unless marked otherwise:

- **Option C of the chain re-check** (`exit.md` 10.1.2): two-stage payment outputs, **fixed second-stage txids** (HTLC transactions signed by both sides over the whole transaction, one per payment output per commitment number, `exit.md` CH-24), one penalty per output, no anchor on penalties (CH-17), and an anchor on the HTLC transactions (CH-25: 330 sat, keyed to the broadcaster, funded by the host).
- **CH-20 option C**, with a tower as the default independent copy of the penalty data (`watchtower.md`).
- **The host pre-pays every fee and every anchor** of the channel's pre-signed transactions, **up to the rate R** (the owner's fee position, `exit.md` 5.1 and 5.9; tentative owner decision 2026-12-07 for the HTLC transactions); above R, whoever wants a transaction confirmed pays (register row 193, owner 2026-12-07; 6.1). One pre-signed rate per transaction (owner decision 3), except the penalties: since 2026-12-17 (the owner's conditional approval, Q2) they are pre-signed as ladders, 4 rungs on the `to_local` and second-stage penalties and 1 on each payment-output penalty (10.3a).
- **Owner decision 1 (2026-12-03): design 2 before any member holds a balance**, which is the zero-balance gate of `safety-rule.md` 12 (section 14 here).
- **Owner decision 9 (2026-11-12): advanceless trees** and one member per leaf (K = 1), so in 1.0.0 the channel's funding output never moves (`exit.md` CH-22).

[MILESTONE-ONLY] MT-10, Advanceless tree. Here: the advanceless tree and K = 1 under this channel: one member, a funding output that never moves. Real 1.0: shared leaves (K > 1) whose sales chain new pseudo-Spilman states, and at most one timed layer if signet shows stock running out. Designed: `docs/full-scope/02-liquidity-sales.md` 4; `docs/full-scope/03-timed-levels.md` 4.

Companion documents: `exit.md` (sections 3 to 7 and 10.1: CH-1 to CH-25, CH-OP-1 to CH-OP-5, O-1, H14, H19), `watchtower.md`, `safety-rule.md` (C3, C6, C8, C9, C12, C13, R6, R8, 4.1, 4.3, 12), `signing-round.md` (section 6 step 6, section 8), `messages.md`, `journal.md`, `storage-encryption.md` (8.7), `transport.md`, `terms.md`, `PROTOCOL.md`. The groundwork note `docs/research/channel-groundwork.md` (2026-11-11) holds the verified facts this draft builds on; its Part 3 outline is followed where the decisions above allow.

**Sources.** The designer's posts on Delving Bitcoin are the authority on the design: topic 1143 posts 1, 16 and 26, and topic 1242 posts 1 and 2, read first-hand on 2026-12-07 [S]. Draft 1 missed 1242/1's sentence on 0-fee commitments; both reviews quote it, and 6.2 and CN-D5 now do (rev152a M4, rev152b M1). The Lightning specification: BOLT 2, 3 and 5, and the extension document `bolt-simple-taproot.md` ("Extension BOLT XX: Simple Taproot Channels"), which arrived through `lightning/bolts` pull request 995, merged 2026-05-04 [S, read 2026-12-07], and was corrected by pull request 1352 on 2026-10-19 (groundwork 1.1 [S]). Upstream SuperScalar (`src/channel.c`, `src/tapscript.c` at the pinned `50f7fa13`, not imported) is evidence only, as are LND and Eclair.

**Marks.** As `exit.md`: **[S]** checked in a primary source; **[C]** read in code; **[R]** reasoning, not checked by a source or a test; **[U]** taken from a source but not re-verified against its final text or test vectors (each listed in 17).

**Requirement words.** MUST, MUST NOT, SHOULD, SHOULD NOT and MAY as in BOLT 0 (RFC 2119). "The member" is the member's wallet; "the host" is the host's program. Where a rule binds only one side it says "the member (reader)" or "the host (writer)" as `exit.md` does. Every section ends with its **rationale**.

## Changes, 2026-12-22: the release gates and no refusals, spec pass (tentative; job gatespec)

**[TENTATIVE] Built on the owner's decisions and working assumptions of 2026-12-21 and 2026-12-22, which the owner has not reviewed as written here; nothing is locked.** SAFE lane. New section **7.6**: #359's spec pass (`NO-REFUSALS.md`, branch `no-refusals`, `b4812289`), the first work item of M2 in `docs/MILESTONE-PLAN.md` 4. It gives the inventory of every refusal and what happens to each (7.6.1), the no-refusals rules (RG-1 to RG-5), the exposure figures (RG-6), the gates G1 to G5 (RG-8 to RG-16), the floor (RG-17: 50,000 for the 33-day factory, decided; 78,000 for 34 to 90 days, assumed), backing, strict mode, the pending rows L5′ to L7′ and L11 to L14, the planned tests, the re-base list and the decisions D-gatespec-1 to -21. **Fix round 1 (2026-12-22):** G5 (RG-16) is now normative by reference to the pre-signing map's claim procedure (#373, in review) with five invariants, re-checked when #373 is approved; `claim_rung_sigs` is sent by the host when the payment's release step comes, and a payment waiting its turn is never "cover denied" (RG-11); no seal leaves before every acknowledgement the member's mode requires (RG-12a); both towers down follows #359's round-5 recommendation (RG-13); the re-base list gains #359, #369, #373 and the guard's format (RB-13 to RB-16). **RG-0: no refusal is removed in code, and the balance gate is not lifted, until G1 to G5 are in code, merged and tested in that build.** Section 7.3 stays in force as written until then.

## Changes, 2026-12-17: the solo tree's channel (job solospec; owner question 1)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** SAFE lane; not itself reviewed; the code is not yet built (`docs/design-2026-12/SOLO-TREE.md` 6, piece solo-3). In every new design-2 factory (`terms.md` 4.2b) the channel output is an output of the member's last tree transaction, a transaction its siblings share. New section **2a**: CN-1a (the outpoint), **CN-1b (nSequence 1 on every pre-signed spend of the channel outpoint, the member's own commitment included, derived per factory from the saved record 54, a mismatch refused)**, CN-1c (the channel index and keys). Departure D3 (15) is narrowed: the member's commitment keeps 0xFFFFFFFE only in factories saved under spare rule 0 or 1 and INTERIM ones (MT-78). Decision D-solospec-3.

## Changes, 2026-12-13: the host reserve decided (OD-16 (b); fix round 1 of #249)

SAFE lane. Not itself reviewed. Was: `host_reserve` ≥ C_E (5,100 sat in T1-4), proposed, pending owner question 6, and the host could refuse the open. Now: 0 by default; with the member's `require_host_reserve` on, C_leaf at its `join` rate (2,337 sat at 10 sat/vB), at most ⌊`channel_sat` / 2⌋, declared in `join` record 10 and refused there before signing; the host accepts any value within the bound and never aborts on record 34 (`terms.md` 4.2a; `messages.md` 6.3, 7.9).

| Change | Where |
|---|---|
| 7.2 rewritten to the decided rule; its old text kept only in this section | 7.2 |
| 7.1's reserve bullet, L2a, the 2026-12-08 changes row, 8.2, D11 and CN-D18 restated | 7.1, 7.3, 8.2, 15, 16 |

## Changes, 2026-12-10: the kickoff payout under CN-3a's key (KP; owner OD-1 (a), 2026-12-12)

**Decided by the owner on 2026-12-12 (OD-1 (a), `docs/design-2026-12/KICKOFF-PAYOUT.md`).** Was: PROPOSED, pending that decision. In a one-member leaf the signing round also signs the kickoff payout under the key that CN-3a shares between the channel output and the leaf kickoff's output (review revkickb L2). The channel engine's rule is unchanged.

## Changes, 2026-12-12: the opening inside the round, made buildable (SL2-B9 spec pass)

**SAFE lane. Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. Not itself reviewed.** Source: `docs/notes/d2-open.md` (planning review sl2b9plan, M-1 to M-4, M-7, S-2 to S-8).

| Change | Where |
|---|---|
| 8.1 to 8.3 point to the round step by step, the failure and kill-point rules, and the source of every opening term (`docs/notes/d2-open.md` 3, 6, 8) | 8 |
| S5 is saved before `funding_signed`. It said "before its first partial signature in the creation round", which 8.1 contradicts | 9.4 |
| CN-19 names what "until then" is: switches S-B and S-C of `docs/notes/d2-open.md` 10, turned only by B9d | 14 |
| MT-54: C569 (b), the signer's tree hold, is designed (`docs/notes/d2-open.md` 7) | 2 |
| Fix round 1 of #243 (2026-12-13; revbsa H-1, L-2, L-5): S5 is an anchored batch of its own. An opening interrupted after `open_channel` is aborted, never resumed (CN-7). `channel_ready` needs the member's own `commit0` record | 8.2, 9.4 |

## Changes, 2026-12-08: one key on two outputs, and the host reserve (DESIGN-2-BUILD S4)

**A marked, dated exception to the frozen proto specs (2026-12-08):** the owner keeps `spec/` as the proto specs while a new set is written; whether design 2's edits go here or only into the new set is open (`docs/design-2026-12/DESIGN-2-BUILD.md` D2B-19), and this pass follows the note's recommendation to edit `spec/` and carry each edit into the new set. Built on tentative owner decisions (2026-12-07). Not itself reviewed.

| Change | Where | DESIGN-2-BUILD |
|---|---|---|
| CN-3a: under design 2 the channel output and the leaf kickoff's output into the leaf transaction share one key; the channel engine takes the outpoint only from the held tree and signs no other spend under that key (D2B-18) | 2 | CH-1 |
| The member-imposed host reserve: balance + pending incoming ≤ `channel_sat` − `host_reserve` (proposed then with `host_reserve` ≥ C_E; **superseded 2026-12-13 by OD-16 (b): 0 by default, the member's opt-in at C_leaf, declared in `join`, `terms.md` 4.2a**) | 7.2, 7.3 L2a | CH-2 |
| Fix round 1 (revd2sa L2, revd2sb L7): `host_reserve` is a channel term, fixed at open and sent to the host, never changed for the channel | 7.2 | CH-2 |

## Changes, 2026-12-17: the penalty ladder profile (SL2-B6c; owner's conditional approval)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** The owner answered Q2 for penalties on 2026-12-17: fee levels on the member's penalties are allowed (an exception to owner decision 3 for **penalties only**), in the small form of `docs/reviews/pensize-study.md` (option 7), provided a tower stores about 20 MB per 1,000 payments and the sizes are tested. Not itself reviewed.

| Change | Where |
|---|---|
| **The ladder profile replaces the one-rung profile:** 4 rungs at 10, 20, 50 and 200 sat/vB on the `to_local` (target 0) and second-stage (target 2) penalties, 1 rung at 10 sat/vB on each payment-output penalty (target 1, best effort, `exit.md` P5); CH-17's BIP 68 locks; no fee above half the swept value, the `to_local`'s rung 0 included | 4.6, 10.3, 10.3a |
| **4 pending payments each way** (from 12); refused early and plainly (`too_many_pending`, `local-api.md` 17) | 7.5 |
| **The opening's ladder terms are the profile, exactly**, from both sides, so a one-rung build and a ladder build never open a channel together | 8.2, 8.3; `messages.md` 14.2 record 30 |
| `state_blob_size` = **9,216 bytes**; 18.46 MB of state blobs per 1,000 payments on a tower | 11.2 |
| CN-D15 answered; CN-OP-7, CN-OP-12 closed | 17, 19 |
| Fix round 1 (rev306a M1): the study is in the repository (`docs/reviews/pensize-study.md`, reconstructed from this document's figures and the branch's measurements); four levels where the owner's condition named three is decision D-penladder-10 | 10.3a |
| Fix round 1 (rev306a L1): **no rung pays below the relay floor** (0.1 sat/vB); why no state the member signs has a revoked `to_local` too small for it, and the checks that hold it | 10.3a |
| Fix round 1 (rev306a L2): the tower's total per 1,000 payments, backup blobs included, is **20,544,000 bytes, above the 20.5 MB line** that holds the state blobs; stated for the owner (D-penladder-4) | 11.2 |
| Fix round 1 (rev306a L4): the penalty file's bound and what a frozen channel means: 324 revocations with 4 payments in flight each way (D-penladder-11) | 10.3a |

## Changes, 2026-12-08: the further review round (SL2-A5g; reviews revcha and revchb, both NACK)

**A marked, dated exception to the frozen proto specs (2026-12-08)**, as the section above, pending the owner's D2B-19. Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers. Draft 1.3. Not itself reviewed; the reviews asked for a verify-only re-check of these edits.

| Finding | Change | Where |
|---|---|---|
| revcha H-1, revchb H1 | **The Slice 2 one-rung profile, pending Q2:** one penalty rung per output at `penalty_rate` ≥ `htlc_protect_rate` (10 sat/vB), no relative lock, `htlc_min` = `htlc_safe` computed at that rate; a fee spike above it can make the penalty late, a loss. Opening messages and checks, `state_blob_size`, vectors and simulator tests follow | 1.2, 4.6, 8.2, 8.3, 10.3, 10.3a, 11.2, CN-D15, CN-OP-7, CN-OP-12, V-CH-7a, V-CH-9, V-CH-11, SIM-CH-5, SIM-CH-5a, SIM-CH-15, SIM-CH-27 |
| revcha M-1, revchb M1, revcha L-1 | **Register row 193 carried in full:** the host pre-pays up to R; above R whoever wants the transaction confirmed pays; one pre-signed rate per transaction; the keyed anchors recorded as a departure from row 193's "through the P2A anchor"; the designer's several-rate client commitment recorded as a conflict (D2B-9) | 0, header, 6.1, CN-15, D24, D25, CN-D16, CN-D17 |
| revcha M-2, revchb M2 | **The member's cost to put its commitment on chain** (`C_commit`), added to `exit.md` 5.10's `C_leave` | 6.4, V-CH-14 |
| revcha M-3 | Zero-fee HTLC transactions need package relay: L7 counts the member's HTLC-success claims as unprotected while no counted server has accepted a package | 7.3 L7, CN-OP-9, SIM-CH-9 |
| revcha M-4 | S3 carries R6's `guard` record; S2 to S4 are anchored batches (`journal.md` 4 step 4) | 9.4, CN-OP-1 |
| revcha M-5, revchb L4 | D11 quotes the designer's reserve on the host; `host_reserve` travels as the member's `channel_reserve_satoshis`; L2 and L2a fail as "refuse at commit" only | 7.1, 7.2, 7.3, 8.2, D11, CN-D18 |
| revchb M3 | CN-13 binds the host commitment's txid per number and no longer contradicts the refusal path; S1 journals the host commitment's txid | 5.2, 9.4, 12.1, SIM-CH-26 |
| revchb L1 | No cooperative close of the channel output in 1.0.0: `close_request` is answered by the host publishing | 13.1, D21 |
| revchb L2 | The host's own timing for payments the member offers (the designer's `csv_delta`) | 7.3, D20 |
| revchb L3 | D19 and CN-D13 cite the designer's nonce prescription, and what it is about | D19, CN-D13 |
| revcha L-2 | L5 is "refuse at commit; fail back at release", as CH-20 (a) | 7.3 |
| revcha L-3 | CN-3a: "the BIP 86 tweak only (no script tree)" | 2 |
| revcha round 2: R2-M1, R2-L1, R2-L2 (fix round 2) | 10.3a never drops the target-0 rung (below F(0) + 330 it pays all but 330 sat as fee); CN-13's exception for a refused commitment; CN-OP-3 amends `exit.md` CH-21 | 10.3a, 5.2, CN-OP-3, SIM-CH-5a (d) |
| revcha L-4 | Restore and the current host commitment's payment outputs: stated as part of the restore exclusion | 12.3 |
| revcha N-1, revchb N1 | P(r) named as the reserve at the tree rate R; CN-5's citation; D6's dropped leaf; D8's designer position; 7.1's quote re-checked (1242/2) | 1.2, 2, 7.1, D6, D8 |

## Contents

0. The design in brief
1. Scope and terms
2. The funding output
3. Keys, per-commitment secrets and nonces
4. The commitment transactions
5. The HTLC transactions (second stage)
6. Fees: who pays what
7. Limits: reserve, the in-flight cap and the number of payments
8. Opening, inside the creation round
9. The update protocol
10. Revocation, the penalty record and penalties
11. What the watchtower gets at each update
12. Reconnection and restore
13. Ending
14. The zero-balance gate
15. Departures, recorded
16. Design decisions
17. Open points
18. Test vectors to produce
19. Simulator tests
20. Review checklist

## 0. The design in brief

- **One channel per leaf**, between the host and the leaf's one member, funded by the leaf transaction's output 0 (`exit.md` CH-3). The funding output is the 2-of-2 MuSig2 key of the host's and the member's factory keys, key path only under design 2. It never moves in 1.0.0.
- **A Lightning channel in Lightning's message flow** (BOLT 2: `update_add_htlc`, `commitment_signed`, `revoke_and_ack`, `update_fulfill_htlc`, `update_fail_htlc`, `update_fee`, `channel_reestablish`) with the nonce fields of simple taproot channels, carried inside Gazpacho's custom message type.
- **Taproot outputs as in simple taproot channels** for `to_local`, the payment (HTLC) outputs and the second-stage outputs; departures where the factory or the safety rules need them (15): version 3 (TRUC) on every channel transaction, no obscured commitment number, the member's output on the host's commitment fixed to its receive-chain script (CH-16), a member-keyed anchor on the member's commitment (CH-2), a keyless P2A on the host's commitment, and the input nSequence 1 on the host's commitment (`safety-rule.md` C8).
- **Option C's HTLC transactions:** both sides sign each HTLC transaction over all of it (`SIGHASH_ALL`, as `exit.md` CH-24), exactly one per payment output per commitment number, at zero fee, with a 330-sat anchor keyed to the one who broadcasts it. Their txids are fixed when the state is signed, so every penalty of a revoked host state, second stages included, is pre-signed at revocation and can sit with a key-less tower.
- **The host pre-pays, up to R:** the commitment fee at the agreed rate (at least R), every anchor, and the HTLC transactions' anchors all come out of the host's side. Nothing pre-signed takes a fee from the member's balance. Above that rate, whoever wants a transaction confirmed pays with a child (register row 193; 6.1). A penalty takes its fee from what it sweeps.
- **The member holds no reserve** and its balance never exceeds its capacity (CH-14). Before a host-independent copy of its penalty data has acknowledged, it holds at most `UNPROTECTED_MAX` (CH-20).
- **Revocation:** the member's own per-commitment secrets come from BOLT 3's shachain; the host's are random, as upstream, and the member stores each one (CH-OP-3). At every host revocation the member builds the penalty ladders, writes the penalty record, and sends a state blob and a backup blob to its towers; above `UNPROTECTED_MAX` it releases no payment secret until a copy has acknowledged (CH-12, CH-19, CH-20).
- **No balance before design 2.** A channel in a factory that fails the design-2 checks holds no balance, whatever the slice (14). Slice 2 therefore needs the design-2 tree and payouts (upstream #508) imported first.

[MILESTONE-ONLY] MT-11, Payouts placed only on the creation round's outputs; balance never above capacity. Here: CH-14's cap, "balance never above capacity". Real 1.0: payouts signed in every round that creates shared outputs (each sale step; each timed-layer state), a payout at E on the K > 1 leaf kickoff's output (C-16), and coverage counted for balances above capacity. Designed: `docs/full-scope/02-liquidity-sales.md` 6.3; `docs/full-scope/03-timed-levels.md` 4.

## 1. Scope and terms

### 1.1 Scope

In: the 1.0.0 channel (one member per leaf, advanceless tree, no liquidity sales), from the first commitment inside the creation round to the spend of its funding output. Both sides' rules, because both sides are Gazpacho programs (everyone can host and join, `docs/SLICES.md` Slice 1).

Out, and where it lives:
- the payment engine (invoices, the onion, the host's link to its Lightning node, BOLT 4 final-hop checks): the payment specification, not written (open point CN-OP-10);
- the tree, the payouts and the exit paths: `exit.md`;
- message numbers and TLV encodings: `messages.md` (open point CN-OP-1);
- moving the funding output (sales and timed layers, in the receiving-room phase of 1.0): groundwork 2.3; `safety-rule.md` 4.1 and 4.2;
- PTLCs, splicing, gossip, announced channels, dual funding: not used.

### 1.2 Terms

| Term | Meaning |
|---|---|
| Channel output, funding output | The leaf transaction's output 0, which the channel's commitments spend (`exit.md` CH-3) |
| Capacity, `channel_sat` | The member's capacity: the channel output less the payout reserve P(r) (`exit.md` 5.9, CH-14) |
| P(r) | The payout reserve: the channel payout's fee at the tree rate and its anchor (`exit.md` 5.9). `exit.md` writes P(r) and DESIGN-2-BUILD writes P(R) for the same quantity, r there being the tree rate R (term 32); this document keeps `exit.md`'s name (revcha N-1, 2026-12-08) |
| R | The exit-fee rate, term 32 (`terms.md` 4.4; DESIGN-2-BUILD TM-1): a lobby term, default 100 sat/kvB, at least the member's own floor (DESIGN-2-BUILD SR-5) |
| Host's commitment, member's commitment | The commitment the host or the member can broadcast. Each side holds the other's partial signature on its own commitment and completes it itself (3.4) |
| Number n | The commitment number. Each side's commitments are numbered from 0, separately, as BOLT 2 |
| Payment output | An HTLC output of a commitment. "Payment" is the project's word; the BOLTs say HTLC |
| HTLC transaction | The second-stage transaction spending a payment output on its broadcaster's own commitment: HTLC-success or HTLC-timeout (5) |
| Payment secret | The preimage of a payment hash. Lightning's `payment_secret` invoice field is a different thing and is the payment specification's |
| W | The member's `to_self_delay` on the host's commitments: the member's revocation window (`exit.md` CH-4, CH-15) |
| `W_host` | The host's `to_self_delay` on the member's commitments (`exit.md` H14, open point 37) |
| `commit_feerate` | The rate, in sat/kvB, at which each commitment pays its own fee (6.2) |
| `UNPROTECTED_MAX` | 1% of the channel, at most 10,000 sat (`exit.md` 5.8, 7.6, CH-20) |
| `htlc_min` | The smallest amount for which a payment output is built (`exit.md` CH-25 (i); 4.6). Under the ladder profile (10.3a; first the Slice 2 one-rung profile) it is computed at `penalty_rate` and equals `htlc_safe`, 2,220 sat |
| `htlc_safe` | The smallest amount whose payment output is protected: both its ladders keep a rung at `htlc_protect_rate` (CH-25 (iii); 4.6) |
| `htlc_protect_rate` | 10 sat/vB, a fixed protocol value (CH-25 (iii); proposed, owner to confirm) |
| `penalty_rate` | The rate of rung 0 of every penalty. Under the ladder profile (10.3a, 2026-12-17) it is exactly `htlc_protect_rate` (10 sat/vB); the Slice 2 one-rung profile let the member choose it at or above that |
| Q2 | The owner question whether owner decision 3 (no multiple pre-signed fee rates) reaches the member's penalties and its own commitment (`docs/SLICE-2-PLAN.md` Q2; register rows 209 and 218; S2-D17). Open |
| Counting copy | A host-independent copy of the penalty data that counts for CH-20: a tower that acknowledged, or a folder the person chose (`watchtower.md` 7.2) |
| Design-2 factory | A factory whose held tree and payouts pass every design-2 check of `exit.md` 3.3 (`safety-rule.md` 12) |

**Rationale.** Both sides are Gazpacho, so this document can fix both sides' rules; the payment engine and the exit engine have their own documents, and the boundary is drawn where the channel's own transactions end.

## 2. The funding output

**CN-1. Which output.** The channel's funding outpoint is `(leaf transaction txid, 0)`, and its amount is the leaf transaction's output 0, which is `channel_sat + P(r)` (`exit.md` 5.9, `safety-rule.md` C8 channel row). Both sides compute it from the tree they hold; neither sends it.

**CN-2. The script under design 2.** `OP_1 <Q>`, where `P = KeyAgg(host factory key, member factory key)` in the tree's signer order (MuSig2, BIP 327 v1.0.0) and `Q = P + TapTweak(x(P))·G` (BIP 86 form: the key commits to no script). There is no script path: the INTERIM host timeout leaf is gone under design 2 (`exit.md` 3.1, CH-3). The member (reader) MUST rebuild the script from the two keys and MUST refuse a tree whose channel output differs from it (`safety-rule.md` C8).

[MILESTONE-ONLY] MT-12, INTERIM trees (design 1's host-only timeouts). Here: CN-3 below, the channel output under the INTERIM tree. Real 1.0: none; design 2 only (already the first milestone's money-holding design). Designed: `docs/design-2026-12/DESIGN-2-BUILD.md` 2.4.

**CN-3. INTERIM.** Under the current import the channel output also commits to the host-alone timeout leaf [C: upstream `src/factory.c` `add_node`; groundwork 1.10], so a commitment must sign under that tweak. That factory never passes the zero-balance gate (14), so its channel is opened at zero balance and never updated except by `update_fee`, which moves only the host's side (8.4, CN-17; rev152a L-3).

**CN-3a. One key on two outputs (design 2)** (S4, 2026-12-08; `docs/design-2026-12/DESIGN-2-BUILD.md` CH-1, D2B-18). Under design 2 the channel output is CN-2's key with the BIP 86 tweak only, no script tree (revcha L-3, 2026-12-08) (the pin built with end height 0 gives exactly that, DESIGN-2-BUILD 2.3), and the leaf kickoff's output into the leaf transaction carries **the same key** (`exit.md` 3.1). The commitments sign under that key. The member's channel engine (reader) MUST take the channel outpoint only from CN-1, from its held tree, and MUST NOT sign any spend of any other outpoint under that key; the signing round signs the leaf transaction and the channel's payout under it (CN-4), and nothing else does. (KP, 2026-12-10; owner OD-1 (a), 2026-12-12, `docs/design-2026-12/KICKOFF-PAYOUT.md`: in a one-member leaf the signing round also signs the **kickoff payout** under that key, exactly the transaction the member rebuilt on the leaf kickoff's output 0 and nothing else; the channel engine's own rule is unchanged.) A signature commits to its outpoint (BIP 341), so the only risk is a member signing what it did not build, which `safety-rule.md` C1 forbids.

[MILESTONE-ONLY] MT-54, The test builds' stand-in tree hold. Here: the signer refuses a channel bind unless the tree hold it built itself for the scope (`docs/notes/d2-open.md` 7, SL2-B9 B9-3) has the bind's kickoff and leaf as one kickoff -> leaf pair; until the opening runs inside the creation round (B9-5), the channel tests and the test program's stand-in opening hold their one stand-in pair through a test-only library (signer/tests/standin_hold.h), never linked into a release program (register row 591); allowed only while the zero-balance gate keeps every member at zero. Real 1.0: every hold built by `gz_sg_tree_hold` from the round's proposal and terms, and the stand-in library deleted. Designed: `docs/notes/d2-open.md` 7.

**CN-4. Signing with it.** Every commitment spends the funding output on its key path, with a MuSig2 signature of both sides (3.4). The same key also signs the leaf's payout at E (`exit.md` 3.3) through the signing round, which keeps its own nonces (`signing-round.md` 8); the channel engine never shares a nonce with the round, and the round never signs a commitment (`safety-rule.md` 4.3).

**CN-5. Never on chain by the channel engine.** The channel engine never broadcasts the leaf transaction or any tree transaction; the exit engine does (`exit.md` 6). A commitment is broadcast only after the leaf transaction that creates its funding output has confirmed (TRUC needs it in any case: the host's commitment's nSequence 1, 4.1, and the version-3 topology of 5.4; revchb N1).

**CN-6. No real short channel id.** The channel is never announced; peers name it by `channel_id` (BOLT 2: the funding txid XOR the output index, here 0) and an alias if the payment engine needs one.

**Rationale.** Simple taproot channels sort the two keys (`KeySort`) and use a separate `funding_pubkey` [S: `bolt-simple-taproot.md`, "Funding Transactions"]. In 1.0.0 the funding output is built by the imported tree from each party's one factory key in signer order [C: upstream `channel_init` tries both orders to match it]. With one member per leaf it is still a two-party MuSig2 key, so the channel fits; separate funding keys would need a tree change for no gain while the output never moves (CH-22). This is departure D1 (15). The groundwork's recommendation of a standard funding output (groundwork 2.2, decision 1) is kept as the direction for the receiving-room phase of 1.0, when outputs move (CN-OP-4).

## 2a. The solo tree's channel (every new design-2 factory; 2026-12-17)

Built on tentative owner decisions (2026-12-07). For a factory whose saved proposal carries `round_propose` record 54 = 1 (`terms.md` 4.2b). CN-1 to CN-6 apply with the changes below; for every other factory they apply unchanged.

**CN-1a. Which output.** The channel's funding outpoint is (txid of the member's last tree transaction, the index of the member's channel output on it), and its amount is exactly c = `channel_sat` + P(R). The index is the member's position among that transaction's outputs, in member order (in T1-4: m1 (N.0, 0), m2 (N.0, 1), m3 (N.1, 0), m4 (N.1, 1), `tools/spec-vectors.py` SOLO-X); with 3 members, member 1's channel is output 0 of the root itself. Both sides compute it from the tree they hold; neither sends it. Its `channel_id` is BOLT 2's: that txid XOR the output index (CN-6). CN-2's script is unchanged: `KeyAgg(host factory key, member factory key)`, BIP 86, no script path. **CN-3a's second output is gone:** no other output carries that key, so the signing round signs exactly one transaction under it, the channel payout (`exit.md` 3.1a), and the channel engine signs only commitments.

**CN-1b. nSequence 1 on every pre-signed spend of the channel outpoint** (D-solospec-3). The last tree transaction is shared with siblings, and under TRUC it may have only one unconfirmed child (`exit.md` 4.2). A member's commitment at 0xFFFFFFFE is valid as soon as that transaction is in a mempool, so a sibling could broadcast its own pre-signed commitment as that child and take the slot another member's anchor child needs (`exit.md` 5.5, mitigation 1). nSequence 1 stops pre-signed commitments only: the host with a sockpuppet sibling holds the whole key of that sibling's channel output and can sign a fresh spend at nSequence 0, which is no worse than the anchor pin anyone can place and is evicted the same way (`docs/design-2026-12/SOLO-TREE.md` RS-2c; revssb L1). So, in a solo-tree factory:
- **the member's commitment** has input nSequence **0x00000001** (4.1's table, the member's column, reads 1 for this factory);
- the host's commitment keeps 0x00000001; the channel payout has nSequence 1 and lock time E (`exit.md` 3.1a);
- **the release** (the stateless leaf release b′ of `docs/full-scope/01-early-leave.md` 4.3, when it is specified) spends the channel outpoint and has nSequence 1;
- the HTLC transactions spend commitments, not the channel outpoint, and are unchanged.

**Where the value comes from.** The channel engine and the signer each derive it **independently** from the saved, signed proposal they hold for the factory: 1 when its record 54 is 1, 0xFFFFFFFE otherwise. Neither takes it from the other or from a default. The signer refuses to sign a commitment whose nSequence differs from its own derivation, and nothing is signed (test RS-6). It costs nothing: CN-5 already broadcasts a commitment only after the transaction that creates its funding output has confirmed. Departure D3 (15) is narrowed accordingly.

**CN-1c. The channel index and keys.** The member's channel keys are those of 3.1 under (restore epoch, channel index c), the member's channel family `…/4'/epoch'/c'` (`docs/notes/keys.md` 12), and the host's under `6'`. The original channel of a factory is the one channel index reserved before use in the creation round (`docs/notes/d2-open.md` 4.1), unchanged. Every stored format keys the channel by that index (`journal.md` 9.4), so that a member with several channels in one factory (shared slots, later) needs no format change. A sibling's channel is never signed under the member's keys: each channel output carries its own member's aggregate key.

**What does not change.** CN-4 (signing), CN-5 (never on chain by the channel engine), CN-6 (no short channel id), commitments, HTLCs, penalties, the in-flight cap, the zero-balance gate (14) and the watchtower's blobs. **When a sibling's exit puts the channel output on chain early** (the shared last transaction confirms), the channel keeps working on the confirmed outpoint; its dates move as `exit.md` 4.4a counts missing steps (`docs/notes/solo-leaf.md` 3.4).

## 3. Keys, per-commitment secrets and nonces

### 3.1 Basepoints

Each side has the BOLT 3 basepoints: `revocation_basepoint`, `payment_basepoint`, `delayed_payment_basepoint`, `htlc_basepoint`, plus an anchor key (3.2). The per-commitment keys are derived as BOLT 3 "Key Derivation" [S]:

```
pubkey            = basepoint + SHA256(per_commitment_point || basepoint)·G
revocation_pubkey = revocation_basepoint · SHA256(revocation_basepoint || per_commitment_point)
                  + per_commitment_point · SHA256(per_commitment_point || revocation_basepoint)
```

`local_delayedpubkey`, `local_htlcpubkey` and `remote_htlcpubkey` are derived with the broadcaster's per-commitment point; the revocation key combines the *other* side's revocation basepoint with the broadcaster's per-commitment point. Keys in scripts are x-only (BIP 340).

**The member's keys** are derived from its seed, never drawn at random:
- `revocation_basepoint`: CH-18's own hardened family, under (restore epoch, channel index), journaled; C12's one exception applies to it alone;
- `delayed_payment_basepoint`, `htlc_basepoint`, the anchor key and the per-commitment seed (3.3): a channel family under the same (restore epoch, channel index), apart from every factory, contribution and CH-18 key;
- its output on the host's commitment is not a basepoint: it is the `to_remote` key of CH-16, a BIP 86 receive-chain key (4.3).

The branches are fixed in `docs/notes/keys.md` before any code (CN-OP-2). **The host's** basepoints are the host's business; it sends them at opening (8.2) and MUST NOT change them.

### 3.2 Anchor keys

The member's commitment anchor (4.4) and the member's HTLC-transaction anchors (5.3) pay to a key-path-only P2TR of the member's anchor key `A_m` (BIP 86 form, one key per channel). The host's HTLC-transaction anchors pay to its own anchor key `A_h`, sent at opening.

### 3.3 Per-commitment secrets

- **The member's own** per-commitment secrets are generated by BOLT 3's algorithm ("Per-commitment Secret Requirements"), from a 32-byte per-commitment seed derived as 3.1 says, starting at index 2^48 − 1 and counting down [S: BOLT 3]. So the host can store them compactly and check each against the earlier ones.
- **The host's** per-commitment secrets are random, as upstream [C: upstream `channel_generate_local_pcs`], under CH-OP-3 (decided 2026-12-03). The member (reader) MUST check every secret it receives against the per-commitment point the host committed to (CH-23), and stores each, one 40-byte `(commitment number, secret)` entry per revocation, in the penalty record (CH-19). There is no cap on the number of updates.
- **The host's per-commitment points** reach the member as in BOLT 2: the first two at opening, then one in each `revoke_and_ack` (`next_per_commitment_point`).

### 3.4 MuSig2 nonces for the commitments

Only the commitment's signature on the funding input is MuSig2. Every other channel signature (HTLC transactions, anchors' children, penalties, sweeps) is an ordinary BIP 340 signature by one key. Cooperative closes are factory operations in 1.0.0 (13).

Each commitment needs two nonces per side, as simple taproot channels [S: "Nonce Terminology"]:
- the holder's **verification nonce**, which it will use to complete its own commitment, sent in advance (in `revoke_and_ack`, `channel_reestablish`, or at opening);
- the signer's **signing nonce**, drawn fresh when it signs the other side's commitment and sent with the partial signature (`partial_signature_with_nonce`).

**CN-7. Verification nonces are random and live in memory only** (review rev152a H1, rev152b L3). Each side draws the secret nonce behind every verification nonce it sends as `signing-round.md` 8 forms every secret nonce (rev152b R2-L1): `session_id32 = TH("gazpacho/session-id", s ‖ incarnation ‖ counter)`, with `s` from a **secret**-tagged request to the randomness port, and, for the channel engine, `extra_input32 = TH("gazpacho/chan-nonce", funding_txid ‖ u64(n) ‖ side)` (`side` one byte: 0 the host's commitment, 1 the member's); it keeps the secret nonce in memory only, and never derives, stores, journals or recreates it (`signing-round.md` 8: "must not be derived deterministically", "No recreation"; `safety-rule.md` C12). Simple taproot channels' counter scheme (a verification nonce derived from the shachain) is **not** used: it would make the secret nonce for (O, n) reproducible from the seed, on the member's **factory key** (CN-2), so a journal rolled back without a restore (a copied data directory, an app-data backup put back) could complete commitment n a second time under a different aggregate nonce and reveal that key. The designer warns of exactly this: "client bugs or attempts to recover from old backups (e.g. automated cloud backups of mobile phone data) may cause the client to reuse `R`, which can leak a private key" (topic 1242 post 1 [S]). This is departure D19 (15), decision CN-D13. A snapshot of a running machine, which restores process memory, is outside what random nonces defend (`signing-round.md` 8 lists it among its limits); the defence there is CN-9's fresh nonce at every `channel_reestablish` (rev152b R2-L2).

**CN-8. Complete at once, once, then erase** (H1, rev152a M2). When a `commitment_signed` for its commitment n arrives and passes every check (its partial signature verifies against the commitment the receiver built itself, and 7.3's checks pass), the receiver at once produces its own partial signature with the secret nonce of the verification nonce that the sender used, combines the two, erases the secret nonce, and journals the **fully signed** commitment n (S2, 9.4) before it revokes n − 1. Each secret nonce therefore signs exactly one message, once, and is gone before any reply is sent. Then:
- a later `commitment_signed` for an n already completed is a resend: if it carries the same commitment and HTLC transactions it is ignored (the member keeps the commitment it completed); otherwise it is refused and the channel fails (13.3);
- a `commitment_signed` that fails a check, or that contains an update the member refuses (7.4), is never completed, uses up no secret nonce, and leaves n uncompleted; the host's next `commitment_signed` for the same n, without the refused update and with a new signing nonce, is completed as above. CN-8's "once" is per completed commitment, and a refused one is never completed;
- the member never produces a partial signature for any commitment it has not just verified, and never for a number at or below one it has completed.

**CN-9. At every reconnection, fresh nonces; after a restore, no old commitment.** Every `channel_reestablish`, after a restart or not, carries a freshly drawn verification nonce, and before sending it the sender erases every secret nonce it held for that channel (rev152b R2-L2). A restart (or a lock, which wipes keys and nonces from memory) loses every secret nonce held for the next commitment. The member then sends fresh verification nonces in `channel_reestablish` (12.1), as the extension requires ("fresh, unique"), and the host re-signs under them; any half-received update is retransmitted under BOLT 2's rules. Nothing is lost: the latest completed commitment is already in the journal, fully signed. A **restored** wallet never broadcasts or completes a commitment of a pre-restore channel (`exit.md` 6.7, S20). A wallet that detects a rollback of its journal by the means of `journal.md` and `storage-encryption.md` (the sync mark and the counters in the OS key store; the device guard's `revoked_high`, `safety-rule.md` R6) treats every channel as restored. A rollback it does not detect cannot leak a key, since no nonce is ever recreated; it can at worst make the member broadcast a revoked commitment, the ordinary Lightning risk of an old backup, which the member never does unasked (`exit.md` 6.3: leaving alone is the person's choice or the exit engine's, never automatic on a restart).

**CN-10. Signing nonces** are drawn the same way (the same `session_id32` and `extra_input32`), held in memory only, used for one partial signature on the other side's commitment, and erased (`signing-round.md` 8, applied here by the channel engine). A crash loses them; the next `commitment_signed` uses new ones.

**CN-11. The completed own commitment** (both partial signatures combined) is written only to the encrypted journal, never to a file a watcher or a copy can read (CH-1). The host keeps the same rules for its own commitments.

**Rationale.** MuSig2 leaks the key if one secret nonce signs under two aggregate nonces. Simple taproot channels avoid storing secret nonces by deriving them, and complete the commitment only at broadcast; that needs a nonce reproducible weeks later. Gazpacho instead completes each commitment the moment it arrives and keeps the finished signature, which is not secret beyond what the commitment already is (an own commitment that only its holder broadcasts). So no secret nonce outlives one signature, a rolled-back journal can never bring one back, and `signing-round.md` 8 holds without an exception. The cost: a fully signed commitment for every number sits in the journal (CH-1 already allows that), and after a restart the member needs the host to re-sign the next update under fresh nonces, which BOLT 2's reestablish already does. CH-1's "complete its own commitment at any later time" is met by the completed commitment in the journal. The member's secrets follow BOLT 3 because they cost nothing and give the host a compact store; the host's follow CH-OP-3 (16, decision CN-D3).

## 4. The commitment transactions

### 4.1 Shape

| Field | Host's commitment | Member's commitment |
|---|---|---|
| version | 3 (TRUC) | 3 (TRUC) |
| input | the funding outpoint (CN-1), empty scriptSig | the same |
| input nSequence | **0x00000001** (`safety-rule.md` C8, owner decision 3) | 0xFFFFFFFE; **0x00000001 in a solo-tree factory** (CN-1b) |
| lock time | 0 | 0 |
| witness | one 64-byte MuSig2 signature, `SIGHASH_DEFAULT` | the same |
| outputs | 4.2 | 4.2 |

No commitment number is obscured in the lock time or nSequence (CH-23; `safety-rule.md` 4.3). A commitment is identified by its txid, and after a restore by its `to_local` output (CH-23). Without an obscured number, two commitments can be byte-identical: at a zero member balance with no payments, the member's commitments of different numbers have the same outputs and fee, so a current one can share its txid with a revoked one. That is harmless, since such a state has no output of the member's to penalise; the host's watcher MUST NOT treat a commitment whose txid equals that of the current one as a breach (rev152b N4).

### 4.2 Outputs and their order

On the commitment broadcast by X ("local") toward the other side Y ("remote"), in this order:

1. `to_local`: X's main output (4.5). The host's is never omitted: its floor keeps it at 330 sat or more (7.1; CH-23 relies on it after a restore). The member's is omitted only at a zero balance;
2. `to_remote`: Y's main output, by the same rule;
3. the payment outputs, sorted as BOLT 3 sorts outputs (amount, then scriptPubKey, then `cltv_expiry`), each untrimmed payment carrying its amount plus 330 sat (5.3);
4. the anchor (4.4): on the member's commitment the member-keyed anchor; on the host's commitment the P2A.

Both sides build the same bytes from their own state and check the other's signature against them; no output value or position is a party's choice.

### 4.3 Scripts

`NUMS` is simple taproot channels' `simple_taproot_nums` point, x-only `dca094751109d0bd055d03565874e8276dd53e926b44e3bd1bb6bf4bc130a279` [S]. Leaf version 0xc0. For two leaves the tree is the BIP 341 two-leaf tree.

| Output | Internal key | Leaves |
|---|---|---|
| `to_local` (both commitments) | `NUMS` | delay: `<local_delayedpubkey> OP_CHECKSIGVERIFY <to_self_delay> OP_CHECKSEQUENCEVERIFY`, with `to_self_delay` = W on the host's commitment and `W_host` on the member's (rev152a N-3); revoke: `<local_delayedpubkey> OP_DROP <revocation_pubkey> OP_CHECKSIG` [S] |
| `to_remote` on the member's commitment (the host's output) | `NUMS` | `<host payment_basepoint> OP_CHECKSIGVERIFY 1 OP_CHECKSEQUENCEVERIFY` [S]. The key is the host's static payment basepoint, not tweaked per state |
| `to_remote` on the host's commitment (the member's output) | — | **Key path only:** `OP_1 <K + TapTweak(x(K))·G>`, K the member's receive-chain key named at opening (CH-16): the factory's `payout_script` key or the next unused index of its BIP 86 receive chain. The same script in every state |
| Offered payment (X offered it) | `revocation_pubkey` | timeout: `<local_htlcpubkey> OP_CHECKSIGVERIFY <remote_htlcpubkey> OP_CHECKSIG`; success: `OP_SIZE 32 OP_EQUALVERIFY OP_HASH160 <RIPEMD160(payment_hash)> OP_EQUALVERIFY <remote_htlcpubkey> OP_CHECKSIGVERIFY 1 OP_CHECKSEQUENCEVERIFY` [S: groundwork 1.1; checked byte for byte against the extension's merged text by both reviews of #152] |
| Received payment (X received it) | `revocation_pubkey` | success: `OP_SIZE 32 OP_EQUALVERIFY OP_HASH160 <RIPEMD160(payment_hash)> OP_EQUALVERIFY <local_htlcpubkey> OP_CHECKSIGVERIFY <remote_htlcpubkey> OP_CHECKSIG`; timeout: `<remote_htlcpubkey> OP_CHECKSIGVERIFY 1 OP_CHECKSEQUENCEVERIFY OP_VERIFY <cltv_expiry> OP_CHECKLOCKTIMEVERIFY` [S: groundwork 1.1; checked byte for byte against the extension's merged text by both reviews of #152] |
| Member's anchor (member's commitment only) | — | Key path only: BIP 86 form of `A_m` (3.2). 330 sat |
| Host's anchor (host's commitment only) | — | P2A, `OP_1 <0x4e73>`. 240 sat |

So on X's own commitment, X's claims of a payment output go through an HTLC transaction signed by both (the 2-of-2 leaves); Y's claims spend the output directly after one block (the `1 OP_CHECKSEQUENCEVERIFY` leaves); and a revoked state is answered on the key path with the revocation key (payment outputs) or the revoke leaf (`to_local`).

### 4.4 Anchors

- **The member's commitment** carries exactly one anchor, keyed to the member, 330 sat, present in every state, whatever the balances (CH-2). No other output of the member's commitment is spendable by anyone at once: the host's `to_remote` and the host's direct payment claims all carry `1 OP_CHECKSEQUENCEVERIFY`, and the revocation paths need a secret the member never reveals for its current state. So nobody but the member can attach a child to it, and the TRUC child slot cannot be pinned (`exit.md` 5.5).
- **The anchor-only child.** At every update, in the batch that stores the new commitment (9.4), the member signs and journals a child spending its anchor alone: version 3, the anchor outpoint, nSequence 0xFFFFFFFD, one 0-sat output with script `6a 03 00 00 00` (`OP_RETURN` pushing three zero bytes), lock time 0, `SIGHASH_DEFAULT`: 65 non-witness bytes, Core's minimum, as `exit.md` 5.2 (rev152b N2). It pays the whole 330 sat as fee, so a coinless member can confirm its commitment at about 330 / (V_commit + V_child) sat/vB (vector V-CH-6). Above that the member needs a coin (`exit.md` 5.3).
- **The host's commitment** carries a keyless P2A of 240 sat (`exit.md` P2). A stranger may take its child slot; that delays only the host's forced exit, whose cost the host bears (`exit.md` 5.8; H-1 pays the member its capacity at E if the host is late).

### 4.5 Values

Let `B_h`, `B_m` be the host's and the member's balances, each already less the payments it has offered that are still pending (as BOLT 3), and `H` the set of payment outputs not trimmed (4.6). Then, on both commitments:

```
member's main output  = 0 (no output) if B_m = 0; max(B_m, 330) otherwise   (never reduced by any fee)
host's main output    = B_h − fee_commit − anchor − 330·|H| − topup,     topup = 330 − B_m when 0 < B_m < 330, else 0
payment output (h∈H)  = amount(h) + 330
```

where `anchor` is 330 on the member's commitment and 240 on the host's, and `fee_commit = ⌈commit_feerate · V / 1000⌉` with V the virtual size of the signed commitment (its witness is one 64-byte signature, so V is exact before signing). A trimmed payment has no output: its amount, already out of its offerer's balance, goes to the fee (4.6). The outputs and the fee (`fee_commit` plus the trimmed amounts) sum to the funding amount. A member balance below 330 sat is raised to 330 at the host's cost (`topup`), so it is never burned as dust: the host pays (rev152b L2 option (b), rev152a L-7).

### 4.6 Trimming

- **No main output is trimmed.** `dust_limit` = **330 sat** (Bitcoin Core's P2TR dust threshold). The host's main output stays at or above it by the host's floor (7.1, L10); the member's is raised to it (4.5). This departs from BOLT 3's trimming of main outputs (D23).
- A payment is trimmed (no output, its amount added to the fee) when its amount is below `htlc_min = 330 + max(F(1, r_min), F(2, r_min))`, where F(k, r) = ⌈r · V(k)⌉, V(1) and V(2) are the virtual sizes of the payment-output penalty and the second-stage penalty, and r_min is the channel's minimum rate, rung 0 of CH-5: about 346 sat at 0.1 sat/vB (`exit.md` CH-25 (i)). So every untrimmed payment gets rung 0 of both ladders.
- **Shorter ladders for small payments** (CH-25 (ii)): a rung that would leave the member less than 330 sat, or whose fee would exceed half the swept value, is dropped, and CH-17's relative locks are computed over the rungs that remain.
- A payment output is **protected** when its amount is at least `htlc_safe` (CH-25 (iii)): both its ladders keep a rung at `htlc_protect_rate` (proposed 10 sat/vB, owner to confirm), about 3,000 sat. Between `htlc_min` and `htlc_safe` it is untrimmed but unprotected, and counts toward the budget of 7.3 L6.
- Both sides compute `htlc_min` and `htlc_safe` from fixed reference rates and the penalties' sizes, never from a value-dependent cut, so they are the same for both directions and both commitments, fixed at opening (8.2).
- **Under the ladder profile (10.3a; 2026-12-17; first the one-rung profile of revcha H-1, revchb H1, 2026-12-08)** the bullets above that speak of rung 0 at r_min do not apply: rung 0 of every ladder is at `penalty_rate` = `htlc_protect_rate` (10 sat/vB), and `htlc_min` = `htlc_safe` = CH-25 (iii)'s formula evaluated at it (2,220 sat), unchanged from Slice 2. A payment below it is trimmed and counts toward L6 (a); every untrimmed payment output keeps rung 0 on both targets, so no output is untrimmed but unprotected. The half-value cut then shortens the further rungs only: a payment output keeps the 20, 50 and 200 sat/vB rungs of its target-2 ladder from 4,440, 11,100 and 44,400 sat, a `to_local` from 5,800, 14,500 and 58,000 sat. With rung 0 at r_min instead, a revoked state's penalty would pay 0.1 sat/vB and would not confirm within W in any fee rise.

**Rationale for section 4.** The output scripts are simple taproot channels' wherever the factory allows it, so the HTLC and revocation logic, the scripts and the test vectors are standard and the 2-of-2 leaves give option C its signed HTLC transactions. The departures (15) are the ones the factory needs: TRUC, so the anchors work with one-parent-one-child packages and the free pin of a pre-signed child is impossible; nSequence 1 on the host's commitment, so no pre-signed transaction can sit as the child of an unconfirmed tree transaction (`exit.md` 5.5); the member's output fixed to a receive-chain script, so a restored wallet finds it (CH-16); a member-keyed anchor, because a coinless member's commitment must be confirmable without a stranger taking its child slot (CH-2). Upstream's `to_local` uses the revocation key as internal key with an optional revocation leaf, and pays `to_remote` to a tweaked key path [C: upstream `channel_build_commitment_tx_impl`]; this draft follows the extension instead (departure from CH-23, decision CN-D1).

## 5. The HTLC transactions (second stage)

### 5.1 Shape

For each untrimmed payment output of X's commitment that X can claim through the 2-of-2 leaf (a payment X offered: HTLC-timeout; a payment X received: HTLC-success), there is exactly one HTLC transaction per commitment number (CH-24):

| Field | HTLC-success | HTLC-timeout |
|---|---|---|
| version | 3 | 3 |
| input | the payment output, nSequence 1 | the same |
| lock time | 0 | `cltv_expiry` |
| output 0 | the payment's amount, to the second-stage script below | the same |
| output 1 | X's HTLC anchor, 330 sat (5.3) | the same |
| fee | 0 | 0 |
| witness | `<Y's sig> <X's sig> <preimage> <leaf> <control block>` | `<Y's sig> <X's sig> <leaf> <control block>` |

Second-stage output: internal key `revocation_pubkey` (Y's revocation basepoint with X's per-commitment point), one leaf `<local_delayedpubkey> OP_CHECKSIGVERIFY <to_self_delay> OP_CHECKSEQUENCEVERIFY`, with `to_self_delay` = W on the host's HTLC transactions and `W_host` on the member's [S: groundwork 1.1, "HTLC Second Level Transactions"].

### 5.2 Signatures

**CN-12.** Both sides sign each HTLC transaction with BIP 340 signatures under **`SIGHASH_ALL` (0x01)**, as merged `exit.md` CH-24 and CH-19 require (review rev152a M1): the whole transaction, a 65-byte witness signature. On the wire the signature travels as 64 bytes and the receiver appends 0x01, as simple taproot channels do with their own sighash byte. A party MUST refuse an HTLC signature that does not verify under 0x01, and MUST NOT produce one under any other type: not `SIGHASH_DEFAULT` (0x00), not `SIGHASH_SINGLE|SIGHASH_ANYONECANPAY` (0x83, which the extension uses), not `SIGHASH_SINGLE` (0x03). A refused signature leaves the channel state unchanged and fails the channel (13.3; SIM-CH-19).

**CN-13. One commitment per number, once journaled** (rewritten 2026-12-08, revchb M3). Each side MUST sign exactly one HTLC transaction per payment output of the other side's commitment, and MUST journal the commitment's txid and every HTLC transaction's txid with its signatures before sending them (S1; CH-24). Once a side has journaled its signature on the other side's commitment n, it MUST NOT sign any other commitment n of the other side, except, for the sender, a commitment n that the receiver refused with `update_refused` (7.4) and so never completed (fix round 2, revcha R2-L1); the sender keeps the first version until n is revoked (7.4, qr197 H1), and every re-sent `commitment_signed` for n MUST reproduce the journaled commitment txid and HTLC txids (the signatures may differ; the txids may not). The receiver of a `commitment_signed` for a number it has already completed checks the same (CN-8): a different commitment or HTLC transaction is refused and the channel fails (13.3). A `commitment_signed` for a number the receiver has neither completed nor journaled, such as the host's re-sent commitment n after a refusal (7.4, CN-8), is a new proposal and is checked as one. **Why the commitment's txid too:** if the member co-signed two different host commitments `n_h + 1`, one secret would revoke both, but the tower's state blob is keyed by the S1 txid and its second-stage penalties name the S1 HTLC txids; the host could revoke and then publish the other variant, which no tower recognises.

**CN-14.** The member (reader) MUST verify every host HTLC signature it receives against the HTLC transaction it built itself before it revokes its previous commitment (9.4).

### 5.3 The HTLC transaction's anchor

As `exit.md` CH-25: one P2TR output of **330 sat**, keyed to the broadcaster (`A_m` for the member's HTLC transactions, `A_h` for the host's), never a keyless P2A. It is funded by the host: the payment output carries its amount plus 330, taken from the host's main output (4.5), on both commitments. At every update the broadcaster pre-signs and journals an anchor-only child of each of its own HTLC transactions, as 4.4 for the commitment. Bitcoin Core 28.0 or later is needed to relay them (TRUC, one-parent-one-child, a zero-fee parent).

### 5.4 Topology

An HTLC transaction is version 3, pays no fee and spends a version-3 commitment: under BIP 431 it can enter a mempool only after its commitment confirms, with its anchor's child as its one descendant. The broadcaster sends it as a package with that child (`exit.md` 10.5, `gz_chain_broadcast_package`).

**Rationale for section 5.** Signing over the whole transaction fixes the HTLC transaction's txid when the state is signed, so the member can pre-sign the second-stage penalty against it at revocation and a key-less tower can hold every penalty of the state (`exit.md` P6, `watchtower.md` 2.2). The cost is BOLT's batching of HTLC claims with fee inputs; the anchor replaces it, keyed so that the host cannot pin the member's HTLC-success until the payment's expiry and then take it by the timeout path (CH-25). This is departure D8 (15). The input's nSequence 1 is the extension's; under TRUC the commitment must confirm first anyway [R].

## 6. Fees: who pays what

### 6.1 The rule

**Register row 193, carried in full** (owner, 2026-12-07, 5:10 pm ET; carried here 2026-12-08, revcha M-1, revchb M1, SL2-A5g). The owner's words: "whoever has a real economic interest in getting the coins out pays to push them out through the P2A anchor". Its parts, and where this document carries each:
- **R is a lobby term**, default 0.1 sat/vB (100 sat/kvB), and a member's join conditions may require a higher floor (`terms.md` 4.4; DESIGN-2-BUILD TM-1, SR-5). Here: `commit_feerate` ≥ R (CN-15).
- **The host pre-pays R**: every pre-signed channel transaction's fee at `commit_feerate` and every anchor (this section).
- **Above R, whoever wants the coins out pays**: the host before E, the payee from its own payout from E (`exit.md` 5.1, 5.3, 6.4). On the channel's transactions: the host's commitment through its P2A by the host before E, and from E by the member (through the P2A, or by a child on its `to_remote`) within its gain (`exit.md` 6.4; revcha L-1); the member's commitment and its HTLC transactions by the member, through its **keyed** anchor, not a P2A (a departure from the mechanism, not the principle: D25, CN-D16); penalties and sweeps from their own value.
- **No multiple pre-signed rates** (owner decision 3 stands): one pre-signed rate per transaction. The only pre-signed series in this document is the penalty ladder, the owner's exception for penalties only (Q2, conditional approval 2026-12-17): 4 rungs on the `to_local` and second-stage penalties, 1 on each payment-output penalty (10.3a). The designer's several-rate client commitment is not adopted (D24, CN-D17).
- **Each member is shown its worst-case exit cost before joining and may refuse** (`exit.md` 5.10; DESIGN-2-BUILD TM-3, TM-4). The commitment's own part is 6.4 here.
- **The host's commitments also pay at least R**: CN-15 and CN-15a.

**The host pre-pays, at `commit_feerate` (at least R) and through the anchors it funds, every fee and every anchor on every pre-signed channel transaction**; the member's balance never pays one. One bounded exception: a payment the member offers below `htlc_min` is trimmed and, if the channel goes on chain while it is pending, its amount goes to the fee as BOLT 3; it counts toward L6's `UNPROTECTED_MAX` budget (rev152a L-7, rev152b L2). A penalty pays its fee from what it sweeps, and a sweep of one's own output pays from that output. A party that wants a transaction confirmed faster than its pre-signed fee allows pays the difference itself, with a child (`exit.md` 5.1, 5.3).

| Transaction | Pre-signed fee | Anchor | Who pays the real fee at exit |
|---|---|---|---|
| Host's commitment | `commit_feerate`, from the host's output | P2A 240, host's | The host before E (H-1). From E, whoever wants it confirmed (row 193): the member through the P2A, or by a child on its `to_remote`, within its gain budget (`exit.md` 6.4; revcha L-1) |
| Member's commitment | `commit_feerate`, from the host's output | member-keyed 330, host-funded | The member: the anchor-only child, then its own coin |
| HTLC transactions | 0 | broadcaster-keyed 330, host-funded | The broadcaster: the anchor-only child, then its own coin |
| Penalties (the member's against the host) | from the swept value, the ladder (CH-5, CH-17) | none | The member, from the swept value |
| Sweeps of `to_local` and second-stage outputs | from the output | none | Its owner |
| The member's claim on the host's commitment (direct leaf) | from the payment's value | none | The member, from the value |

### 6.2 The commitment fee rate

**CN-15.** `commit_feerate` is set by the host and is at least the factory's tree fee rate R (term 32; `exit.md` 5.1; default 100 sat/kvB, 0.1 sat/vB): register row 193, "the host's commitments also pay at least R". R itself is at least the member's own floor, checked at joining and at signing (DESIGN-2-BUILD SR-5, TM-1; `safety-rule.md` C8), so CN-15's bound is in effect max(R, the member's floor). It starts at the value in the host's terms and changes only by `update_fee`, which only the host sends (BOLT 2). The member (reader) MUST refuse (fail the channel, 13.3) an `update_fee` below R, above its own ceiling (`exit.md` open point 18; a member always has one: none is refused at setup, rev2nd197 L-3), or one that would leave the host's side below CH-14's floor (7.1). The fee never comes from the member's output, whatever the rate.

**CN-15a. The rate check on every host commitment** (`docs/design-2026-12/EXIT-FEES.md` check C1, option I's mechanism). Before it co-signs a host commitment, the member (reader) MUST check that the commitment's own fee rate (its fee over its own virtual size, without any child) is at least R, and that its anchor is present (4.4); otherwise it does not sign (the update is refused, 7.4). Its own commitment is checked the same way. With R at the market rate, the host's latest commitment is mined once the market falls to R, so it cannot be held in mempools to stall the channel's payout at E at no cost (EXIT-FEES B-28). Which R the host must pay is the owner's choice (EXIT-FEES `[CRITICAL]`); the check works at any R.

**CN-16.** A commitment fee of zero is not used: a commitment that pays the 0.1 sat/vB minimum relays alone on Bitcoin Core 29.1 and later, so in calm conditions neither side needs package relay, which only one public server offers today (`exit.md` 5.8). **This departs from the designer** (D7, CN-D5).

### 6.3 The exit-fees design

The exit-fees design note (`docs/design-2026-12/EXIT-FEES.md` draft 2, merged with pull request #150 on 2026-12-07) asks one thing of this document: the member's rate check on every host commitment it co-signs (its C1), here CN-15a, with CH-14's host floor including that fee (7.1). Its other points (the host pays before E by forcing; P2A payouts and the own-output bump from E; option I's rate R left to the owner; no payout ladder) concern the tree and the payouts and are consistent with 6.1. If the owner sets R above 0.1 sat/vB, `commit_feerate`'s floor rises with it (CN-15).

**Rationale.** The designer puts the burden of unilateral close on the host: "the burden of unilateral close is placed on LSPs" (topic 1242 post 1 [S]); "force the LSP to handle unilateral closes and pay for them" (topic 1143 post 26 [S]); and "If clients do not have an existing onchain UTXO with which to pay fees, …" (topic 1143 post 16 [S], quoted verbatim; rev152b N3). BOLT 3 already makes the opener pay the commitment fee and the anchors [S: groundwork 1.2]; the host is always the opener here. **The designer's channels have 0-fee commitments**: "With 0-fee commitment transactions, *which* participant pretends to be the initiator and which one pretends to be the acceptor becomes irrelevant" (topic 1242 post 1, "Necessary BOLT Extensions", under `channel_factory_identifier` [S]; draft 1 wrongly said this was not found, rev152a M4, rev152b M1). So a fixed, host-paid `commit_feerate` is a [DEVIATION] from the designer (CN-D5), as well as from BOLT 3's `zero_fee_commitments` ("`shared_anchor` Output").

### 6.4 The member's cost to put its commitment on chain

(Added 2026-12-08, revcha M-2, revchb M2; owed to `exit.md` 5.10's `C_leave`, DESIGN-2-BUILD TM-3, and `docs/SLICE-2-PLAN.md` SL2-F3. Sizes are [R] until vector V-CH-14.)

When the member leaves alone (`exit.md` 6.3), after the tree steps that `exit.md` 5.10's `C_leave` already counts, it publishes its latest commitment, claims its payments, and sweeps its `to_local` after `W_host`. At a planning rate r (sat/kvB), with the conventions of `exit.md` 5.10:

```
V_cm(k)       = 197 + 43·k vB          the member's commitment, both main outputs and the anchor, k untrimmed payment outputs
V_ao          = 82 vB                  the anchor-only child (4.4)
V_wc          = 169 vB                 a child spending the keyed anchor and one P2TR coin, one P2TR change output
f_cm          = fee_commit at commit_feerate (4.5)
C_commit(r,k) = 0                                              if ⌈r·(V_cm(k) + V_ao)/1000⌉ ≤ f_cm + 330
              = ⌈r·(V_cm(k) + V_wc)/1000⌉ − f_cm − 330          otherwise (needs a wallet coin)
C_sweep(r)    = ⌈r·V_sw/1000⌉,  V_sw ≈ 137 vB                   the to_local sweep by its delay leaf, from its own value
C_pay(r)      = max(0, ⌈r·(V_htlc + V_wc)/1000⌉ − 330) + ⌈r·V_sw2/1000⌉
                                                               per payment claimed through its own HTLC transaction, and the sweep of its second-stage output
```

**For the join screen**, `exit.md` 5.10's `C_leave` adds `C_commit(r, 0) + C_sweep(r)`: payments are bounded separately by L6 and L7, and the screen's figure is for the member's balance. **For the exit planner**, the actual k and `C_pay` for each pending payment whose claim needs the member's own HTLC transaction are added. Worked, T1-4 at R = 100 and r = 10,000 sat/kvB [R]: f_cm = ⌈100 × 197/1000⌉ = 20 sat; `C_commit` = ⌈10,000 × 366/1000⌉ − 20 − 330 = **3,310 sat**; `C_sweep` = **1,370 sat**; so `C_leave` with the commitment = 10,626 + 3,310 + 1,370 = **15,306 sat** without a pin. As `exit.md` 5.10 says of `C_E`, the part above the anchor-only rate needs a wallet coin: a coinless member waits for calm fees, and its balance is delayed, not lost, since the host's paths on the member's commitment wait `1 OP_CHECKSEQUENCEVERIFY` and its own revoke path needs a secret the member never reveals for its current state (4.4). `V_htlc` and `V_sw2` are fixed with V-CH-14.

## 7. Limits: reserve, the in-flight cap and the number of payments

### 7.1 Reserves

- **The member has no reserve.** `channel_reserve_satoshis` toward the member is 0 (topic 1242 post 2 [S, re-read 2026-12-08 for revchb N1]: "The LSP does not impose channel reserves on the client (i.e. 0% reserve on the client side, but non-0 on the LSP side)").
- **The reserve on the host** that the same sentence and 1242/1 ("the clients do impose a minimum reserve on the LSP … then the LSP always has something to lose at the timeout" [S]) assume is the member-imposed `host_reserve` of 7.2: 0 by default, the member's opt-in (owner OD-16 (b), 2026-12-13; CN-D18). P(r) below is a fee reserve for the payout, not that reserve.
- **The host's side has a floor** (CH-14 as merged, plus the commitment fee that EXIT-FEES section 9 asks for, proposed as an amendment of CH-14 in `exit.md` 10.1's note; rev152a N-4): the host (writer) MUST keep `B_h` at or above max(P(r), 330) + the commitment fee at `commit_feerate` + the anchor + 330·|H| + `topup` (4.5) on both commitments, so it never offers a payment, or sends an `update_fee`, that breaks it. The member (reader) refuses an update after which the host's output on either commitment cannot fund those (L10; `watchtower.md` WT-T27).

### 7.2 The member's balance cap (CH-14)

The member's wallet MUST NOT let its balance plus its pending incoming payments exceed its capacity `channel_sat`. The reserve P(r) stays on the host's side and is never paid to the member over the channel.

**The member-imposed host reserve** (owner decision OD-16 (b), 2026-12-13; `terms.md` 4.2a "The opt-in host reserve", which specifies it in full; the spare and the decision: `docs/design-2026-12/SPARE-LIQUIDITY.md` 6). The designer's incentive rests on "the clients do impose a minimum reserve on the LSP" (Delving topic 1242 post 1 [S]), and his nodes carry "any channel reserve imposed by clients on the LSP" (topic 1143 post 26 [S]). Gazpacho makes it the member's choice: **`host_reserve` is 0 by default.** With the member's `require_host_reserve` on, `host_reserve` = C_leaf at the member's `planning_feerate` when it joined (the bump of its channel payout above R: 2,337 sat at 10 sat/vB with R = 0.1 sat/vB, at any member count), at most ⌊`channel_sat` / 2⌋, declared in the member's `join` (`messages.md` 6.3 record 10) and refused there by the host if above that bound, before anything is signed. The member (reader) MUST NOT accept an update that leaves its balance plus its pending incoming payments above `channel_sat − host_reserve` (check L2a below). **It is a channel term**: fixed at `join`, sent again in the member's `accept_channel` (8.2), and never changed for that channel, whatever the member later does to `planning_feerate` or the setting. **Its field:** `host_reserve` travels as BOLT 2's `channel_reserve_satoshis` (record 34), the reserve the member imposes on the host, with this document's meaning: the member's balance plus its pending incoming payments stays at or below `channel_sat − channel_reserve_satoshis`; so the host's side keeps at least `host_reserve` + P(r) of the channel output, as well as 7.1's floor. The host (writer) MUST accept any value from 0 to ⌊`channel_sat` / 2⌋ and MUST route by it, offering no payment that L2a would refuse; it MUST NOT refuse the open, or abort the round, because of record 34 (it arrives after every partial signature, 8.1); a record 34 that differs from the seat's `join` record 10 is saved as evidence and routed by the larger. The host's open handler and the channel engine's default are 0. A channel opened before this rule keeps its saved value (0).

### 7.3 The in-flight cap

Before it **commits** an incoming payment (signs a commitment that contains it) and again before it **releases its secret**, the member checks, in this order:

| # | Check | Source | Fails how |
|---|---|---|---|
| L1 | The factory is a design-2 factory (the zero-balance gate) | 14 | **Refuse** at commit (CN-17: no incoming payment is ever committed in a non-design-2 factory); at release, when the gate failed after the commit, the member already holds that payment, so CN-18 applies: the channel freezes and the payment is **not** failed back; its secret is kept (S4) and never sent, for the member's claim on chain (rev152a M3; 2026-12-12, D-cn18-1, tentative: this row said "fail back", which lowers what the member is owed, against CN-18 and `safety-rule.md` 12) |
| L2 | Balance + pending incoming ≤ `channel_sat` | CH-14 | Refuse at commit; at release it already holds, since nothing raises the sum between the two (revchb L4) |
| L2a | Balance + pending incoming ≤ `channel_sat` − `host_reserve` (7.2; OD-16 (b), 2026-12-13: `host_reserve` 0 unless the member opted in, `terms.md` 4.2a) | CH-14, `terms.md` 4.2a | Refuse at commit; at release as L2 |
| L3 | Number of payment outputs on either commitment ≤ `max_accepted_htlcs` (7.5); a payment whose removal is not yet committed still counts (rev2nd197 L-2) | BOLT 2 | Refuse |
| L4 | Value of pending incoming ≤ the member's `max_htlc_value_in_flight` toward the host; default the capacity (CH-OP-4) | BOLT 2 | Refuse |
| L5 | Until a counting copy has acknowledged a write for this channel, balance + pending incoming ≤ `UNPROTECTED_MAX` | CH-20 (a) | **Refuse** at commit (CH-20 (a): the wallet "refuses"); at release as L2 (revcha L-2, 2026-12-08) |
| L6 | **One budget for unprotected value**, on each commitment: (a) trimmed pending payments, incoming and outgoing, (b) untrimmed pending payments below `htlc_safe`, and (c) L7's payments, together ≤ `UNPROTECTED_MAX`. The member also MUST NOT send an `update_add_htlc` that would exceed it | CH-25 (iv); BOLT's dust exposure | Refuse |
| L7 | Incoming payments whose claim needs the member's own HTLC-success count toward L6 and are shown "not protected on chain" (a) for a coinless member, while the fee estimate for the blocks before their date is above the anchor-only package rate (5.3); and (b) for any member, while no server the member counts (`exit.md` 4.6) has accepted a package from this wallet within the last `PKG_CHECK` blocks (default 144; CN-OP-9), since a zero-fee HTLC transaction relays only as a package (5.4; revcha M-3, 2026-12-08) | CH-6, CH-25, P-1 | Refuse (at commit); fail back (at release, when the estimate has risen or the package check lapsed since) |
| L8 | The expiry rule: `h ≥ tip + (n + 1)·A + (B − 1) + M`, and the tip before `host_stop_credit` (`exit.md` 4.4; INTERIM's `payments_stop_at` never applies, since no INTERIM factory commits a payment, rev152a L-3); invoices carry `min_final_cltv_expiry_delta` at least `(n + 1)·A + (B − 1) + M` | `exit.md` 4.4, CH-9 | Fail back |
| L10 | After the update the host's output on both commitments still holds its whole floor: max(P(r), 330), the commitment fee at `commit_feerate`, the anchor, 330 sat per untrimmed payment and any `topup` (7.1; rev152a L-1) | CH-14 (B-L8); `EXIT-FEES.md` C1 | Refuse |
| L9 | Before release only: the payment is **irrevocably committed** (9.1, BOLT 2): present in the host's latest commitment, which the member co-signed, and in the member's latest, with every earlier commitment of either side that lacks it revoked (BOLT 2: "until the corresponding HTLC is irrevocably committed in both sides' commitment transactions: MUST NOT send an `update_fulfill_htlc`"; rev152b R2-M1); no host commitment below the current number unrevoked; and, when the member's balance plus pending incoming payments after the update would exceed `UNPROTECTED_MAX` (the quantity of CH-20 (a); rev152a L-4), every penalty-record entry up to this update acknowledged by a counting copy | CH-12, CH-20 (b) | Wait; fail back if L8's date passes |

The member's outgoing payments are bounded by its balance and by the host's limits toward it (BOLT 2); they need no cap of the member's own, since an outgoing payment risks only what the member chose to pay.

**The host's own timing for payments the member offers** (2026-12-08, revchb L2; the designer's `csv_delta`, "how early to close the channel factory if an HTLC is about to time out", topic 1242 post 1 [S]). For a payment the member offers, the host must be able to claim it on chain, publishing the member's whole path, before its `cltv_expiry`. The host (writer) MUST NOT forward a member-offered payment whose `cltv_expiry` less the outgoing `cltv_expiry` is below `(n + 1)·A + (B − 1) + M` (`exit.md` 4.4), and MUST go on chain for it by `go_on_chain_by` (`exit.md` 4.4). This protects the host's money only; it is stated because this document fixes both sides' rules (1.1).

### 7.4 Refusing

- **Fail back** means: the payment is committed as BOLT 2 requires, and the member never fulfils it and fails it with `update_fail_htlc` at once. It credits nothing.
- **Refuse** means: the member MUST NOT sign a commitment that contains the update. It answers with `update_refused` (the update's id and a reason; a Gazpacho message, CN-OP-1), and the host removes the update from both commitments before its next `commitment_signed`, which carries the **same** commitment number n, since no commitment n was completed (CN-8: a refused commitment uses up no nonce and produces no partial; rev152a M2; SIM-CH-20), as upstream's `channel_rollback_htlc` does [C: upstream `channel.h`]. A host that limits itself correctly (CH-14, CH-25 (iv): "the host (writer) MUST NOT offer one") never meets a refusal. This is departure D18 (15).
- **A refusal after the host signed** (fix round, qr197 H1; tentative). When the refusal crosses the host's `commitment_signed` for n, the member holds that first version of n, valid until it revokes n, and a member that refused anyway may complete and publish it. The host MUST therefore keep that version (its txid and state, with S1) and every refused payment in it in its log, in no new commitment, and MUST NOT fail such a payment upstream until the member has revoked n. One such version at a time: a refusal of another signed commitment before n is revoked fails the channel, with everything kept. A refused payment's id is never offered again, on either side, also across a reconnection (SIM-CH-20b to 20d).
- **The channel fails** (13.3) when the host signs or keeps an update the member refused, sends a `commitment_signed` that does not verify, or sends an `update_fee` out of 6.2's bounds. The member raises an attention code, sends `close_request` (CH-21), and MUST NOT fulfil anything after that.

### 7.5 The number of payment outputs

`max_accepted_htlcs` is a channel term each side sets toward the other at opening; **1.0.0 default and maximum: 4 in each direction** (so at most 8 payment outputs per commitment; 12 until 2026-12-17, the ladder profile, 10.3a). The member (reader) refuses a host that asks for more. It sizes the tower's fixed `state_blob_size` (`watchtower.md` 2.2, 11.2 here) and keeps a commitment well inside TRUC's 10,000 vbytes. It stays a per-member term: a member that needs more (a point of sale) would send a larger one with a larger blob, which this build does not offer.

**What the cap means in use** (2026-12-17). Each payment holds one slot: the host gathers a multi-part payment and offers the member one payment, and an outgoing payment leaves the host in one part (`payment.md` PW-17), so a multi-part payment never takes more than one of the member's slots. Incoming slots clear within `hold_max_s` (600 s, PW-D6). An outgoing payment holds its slot until the payment downstream settles: seconds normally, up to its expiry if a node downstream stalls it, the one way slots stay taken. With 4 of its payments pending the member's wallet refuses a fifth **before anything is signed or saved**, with the reason `too_many_pending` ("4 payments are still on their way; wait for one to finish", `local-api.md` 17); the channel engine refuses it too (`gz_che_add`). An incoming payment above the cap is refused by the host before it is offered (the host never offers a fifth, L3), and the payer sees a failure it may retry.

**L8 at release** (rev2nd197 L-1; [UNCLEAR], tentative). At release L8 is checked again with the commit-time bound, so a payment offered at the least expiry is failed back if a block passes before its release. This costs liveness only: the bound is the time an on-chain claim needs, and a released payment is final (12.1). A shorter release-time window waits for `exit.md` 4.4 to give the claim time on its own.

**Rationale for section 7.** Each cap answers one named loss: L2 the payout at E paying less than the balance; L5 a host returning an old backup (T3) before any copy exists; L6 and L7 payments the member could not claim on chain (L7 (b): a released payment on the member's commitment whose zero-fee HTLC-success no counted server relays cannot be claimed before `cltv_expiry`, and the host's timeout path takes it, CH-12's loss with a host gone before E); L8 the deadlines; L9 the host closing with an older commitment that lacks the payment. Members only send and receive, so the incoming direction carries the rules. The cap on the number of payments is low because every payment output costs two ladders in every tower blob, padded to the largest state (decision CN-D6).

### 7.6 The release gates and no refusals (RG; pending G1 to G5)

**[TENTATIVE] Spec pass of #359 (`docs/design-2026-12/NO-REFUSALS.md` on branch `no-refusals`, head `b4812289`), 2026-12-22; SAFE lane.** Built on the owner's decisions and working assumptions of 2026-12-21 and 2026-12-22 (`docs/MILESTONE-PLAN.md` 22, rulings 1 to 101), which the owner has not reviewed as written here. Nothing here is locked. Every choice that rests on a ruling, or that the designer's posts and the specs do not settle, carries a **D-gatespec-n** row (7.6.17) naming the ruling it depends on. It is written against `main`: #354 and #361 (`claim-build-1`, `claim-build-2`) are not merged, nor are #359, #369, #373 and #374, and every place to re-base once each merges (or, for #373, once it is approved) is a row of 7.6.16.

**RG-0. The hard gate: no refusal is removed in code by this text.** Every rule of this section that removes or softens a refusal is **pending**: it takes effect in a build only when all five gates below are in code, merged and tested **in that build** (their tests, 7.6.15, green in CI on that head). Until then section 7.3, `exit.md` CH-20 (a) and CH-25 (iv), `payment.md` PM-3's invoice cap, `safety-rule.md` option C and every row of 7.6.1 marked "goes" or "short wait" keep refusing **exactly as written on `main`**. The pull request that removes a refusal from code is the one that turns its HH-17 cases green (checklist 38), and it is not opened before G1 to G5 have merged. **This section does not lift the balance gate** (section 14, `safety-rule.md` 12, #215 and G43): the change that lifts it waits for the same five gates and for its own conditions.

| Gate | What must exist in code | Its rules here | Its tests (7.6.15) |
|---|---|---|---|
| **G1** One unsettled payment at a time | While one released payment is unsettled on a channel, the next release **waits** (C2), per channel and per payment hash across channels | RG-8 to RG-10 | CS-22, CS-14, HH-17b; mutant `nr-c2-off` |
| **G2** The claim ladder signed and journaled at release | At every release the ladder is built through the signer and journaled before anything leaves; a covered payment's host rung signatures arrive in `claim_rung_sigs` (1062), which the host sends when the payment's release step comes (RG-11 step 2), are checked, sealed into the tower blob and journaled; no journaled ladder, no release | RG-11 | CE-4's unit tests and V-CH-15; SG-2's refusals; CS-20; the claim-gates test (no fulfil after a refused ladder or a failed journal write); HH-W6; HH-17m (a covered payment waiting its turn is never "cover denied") |
| **G3** A tower acknowledgement of blob and seal before release | Before the fulfil, at least one counting tower acknowledges the claim blob (`blob_kind` 4) and its seal (`watchtower.md` 2.8); **no seal leaves the wallet before every `stored` the member's mode requires** (RG-12a); the one-of-two and towers-down rules wired | RG-12 to RG-14 | CS-16, CS-24, HH-17f, HH-17k, HH-17l; SIM-CH-8; mutants `rg-seal-before-acks`, `rg-fail-back-after-seal` |
| **G4** The release budget counts the payment being released | Every check made at release compares with the candidate payment added | RG-15 | the unit test at an empty budget with one payment above it; the mutant of the candidate term |
| **G5** The climb on non-inclusion | Every holder of a claim ladder runs the pre-signing map's tower procedure for claim ladders, by reference (RG-16), with RG-16's invariants asserted | RG-16 | CS-13, HH-17j; mutants `nr-highest-rung` (capped form), `nr-estimate-climb`, `rg-backed-one-source` |

The hold with a way out (`exit.md` 6.9) is built inside CE-3 with G3 and is tested by HH-W1 to HH-W9; it removes no refusal and so is not gated by RG-0, but it ships in no build that releases a payment without G2 and G3.

#### 7.6.1 Every refusal, and what happens to it

**Classes** (#359 1): **F** floor or economic (a refusal because the payment is small or a budget is full): the owner's rule removes these. **S** safety of the balance: kept, as a wait, a freeze or the channel ending. **T** timelock or route. **C** capacity. **P** a payment not valid for this member, as in any Lightning node. "Refuse" is `update_refused` (7.4) or an invoice not issued; "fail back" is `update_fail_htlc` after the commit. Row numbers are #359's (R1 to R63, R28 split into R28a and R28b); line numbers are `main`'s at `360ee16c` as #359 gives them.

**Under the gates: 10 places go, 2 are disclosed host terms, 1 stays as the person's opt-in, 2 become short waits, every safety check stays.** The F class is 13 places (R7, R8, R22, R33, R34, R40 to R46, R61): **10 go** (R7's untrimmed part, R8, R33, R34, R40, R41, R43, R44, R45, R61; R44 and R45 exist only once B2 is built); **2 are host terms, disclosed** (R22, R46; R47, a P row, with them); **R42**, strict mode, stays as the person's own opt-in. **The two that become short waits** are R6 (with its twin R62), the refusal at commit before a copy exists, which becomes a wait at release for the copy that ends after T_tw by RG-13, and R7's trimmed part, the dust budget, which becomes a wait at release for room in the budget. **R37 and R38** (two tower acknowledgements) stay waits but end sooner: one acknowledgement releases (RG-12). The S, T, C and P rows are kept; #374's two additions (D-lh1spec-20) are entered as R25a and a note to R24.

| # | Where (on `main` unless named) | Check | Class | Under the gates |
|---|---|---|---|---|
| R1 | L1, CN-17 | The zero-balance gate | S | Kept |
| R2, R3 | L2, L2a | Capacity, the opt-in host reserve | C | Kept |
| R4 | L3, 7.5 | At most 4 pending each way | C | Kept; C2 holds slots longer in a burst (D-gatespec-17) |
| R5 | L4 | In-flight value | C | Kept |
| R6 | L5, `exit.md` CH-20 (a) | No counting copy yet, balance + pending above `UNPROTECTED_MAX` | S | **Short wait** when a copy is configured: committed, released only after the copy acknowledges, ending by RG-13 after T_tw. With **no copy configured**: kept as a refusal at commit (RG-5; D-gatespec-8) |
| R7 | L6 (incoming), CH-25 (iv) | The unprotected budget | F | **Goes** for untrimmed incoming payments (counted in E_rel, RG-6). For a trimmed one: **short wait**, its release waits for room in the dust budget (RG-6) |
| R8 | L7 (a), (b); `gz_che_fulfill` | Coinless while fees are high, or no package check | F | **Goes** (the ladder replaces L7) |
| R9 | L8, `exit.md` 4.4 | The expiry rule, `host_stop_credit` | T | Kept (re-base: L8a, 7.6.16 RB-3) |
| R10 | L9, CH-12, CH-20 (b) | Irrevocably committed; above `UNPROTECTED_MAX` a counting copy's acknowledgement | S | Kept as a wait; its end when no copy answers is RG-13 |
| R11 | L10 | The host's floor | C | Kept |
| R12 | qr197 M1, `WHY_ENV` | The tip not yet known | S | Kept (transient) |
| R13 | CN-18 | The gate failed after commit | S | Kept (freeze) |
| R14 | the update log (64) | Full log | C | Kept |
| R15 | `local-api.md` IL-5 | The idle lock | S | Kept |
| R16 | 7.4, 13.3 | A refused update kept, a bad signature | S | Kept (the channel fails) |
| R17 to R21 | `payment.md` PM-14 2 to 5 | Onion, invoice, already paid, secret, amount | P | Kept |
| R22 | `terms.md` term 74 `payment_min_sat` | Below the host's own minimum | F (host term) | **Disclosed** at join; no member floor ever feeds it (RG-17) |
| R23 | term 76 `payment_max_sat` | Above the host's maximum | C | Kept, disclosed with R48 |
| R24 | PM-12 | The stop dates | T | Kept. *Note (D-lh1spec-20):* LH-1's caps of `c` (PM-2) and `h_out` (PW-14) lower an expiry; they refuse nothing |
| R25 | PM-4, PM-10 5a | Above `CLTV_MAX` | T | Kept |
| R25a | #374 `payment.md` PM-10 7a (not on `main`) | A payer above `H_host` on an LH-1 channel (`expiry_too_far`) | T | Kept beside R25 once #374 merges; meets only a payer that broke PM-6 (D-lh1spec-5, ruling 16) |
| R26 | PM-10 7 | The incoming delta | T | Kept |
| R27 | PM-10 6 | The fee too low | P | Kept |
| R28a, R28b | PW-12 1 | Hash held elsewhere; host or node paused | P; C | Kept |
| R29 | PW-13 | `c_ext` above `C_EXT_MAX` | T | Fixed by I-2 (#361), not here (RB-11) |
| R30 | PW-16 | `hold_max_s` | T | Kept |
| R31, R32 | #354 only: SG-1; `claim_delay` bounds | | S; T | Kept (RB-1) |
| R33 | #310 C1, L12 as proposed | Below p_min, counted in L6 | F | **Goes**: counted in E_rel (RG-6) |
| R34 | #310 9.1 item 6 | The fee estimate unknown | F | **Goes**: p_min at its fallback, the own route closed, the release goes ahead (RG-17) |
| R35 | #310 C2 | One released, unsettled payment per channel | S | **Kept: the bound of this design** (G1, a wait) |
| R36 | #310 CN-R1 | Quiet channel | S | Kept; "quiet" made precise (RG-9) |
| R37, R38 | #310 C3, 6.1 step 4 | Two towers' acknowledgements | S | Kept as waits, **ending sooner**: one counting acknowledgement releases (RG-12); none, RG-13 |
| R39 | #310 6.1 step 2 | The release deadline | T | Kept |
| R40 | #355 2.4 | The budget full; the floor rose | F | **Goes** |
| R41 | #355 D-claimfloor-7 | The host told the member's floor | F | **Goes** (withdrawn: the host is never told a floor and MUST NOT fail a payment for any member floor) |
| R42 | #347 D-wayout-9 | Strict mode | F (by choice) | Kept as the person's opt-in, off by default (RG-20) |
| R43 | #347 4.6, #355 | Backing voided at release | F | **Goes**: re-counted only |
| R44, R45 | #356 3.5, 3.3 | B2 slots full; the host short of F | F | Not built in 1.0's first milestone; when built, counted only |
| R46, R47 | `pay_extpay.c` | `payment_min_sat` and `fee_in ≥ amount` on the external path | F (host term); P | Disclosed with R22; R47 kept (it delivers nothing) |
| R48 | `PAY_MAX_SAT` = 200,000 | Production `payment_max_sat` | C | Kept, disclosed |
| R49, R50 | PM-2 `path_seq1`; S2-D8 | nSequence 1 paths; multi-part (MT-71) | T; P | Kept (MT-71 stands) |
| R51 | production `host_stop_credit` = 1 (MT-58) | Build state | T | Kept until MT-58's real dates |
| R52 to R60 | `update_fee` range; penalty file full; inbound table; close under way; pause or restore; invoice slots; amount 0; whole sats; onion cltv | | S, C, P | Kept (R53 flagged, D-norefuse-19) |
| R61 | `exit.md` 5.4 rules 4 and 6, open point 48 | A claim the climb or coin cannot defend refused through L6 | F | **Goes**: counted as unprotected (E_rel) |
| R62 | `safety-rule.md` option C | Twin of R6 | S | As R6 |
| R63 | `watchtower.md` `no_live_tower` | The next update held | S | Kept as a wait; RG-13 ends a held release |
| R65 (added here) | `COVER-1.0.md` 0W.7 (D-cover10-44); RG-11 step 2 | Smart mode returns a payment whose host cover was denied (no backing) | F (by the person's setting; ruling 52) | Kept as the person's setting (Smart, Always, Never), counted by cause with the refusals (0W.7); **never** raised for a covered payment that is waiting its turn (RG-11 step 2) |
| R66 (added here) | RG-13 | Both towers down for T_tw: held payments failed back | S | Kept as a short wait then a fail-back, the owner's ruling 8 as assumed (D-gatespec-4); counted by cause |
| *Note* | `exit.md` WO-5 | A pending leave fails unreleased payments back (`leaving`) | the person's own exit | Not a refusal: counted apart (D-cover10-46) |

**The count** (D-gatespec-1 [UNCLEAR]). #359's inventory has **64 places** (R1 to R63 with R28 split), not 45: its first draft had 45 (R1 to R45), and round 1 added R46 to R63. Every one is above. With #374's R25a and the two rows this pass adds (R65, R66; R64 is #359's pair of tests) it is 67; WO-5's `leaving` is a note, not a row.

#### 7.6.2 The rule: accept like Lightning, bounded (NR-1 to NR-5)

- **RG-1 (NR-1). The member accepts every incoming payment that fits the channel.** At commit it refuses only for capacity (L2, L2a, L3, L4, R14, R53, R54), the host's floor (L10), the gate (L1), a transient lack of the tip (R12), no counting copy configured at all (RG-5), or a payment that is not valid (PM-14, R58). It never refuses, and never fails back, because of the payment's size, p_min, the unprotected budget, backing or a missing fee estimate, except under the person's own strict mode (RG-20). [Pending, RG-0.]
- **RG-2 (NR-2). It releases one at a time** (C2, G1): RG-8.
- **RG-3 (NR-3). Releasing waits for the safety conditions:** L9; G2's journaled ladder; one counting tower's acknowledgement of the claim blob and its seal, and for a payment above 49,999 up to T_tw for the second (RG-12); the quiet channel (RG-9). These are waits. How a wait ends when it cannot be met: RG-10 (a stalled channel), RG-13 (towers down), RG-5 (no copy).
- **RG-4 (NR-4). Below its protection level a released payment is counted, shown and alerted, never refused** (RG-6, `payment.md` CA-1 to CA-12).
- **RG-5 (NR-5). No copy.** With a counting copy configured (a tower session, the person's own tower, or a folder) the member commits incoming payments as usual and releases one only if the balance after settlement stays within `UNPROTECTED_MAX`, or once a copy has acknowledged every entry up to the commit (L9). If no copy answers, RG-13 ends the wait. A folder counts for L5 and L9 only, never for L11 (it holds state; it cannot broadcast a ladder). With **no counting copy configured** (towers off and no folder, or a build without the tower client), L5's refusal at commit and PM-3's invoice cap stay; the join and settings screens say "Without a tower or a backup folder, this wallet can hold at most n sats in this channel" (D-gatespec-8).

#### 7.6.3 The exposure accounting (L6 and L7 replaced; pending)

**RG-6.** On each channel the member keeps three figures:
- **D_trim, the dust budget** (trimmed payments only, as BOLT 2's dust exposure): the trimmed outgoing pending payments plus the released, unsettled trimmed incoming payment (at most one, C2). Unreleased trimmed incoming payments are the payer's and are not counted.
- **U_unecon:** the member's untrimmed outgoing pending payments below `htlc_safe`.
- **E_rel, the released payment's exposure:** the amount p of the released, unsettled untrimmed incoming payment, if any, when it is **below its protection level**, else 0. It is below its protection level when (a) its claim's top rate is below a p_min payment's: coinless (p − 330)/152, backed (p − 330 + X)/210, with the coin reserve the same with the coin; or (b) it was released with **no** counting tower holding both blob and seal (RG-13, RG-14): flagged **device-dependent**; or (c) it is **above 49,999** and was released after T_tw with only one counting tower holding blob and seal (RG-12): flagged **tower-dependent**.

**`UNPROTECTED_MAX` bounds exactly two things**, and no text of a gated build uses it for anything else: (1) **the send cap**, D_trim + U_unecon ≤ `UNPROTECTED_MAX`: the member MUST NOT send an `update_add_htlc` that would exceed it, and releases a trimmed incoming payment only while D_trim + U_unecon + p stays within it; (2) **the balance not yet held by a counting copy** (L5 at commit with no copy configured, L9 at release). It is not a budget for incoming payments below their protection level: those are E_rel, counted and disclosed, bounded by C2.

**E_ch = D_trim + U_unecon + E_rel** is shown as "unprotected right now: n sats". Per channel and incident it is at most `UNPROTECTED_MAX` plus one payment (#359 2.5b: one payment of up to the largest the channel accepts, 200,000 in production builds, about 142,000 at most in any fee stretch since 2017). **The revoked-state bound** grows to `UNPROTECTED_MAX` + 4 × (`htlc_min` − 1), 18,876 sat at `htlc_min` = 2,220, because up to four committed, unreleased trimmed incoming payments may sit beside the dust budget (D-norefuse-21, D-gatespec-9; `watchtower.md` WT-T25's variant).

**RG-7. One payment hash, many channels.** All parts of one payment hash are released together, as one release, only while no other release is unsettled on any of those channels; E_rel counts the sum of the parts below their own levels. In 1.0's first milestone the host joins the parts into one HTLC (MT-71, PW-17), so this rule binds only once local multipath exists.

#### 7.6.4 G1: one unsettled payment at a time, a wait (C2)

- **RG-8.** While a released incoming payment is unsettled on a channel (its secret sent, its removal not yet irrevocably committed), the member MUST NOT release another on that channel, nor any payment hash with a part on it (RG-7). A payment that arrives meanwhile is committed as usual and **waits**; it is released in turn once the first settles. **It is never refused or failed back for C2, and a covered one is never reported as cover denied while it waits** (RG-11 step 2): it fails back only at its release deadline (R39), or when the channel is marked stalled (RG-10). With an honest host the k-th payment of a burst waits about k × 0.5 to 1.4 s on clearnet and k × 2 to 6.2 s over Tor (#359 2.3, a lower bound, [A]); a burst of four is released long before any deadline (about 46 blocks under (b′); the host's hold limit 600 s).
- **RG-9. Quiet** (CN-R1, made precise; D-norefuse-17). A release starts only when no update is in flight in either direction and every earlier commitment of both sides is revoked (by waiting, or by BOLT 2's `stfu`). Payments already irrevocably committed may be pending, outgoing ones included: a long-held outgoing payment never stalls releases.
- **RG-10. A stalled channel** (D-norefuse-15). Once `payment_unsettled` fires and the drop's grace has passed (3 blocks and 30 minutes from the fulfil, and a failed reestablish; `CLAIM-SAFETY.md` 1.5), the member marks the channel **stalled**: it sends `update_fail_htlc` at once for every payment held unreleased there (the payment is offered back to the host; the payer is refunded when the host fails it upstream or at its expiry; its secret never leaves); it issues no invoice or route hint for that channel; it shows "this channel cannot receive until your host settles or until <date>"; it clears the mark when the host revokes. The mark and its tip are journaled (`channel_status`, reason `stalled`, `journal.md` 9.2).

#### 7.6.5 G2: the claim ladder signed and journaled at release

**RG-11.** For every incoming payment untrimmed on the host's commitment, the release runs in this order, and a step that fails stops it with no secret sent (`CLAIM-SAFETY.md` 6.1 as #359 8.1 amends it, RB-13):

1. **Its turn has come, and L9 holds.** The payment is irrevocably committed; L9 holds (a wait; RG-13 ends it); the channel is quiet (RG-9), so the commitment n that carries it is the only unrevoked host commitment (6.7 of `CLAIM-SAFETY.md`: one ladder for one host commitment); no other released payment is unsettled on the channel or on any channel of its payment hash (G1, RG-8); and it is **the next to release**: of the payments pending, irrevocably committed and unreleased on this channel, the one with the lowest HTLC id (D-gatespec-20). Both sides compute the turn from the channel state alone (the host cannot see L9, so its view of step 1 omits it). Until then the payment is **waiting** (G1): no timer of this section runs for it, and nothing about it is refused, failed back or reported as cover denied (RG-8).
2. **A covered payment only** (the seat's cover terms say covered, `COVER-1.0.md` 0W.6 and 0W.7, ruling 50): **the host sends `claim_rung_sigs` (1062)** (`messages.md` 14.12), its signature on every rung of the claim on commitment n, **when it proposes the payment's release step**: as soon as step 1 (without L9) holds for that payment on n, unasked, and again for the new number if the payment's commitment changes before its release (one message per release, not per update). There is no request message. The member's **T_cov = 60 s** starts when step 1 holds at the member and is cancelled whenever step 1 stops holding (the payment is waiting again; it restarts when step 1 holds again). A 1062 for a number other than n, or for a payment that is not the next to release, is ignored with no state change and does not end T_cov. The member checks every signature against the rung it built itself (SG-2 extended). **Only a 1062 that is missing when T_cov ends, or one that fails the checks, is cover denied:** the payment is never released as covered and never silently released uncovered; the attention code names the host (`cover_denied`, `payment.md` CA-12), and the person's "payment without host cover" setting decides (Smart, Always or Never; ruling 52; `COVER-1.0.md` 0W.7, HH-W6; R65). Uncovered payments have no such message: the member's rungs need only its own signature (5.5 on #354). A 1062 that arrives before step 1 holds at the member (L9 still waiting) is kept for that (payment, n).
3. **Sign the ladder** through the signer (`gz_sg_ch_claims`, SG-2; #354), for commitment n, with the secret inside; derive the seal s (`watchtower.md` 2.8); build the sealed claim blob.
4. **Journal** the record `release_ladder` (`journal.md` 9.2, `0x00050020`): the ladder, the host's rung signatures if covered, the seal's derivation inputs, the claim blob's hash. Saved and synced **before** any blob leaves. The watcher's bundle receives the unsealed ladder in the same step.
5. Then G3 (RG-12, RG-12a), then the fulfil, journaled as S4 `release` with the tower acknowledgements as today.

**No journaled ladder, no release:** a ladder the signer refuses or a journal write that fails sends no fulfil. **A restart** before step 4 is durable has sent nothing (no blob leaves before step 4): the member re-runs step 3 for the same n (signing the same rungs again; a covered payment's kept 1062 is reused if its n is still current). Once step 4 is durable it re-derives s, rebuilds the blob from the journal and resumes at step 5, never at step 3 with a new ladder for the same n.

A trimmed payment has no ladder (it is fee on every commitment); G2 does not apply to it, and its release waits only for the dust budget (RG-6), L9 and C2.

#### 7.6.6 G3: a tower acknowledgement of blob and seal before release

- **RG-12. One counting tower is enough, with a cap above 49,999** (owner's package; ruling 7, ASSUMED at the recommended option; D-gatespec-3). The member sends the sealed claim blob (`blob_kind` 4) to every counting tower (at least two are configured, of distinct declared operators, neither a listed host, `watchtower.md` 7.2) and collects their `stored`. **When the acknowledgements its mode requires have arrived (RG-12a), and only then**, it sends the seal to every tower that has answered `stored`, and sends the fulfil at the first counting `sealed`. **The payment counts as released from the moment the first seal leaves.**
  - A payment of **49,999 sat or less** (default mode) needs **one** counting `stored`; it is released on that tower's `sealed`, is not in E_rel on that account, and is shown "held by one tower" until a second holds both.
  - A payment **above 49,999** (default mode) needs **two** counting `stored` (towers of distinct declared operators), waited for up to **T_tw = 600 s** from the blob's first sending; with them, both get the seal and it is released as protected. With exactly one at T_tw, the seal goes to that one tower then (not before), and the payment is released **counted in E_rel as tower-dependent**, with `payment_at_risk` (CA-2) raised at once: "this payment relies on one tower until the other answers".
  - **Strict mode** (RG-20) needs **two** counting `stored` for every payment; with fewer at T_tw no seal is ever sent and the payment is failed back.
  - After the second tower has been silent for **6 hours**, `one_tower` (CA-4): an alert, amber "one tower" on Home, and a third tower tried if one is configured or offered.
  - A tower that answers `stored` after the seal has gone out receives the seal at once; the blob and seal go to a second tower as soon as it answers, retried at every wake, before any newer blob.
  - **No backed or coin rungs on one tower** (G-5): until two counting towers hold the coinless ladder, backed and coin rungs go to the watcher only.
  - Tower independence is declared, not verifiable (`CLAIM-SAFETY.md` 6.5; D-norefuse-25); the residual is **tower-dependent: capped, disclosed** (#359's wording rule).
- **RG-12a. No seal before the required acknowledgements (MUST; D-gatespec-19).** The member MUST NOT send a `seal` (48) for a payment to any tower until it holds every counting `stored` that the member's mode requires for that payment by RG-12 (one; two; or, above 49,999 in default mode, one at T_tw). Sending the first seal **is** the decision to release: from then the member MUST NOT fail the payment back for any reason; it sends the fulfil (at the first counting `sealed`, or by RG-14). So **every fail-back of RG-13 and RG-20 applies only while no seal for the payment has left the wallet**, and a tower that has only the blob can never read the secret of a payment that is then failed back. Tests: HH-17l and CS-24; mutants `rg-seal-before-acks` (the seal sent on the first `stored` above 49,999 or in strict mode) and `rg-fail-back-after-seal`, each killed.
- **RG-13. Both towers down** (ruling 8, ASSUMED at #359's round-5 recommendation, 4.3 at `b4812289`; D-gatespec-4 [CRITICAL]). **No** counting tower answers `stored` for the payment's claim blob for **T_tw = 600 s** from its first sending (each tower retried, a third tried if configured), so no seal has left (RG-12a). Then, one payment at a time:
  - **by default** (option (b)): the payment is **failed back at T_tw** (it returns to the sender), its secret never sent; `towers_down` (CA-3) is raised;
  - **only when the person has declared an always-on watcher (a desktop) or their own tower** (option (c) for them alone): a payment **below 50,000** that **L9 allows** (the balance after settlement within `UNPROTECTED_MAX`, or another counting copy, such as a folder, has acknowledged) is **released, resting on the device**: counted in E_rel, flagged **device-dependent**, `towers_down` (CA-3) raised and `payment_at_risk` while unsettled; a payment of 50,000 or more, or one L9 does not allow, is failed back at T_tw, its secret never sent;
  - in **strict mode** (RG-20) every such payment is failed back at T_tw, whatever is declared.
  L9 is not loosened: with no copy at all, a release under (c) goes out only while the balance after it stays within `UNPROTECTED_MAX`, so at most `UNPROTECTED_MAX` less the balance (#359 4.3 (c)). Under (c) the residual is **device-dependent: capped, disclosed**, and targetable (a release T_tw after commit tells the host it rests on the device). A declared watcher selects (c); it is never a counting tower for RG-12 or G-5 (`watchtower.md` 7.2; D-gatespec-21). The person's own tower, when it answers `stored`, is a counting tower and this case does not arise. Option (c) for every member (#359's round-4 recommendation, withdrawn in round 5) is kept as an owner option in D-gatespec-4, not in force. **With LH-1 (#374):** while both towers are down every settlement also runs under LH-1's soft late-blob gate, LC-4 (`LATE_ACK_TIMEOUT_S`), with "late-host protection off" journaled and shown for each such update; so under (c) at most one such payment per channel is released and it stays unsettled until a tower answers (#359 2.9; `LH1-STUDY.md` 3.1a cites this rule back, RB-16).
- **RG-14. A seal sent and not acknowledged.** Once a seal has left (RG-12a) and no counting `sealed` arrives within T_tw (the tower died between blob and seal, or withholds `sealed`), the member sends the fulfil anyway (the secret may have been read; holding it gains nothing), counts the payment in E_rel as device-dependent until a counting tower holds both, and retries at every wake. Never a refusal and never a fail-back. This is the tower-dependent residual the mode accepted when it sent the seal (HH-17k, HH-17l).

#### 7.6.7 G4: the release budget counts the payment being released

**RG-15.** Every quantity checked at release includes the candidate payment: L9's balance after the release (the payment was pending, so it is already in the sum before the release), the dust budget D_trim + U_unecon + p for a trimmed candidate, and E_rel and E_ch with the candidate counted when it will be exposed. A check that compares the budget without the candidate is a fault (G4's unit test and mutant). Under #354 (critic round, LT-01 (e)) this is `released_exposed` with D-354-7's hold for the copy; in a gated build E_rel replaces that hold for an untrimmed payment (RB-2, RB-10).

#### 7.6.8 G5: the climb on non-inclusion, by height

**RG-16. G5 is normative by reference** (D-gatespec-6 [UNCLEAR]). Every holder of a claim ladder (a tower, the locked watcher, and the wallet when it sends a pre-signed rung) runs **the pre-signing map's tower procedure for claim ladders as finally approved**: `docs/design-2026-12/PRESIGN-MAP.md` (#373, branch `presign-map`), section 4.3's claim row and 4.6's TR-2 to TR-8, read at its latest head (`4e951946`, fix round 4, 2026-12-22). **#373 is still in review:** until it is approved this section restates no tower rule of its own, and its text is re-checked against the approved map before any G5 code merges (RB-15). This spec needs, and its tests assert, only these invariants of that procedure:
- **(i) Rungs by block height, on the schedule, never above the current height's rung.** Rung j of the ladder matures at c + 1 + 2j (c the confirmation height of the host commitment n that carries the payment, the seal opened). A holder never sends a rung above the highest rung of the send set matured at its current height (the height schedule is a cap, not a start); a rung refused as non-final makes it step down at once. Within the cap it starts where the map says (the lowest matured rung that clears, so a holder that wakes late in a calm market burns nothing) and climbs one rung per block in which the claim stays unmined, so a censor that leaves the claim out meets a higher rung as each matures, and the coinless top (fee p − 330) is on offer from c + D/2 + 1 until the host's timeout at c + D.
- **(ii) Ordinary rungs climb on the highest reported height, with a slow clock fallback.** Every coinless claim rung, and every "blocks unmined" count that moves one, follows the highest checked height any one counted source reports, or the map's clock tip when no source has shown a new header for a while (TR-7: after 30 minutes, one block per 5 minutes); so one stale, lagging or silent server cannot hold a claim back.
- **(iii) Backed rungs and the last late rung only on a confirmed height.** A backed or coin rung (`safety-rule.md` AX-3, AX-4), which spends the member's balance or coin, and the last late rung of LH-1's ladder (V − 330), go only on the map's confirmed height (the own node, or two counted servers agreeing on a header), never first, and only from holders that are not alone (RG-12); unconfirmed, the holder stays on the coinless top and alerts. So one server's headers can never trigger them.
- **(iv) No decision on one server's mempool answer.** No rung is sent, skipped, raised or held because one server reports a transaction in, or absent from, its mempool: the climb counts blocks; a higher rung of the same ladder seen anywhere is left alone and logged `rung_ahead` (TR-5); a fee reading takes the higher of the servers and moves a rung only below the cap.
- **(v) Never against a revoked commitment** (G-4): at the host's revocation of n the member replaces n's claim blob with n's penalty blob at every tower holding it, before or with the claim blob for n + 1, and a holder that has n's revocation never broadcasts a rung for n.

Where the map and this list differ, the map as approved governs and this list is corrected (RB-15).

#### 7.6.9 The protected floor p_min: a line disclosed and aimed at, never a refusal

**RG-17.** p_min = max(the row, 330 + 304 × L), L the highest level the block median held for D/2 blocks in the last 90 days (`CLAIM-SAFETY.md` 9.1 item 5); without usable fee history (fewer than two counted servers), p_min = max(the last p_min, 150,000, the row) and the own route is closed, but **the release goes ahead** (R34 goes). Recomputed at most every 144 blocks. The row is read from the factory's **active plus dying period**, not from the time to E (so LH-1's later E does not move it):

| Active + dying period | Row | Status |
|---|---|---|
| 33 days or less (the standard 30 + 3-day factory) | **50,000** | **DECIDED** (owner, 2026-12-22; ruling 10). Misses 1.87% of 33-day windows since 2017 and 2.37% in 2024–2026 (#359 2.5a), a trade against #310's 1.64%, accepted by the ruling. The 31- and 32-day factories in this row are tentative under ruling 11: #359 2.5a's table puts 31 to 60 days at 78,000 (D-gatespec-5) |
| 34 to 90 days | **78,000** | ASSUMED (the owner's tentative A1b); ruling 11 OPEN (D-gatespec-5) |
| above 90 days | the no-history value, **150,000** | **[UNCLEAR], not computed** (D-gatespec-5): no study computes a row above 90 days (#355 5.2 stops at 90; ruling 11 covers 31 to 90); this is P_none, the no-fee-history value (#310 9.1 item 5, #355 rule 6), reused until a row is computed. A floor refuses nothing, so the higher line only discloses more and aims backing higher |

p_min never refuses and never fails back a payment (R33, R40, R41, R43 go). It is **the line the join screen discloses and backing aims at**. The host is never told it (R41).

**RG-18. A8 against A9** (ruling 6, OPEN; D-gatespec-2 [CRITICAL]). Tentatively **option (a), no cap**: every payment is accepted and released; a released payment below p_min is E_rel, one per channel at a time, below p_min. Option (b), a cap at 49,999 under which a payment from 50,000 up to p_min that neither backing nor the coin reserve lifts is failed back within 10 minutes, is recorded only as the alternative text of L12 (7.6.13); it is not in force. HH-12's rows 9 and 10 are checked against 50,000 and follow the ruling.

#### 7.6.10 Backing, on by default

**RG-19.** Balance backing (#347 4.3) is **on by default from the first cleared payment**: X = min(p, 50,000, ½ of the balance), confirmed once at join (`safety-rule.md` AX-3), switchable off; "to the floor" (up to 4 × p, the same caps) is an opt-in. Backing pays only to win the member's own claim, on RG-16's schedule; a calm market whose blocks include the claim spends 0 of the balance.

#### 7.6.11 Strict mode

**RG-20.** An advanced opt-in, **off by default** (owner; D-norefuse-10): the member releases only what can be enforced now. A payment below p_min that backing or the reserve does not lift, a payment for which fewer than two counting towers have answered `stored` at T_tw (no seal is sent before both, RG-12a), and every towers-down case (RG-13) are failed back at T_tw, their secrets never sent. Once both `stored` are held and the seals have left, the payment is released (RG-12a); a `sealed` then withheld is RG-14's residual, counted. Strict mode is the person's own refusal (R42), listed in the activity as such.

#### 7.6.12 What the person is told

**RG-21.** The join screen shows, for this factory's terms and the person's settings, #359 2.7's lines under option (a): every payment accepted; payments of p_min or more protected except in a rare spike; a smaller one protected by its own value only, one per channel at a time; the towers line for one of two (RG-12) and towers down (RG-13); the backing consent (AX-3); and "worst case on this channel if your host turns hostile: n sats" (#359 2.5b's sum, live, per channel). Until LH-1 is in the wallet, the LH-1 line of #359 2.7. The alerts are `payment.md` CA-1 to CA-12.

#### 7.6.13 The rows of 7.3 under the gates (pending text; 7.3 stays in force until RG-0 holds)

| # | Check | Source | Fails how |
|---|---|---|---|
| L5′ | Until a counting copy has acknowledged a write for this channel: with a copy configured, balance after the release ≤ `UNPROTECTED_MAX`; with none configured, balance + pending incoming ≤ `UNPROTECTED_MAX` | CH-20 (a) | Copy configured: **wait** at release (L9), then RG-13. None configured: **refuse** at commit, as before (RG-5) |
| L6′ | **Unprotected value, three figures** (RG-6). D_trim + U_unecon ≤ `UNPROTECTED_MAX`: the member MUST NOT send an `update_add_htlc` that would exceed it, and releases a trimmed incoming payment only while it would not. E_rel counted. E_ch shown | CH-25 (iv); BOLT 2's dust exposure (trimmed only) | **Outgoing: not sent. Incoming: committed; a trimmed one's release waits; E_rel counted, never refused** |
| L7′ | Replaced by the claim ladder (5.5 on #354). A payment whose claim is below its protection level is E_rel, shown "protected by its own value" | CH-25, P-1 | Counted; never refused |
| L11 | Before release: the claim blob acknowledged (`stored`) by the counting towers the mode requires, then the seal sent to them and acknowledged by **one** (RG-12, RG-12a: no seal before the required `stored`); every other counting tower is sent them as it answers; a payment above 49,999 waits up to T_tw for a second `stored`, then is counted in E_rel as tower-dependent | `CLAIM-SAFETY.md` 6.1 | Wait for the required acknowledgements; with no `stored` for T_tw, RG-13; strict mode with fewer than two, fail back (RG-20) |
| L12 | Below the protection level: E_rel, counted, never refused (option (a), RG-18). *Alternative under ruling 6 (b), not in force:* an unlifted payment from 50,000 up to its protection level is failed back within 10 minutes | `CLAIM-SAFETY.md` 9.1 item 5 | Counted |
| L13 | G1: no other released payment unsettled on this channel, nor on any channel holding a part of this payment hash (RG-8, RG-7) | `CLAIM-SAFETY.md` C2 | **Wait**; fail back only at the release deadline or when the channel is stalled (RG-10) |
| L14 | G2: the ladder journaled (`release_ladder`), and for a covered payment the host's rung signatures checked (RG-11) | `CLAIM-SAFETY.md` 6.1 step 3 | Wait; a refused ladder or a failed write: no fulfil, the payment waits to its deadline; a covered payment waiting its turn (G1) waits, never "cover denied"; cover missing at T_cov from its turn, or invalid: the setting decides (RG-11 step 2) |

The rationale paragraph of 7 gains, for a gated build: "L6 the dust budget and the member's own sends it could not claim on chain; E_rel the one released payment below its protection level, counted and disclosed, never refused (owner, 2026-12-21); L13 the bound that makes accepting safe." SIM-CH-8 and SIM-CH-15 change as #359 8.2 gives them, in the PR that removes the refusal (7.6.15).

#### 7.6.14 Storage and messages affected

| What | Where | Change |
|---|---|---|
| `claim_rung_sigs` (1062), host → member | `messages.md` 14.12 | New. Vector RG-V1 |
| The claim blob (`blob_kind` 4); `seal` (48) and `sealed` (50); record 52 `seal` | `watchtower.md` 2.8, 3.4 | New. Vectors RG-V2 to RG-V4 |
| `release_ladder` (`0x00050020`) | `journal.md` 9.2 | New Channel record (J-1) |
| `channel_status` reasons `stalled` and `leaving` | `journal.md` 9.2 | New reason values (fixed with the code tables, as 9.2's fields) |
| The guard's `own_high` per channel | `journal.md` 8.3, `safety-rule.md` R6 | New field (the hold's restore proof, `exit.md` 6.9); vector owed with its code |
| The per-channel C2 state (the released payment, the stalled mark), E_rel, D_trim, U_unecon | the channel engine's saved state (`journal.md` 9.5) | New fields, a new layout tag (RB-5) |
| The A16 register (AX-1 to AX-7) | `safety-rule.md` 3b | New: each family's label in code; an unregistered family refused |
| The chain-fact alerts | `payment.md` 29 (CA-1 to CA-12) | New; their attention codes go into `local-api.md` 11.4 with the code (D-gatespec-12) |

#### 7.6.15 Planned tests (hostile-first: each red before its feature, green in the PR of its last feature)

Each HH case below enters `docs/design-2026-12/THREAT-MODEL-2.md` 5.2 and its map 5.5 as `owed` (or `expected-red` with its ctest) in the first build PR of its gate, before that gate's code (D-gatespec-11). The CS cases are `CLAIM-SAFETY.md` 9.3's, amended as #359 8.1 gives them.

| Case | Gate | What it asserts (planned) |
|---|---|---|
| CS-11 | G3, G5 | In full: the tower process holds the ladder while the member is stopped; the host closes; the tower sends rungs by height (RG-16) and the member's key receives p less the confirmed rung's fee, to the sat |
| CS-12 | G2 | At the engine: a host HTLC-timeout request with nSequence 1 refused, the update refused, the state unchanged (with #354's SG-1) |
| CS-13 | G5 | The cap: a holder never sends a rung above the highest matured at its height; the top rung right after confirmation is refused as non-final and the holder steps down; rung j accepted from c + 1 + 2j; a late waker in a calm market sends the lowest matured rung that clears, not the top (RG-16 (i)) |
| CS-14 | G1 | One spike against many channels: a ninth payment while the first is unsettled is committed and **waits**, released once the first settles |
| CS-16 | G3 | One counting `stored`: 49,999 sealed and released at once, not in E_rel on that account; 60,000: no seal until the second `stored` or T_tw, then sealed to the one and released, E_rel tower-dependent; none: no seal ever, wait T_tw, then failed back by default; with a declared always-on watcher, below 50,000 within L9 released device-dependent, 50,000 and above failed back; strict mode: one `stored` only, no seal sent, failed back |
| CS-17 | G2 (p_min input) | The estimate unknown: p_min = max(last, 150,000, row), the release goes ahead (HH-13e) |
| CS-18 | G5 | A revoked host commitment carrying a claim blob: the penalty wins, no rung is broadcast for it (G-4), the member's total asserted |
| CS-19 | G1 | A payment below p_min accepted and released whatever E_rel held on other channels; a second on the same channel waits |
| CS-22 | G1 | A new incoming payment during an unsettled release: only commitment n carries the released one; the second released only after the first settles |
| CS-24 | G3 | The seal: a tower knowing n's txid cannot open the blob before the seal; no seal is sent before the mode's required `stored` (RG-12a); one tower down before the blob: released on the other's blob and seal, "held by one tower"; both down before: nothing leaked, RG-13; seal sent and `sealed` withheld: fulfil sent, never failed back, E_rel device-dependent until a tower holds both |
| HH-12, row "10,000 with 5,000 already unprotected" | G1 | Becomes: 10,000 while another 5,000 is released and unsettled: the second **waits** (C2); the first settles; then the second is released. Host withholding the first: stalled after the grace, the second failed back, its secret never sent, the balance unchanged to the sat |
| HH-12, row "2,220 at 20 sat/vB for all of D" | G1, G4 | Outcome kept; assertion: counted in E_rel at release; E_ch ≤ `UNPROTECTED_MAX` + 2,220 (a 2,220-sat payment is untrimmed and counts at its full amount) |
| HH-12, new row | G1, G5 | A coinless 30,000-sat payment, a stretch of 200 sat/vB for all of D: accepted and released, then lost exactly 30,000; `payment_at_risk` once |
| HH-12, rows 9 and 10 | — | Checked against 50,000 and ruled by ruling 6 (A8 against A9); red until the ruling |
| HH-17b | G1 | The withheld small payment and the stall: lost exactly 30,000 at 200 sat/vB; `payment_at_risk` once; E_ch never above 10,000 + 30,000; two payments committed before the stall failed back at the drop's grace, not at h − A; no invoice for that channel after it; at 150 sat/vB claimed by the rung that clears, to the sat |
| HH-17f | G3 | One tower down (P6u on one): 60,000 gets no seal until T_tw, then sealed to the live tower and released tower-dependent; 20,000 released at once; after 6 h `one_tower` and amber Home. Both down, **default** (no watcher or own tower declared): 5,000 with balance 0, 20,000 and 60,000 all failed back at T_tw, secrets never sent, `towers_down` raised. Both down **with a declared always-on watcher**: 5,000 with balance 0 released device-dependent after T_tw; 20,000 above L9's room failed back; 60,000 failed back; burst of four 2,500: one at a time from T_tw while L9 allows, and (with #374) each settlement journaled "late-host protection off" (LC-4). Strict mode: all failed back |
| HH-17j | G5 | A censor (blocks built without the claim, calm mempool): from the lowest clearing rung the offered rung climbs one per unmined block, never above the matured cap; the coinless top on offer by block D/2 + 1; the host's timeout never confirms while the top is on offer and blocks resume including it. A calm-market late waker (no censor) sends the lowest clearing rung and spends at most its fee. One server reporting forged headers: no backed rung sent; one stale server of two: the coinless climb goes on (RG-16 (ii), (iii)); backed rungs only 2 confirmed blocks after the coinless top; the balance spent at most X |
| HH-17k | G3 | A sockpuppet tower answers `stored`, the other is down, the phone goes offline: 20,000 sealed and released, then lost (the stated tower-dependent residual, `payment_at_risk` raised first); 60,000 gets no seal until T_tw, then is sealed and released tower-dependent; the sockpuppet then withholds `sealed`: the fulfil is still sent, never a fail-back (RG-14); `one_tower` after 6 h; no backed or coin rung reaches the sockpuppet |
| HH-17l | G3 | **The seal waits for the mode's acknowledgements** (RG-12a). A host-run tower answers `stored` at once, the other tower is down. Strict mode, any payment: no `seal` reaches either tower before T_tw; at T_tw the payment is failed back; the host-run tower never opens the blob and the member's balance is unchanged to the sat. Default mode, 60,000: no `seal` before T_tw. A run that sends a seal and then fails the payment back fails the case (mutants `rg-seal-before-acks`, `rg-fail-back-after-seal`) |
| HH-17m | G1, G2 | **A covered payment waiting its turn is not "cover denied"** (RG-11 step 2). Covered payments A and B arrive together; A is released (its 1062 for n checked) and the host delays settling A by 5 minutes; B waits under C2 for those 5 minutes with no `cover_denied` and no fail-back; A settles, the commitments move on to n + 2; the host sends B's 1062 for n + 2 when B's turn comes; B is released covered. Variants: a stale 1062 for n is ignored; the host withholds B's 1062 for T_cov from B's turn: only then `cover_denied`, and the setting decides |
| HH-W1 to HH-W9 | the hold (`exit.md` 6.9) | `COVER-1.0.md` 6.4's rows HH-W1 to HH-W9 as written at `5953a9fa`: the stall and the policy (W1), leave now (W2), a pending leave stops releases (W3), trimmed exempt (W4), the three setting modes (W5), cover denied (W6), per-seat terms (W7), the locked watcher (W8), restore (W9 (a) to (d)) |
| AX-T1 | the register | An automatic pre-signed spend of a family not in `safety-rule.md` 3b's register (a test family label) is refused by the signer and by the tower's checks, nothing signed or sent; each registered family's label is accepted only within its bound |
| G4-T1 | G4 | At an empty dust budget, one trimmed incoming payment whose amount is above the room: its release waits; the mutant dropping the candidate term releases it and is killed |
| Mutants | all | #359 7.3's list (`nr-budget-refuse`, `nr-c2-off`, `nr-l5-refuse`, `nr-erel-zero`, `nr-highest-rung` in its capped form (a holder starting at the cap in a calm market, or sending above it), `nr-estimate-climb`, `nr-one-tower-uncapped`, `nr-backed-one-tower`, `nr-k4-default`, `nr-stall-hold`, `nr-two-acks`, `nr-share-off`, `nr-trim-overflow`), plus `rg-towers-down-50k` (a payment of 50,000 released device-dependent), `rg-towers-down-default-release` (a release on the device with no watcher or own tower declared), `rg-seal-before-acks`, `rg-fail-back-after-seal`, `rg-backed-one-source` (a backed rung on one server's height), `rg-cover-denied-waiting` (T_cov run while the payment waits its turn) and `rg-unregistered-family` (the register check skipped) |

`nr-highest-rung` stays in its capped form: RG-16 (i) forbids both a holder above the height cap and a calm-market late waker that starts at the cap (D-gatespec-6). HH-17c's late wake is asserted for every holder.

#### 7.6.16 To re-base once #354, #361, #359, #369 and #374 merge, and #373 is approved

| Row | Branch | What moves |
|---|---|---|
| RB-1 | #354 | RG-11, RG-16, L7′ cite 5.1 (CE-1), 5.2 (CN-14a), 5.5 (the ladder) and `gz_sg_ch_claims`, which exist only on `claim-build-1`: cite them directly and drop "on #354"; R31 and R32 become rows on `main` |
| RB-2 | #354 | 7.3 L9 as #354 amends it ("L9 counts the payment being released", `released_exposed`): RG-15 is re-written against that text; G4 is asserted again in the merged build |
| RB-3 | #361 | L8 splits into L8a and L8b: R9, R39 and every "release deadline" here become L8a's; RG-10's drop grace and `exit.md` 6.9's M_W read against #361's three dates (PM-13, L8a, A) |
| RB-4 | #361 | `payment.md` PM-2 (`c` = L8a + `FINAL_SLACK`), PM-10 step 7 and PM-13 as #361 writes them; the pending PM-3 text of `payment.md` 29 is re-applied to #361's PM-3 |
| RB-5 | #354 | `journal.md` 9.5: #354's `gz_che_persist_t` tag `a5f3e7d937c62588`; the C2 state and E_rel figures take the next tag after it, with a decoder of #354's |
| RB-6 | #361 | `exit.md` 6.9 (the hold with a way out) is re-based on #361's 7.x item 4 wording (own route only; the hold not built) |
| RB-7 | #361 | `CLAIM-SAFETY.md` 6.1 step 2 "at or before `go_on_chain_by(h)`" (#361 changes it): RG-11 cites the merged line |
| RB-8 | #354 | RG-V1's stand-in rung digests are replaced by the sighashes of V-CH-15's rungs (#354's `tools/channel_ref.py`, `claim_ladder`), with #369's covered leaf once M8 builds it |
| RB-9 | #374 | R25a and the R24 note enter on `main` with #374; the claim blob gains `late_from` and the member's `payout_script` only if the approved #373 still asks for them (its round 3 withdrew PSM-13 (ii)); AX-7 (the late ladder) is registered only on rulings 17 and 18 (LH-1 rulings 3 and 4) |
| RB-10 | #354 | D-354-7's "held for the copy" (an over-budget release) is superseded in a gated build by RG-6 and RG-15 for an untrimmed payment; kept for a trimmed one |
| RB-11 | #361 | R29 (`C_EXT_MAX`) is closed by I-2; the inventory row moves to "fixed" with #361's PW-13 |
| RB-12 | #354, #361 | The kinds and numbers taken here (1062; tower 48, 50, record 52; `blob_kind` 4; `0x00050020`) are checked again against `main` when each merges |
| RB-13 | #359 | `NO-REFUSALS.md` at `b4812289` is the source of 7.6 (the inventory, G1 to G5, 4.3, 4.3a): re-read against the merged text; #359 8.1's diffs to `CLAIM-SAFETY.md` (6.1, C2, C3, 4.5: one acknowledgement, the towers-down rule, the seal order) are not applied by this pass and are applied, or cited as merged, in the PR that merges #359; RG-11's "6.1 as amended" then cites the merged line |
| RB-14 | #369 | `COVER-1.0.md` at `5953a9fa` (0W.1 to 0W.7, D-cover10-41, -44, -47): `exit.md` 6.9 (WO-1 to WO-8), RG-11 step 2 and `claim_rung_sigs` (1062), R65, AX-6 and HH-W1 to HH-W9 are re-read against the merged text; 0W.6's "per release" sending rule is checked against RG-11 step 2 |
| RB-15 | #373 | **G5 must be re-checked when #373 is approved.** RG-16 and `watchtower.md` 4.4 cite `PRESIGN-MAP.md` (TR-2 to TR-8, 4.3, 4.6) at `4e951946`, still in review: at its approval, re-read RG-16's five invariants, CS-13, HH-17j, WT-T29, WT-T30, WT-T32 and the mutants against the approved text and correct this spec where it differs; also the AX register (2.4, PSM-1), PSM-10's claim blob size and PSM-2's single tower procedure |
| RB-16 | #374; `storage-encryption.md` | RG-13's cross-cite of LC-4 (`LATE_ACK_TIMEOUT_S`) is checked against the merged LH-1 text, and the line back from `LH1-STUDY.md` 3.1a is added there (#359 2.9). The guard's format 4 (`own_high`, `journal.md` 8.3) is owed in `storage-encryption.md` 10.1, the guard's authoritative byte format, with its code and vector, with one more guard replace-and-sync per own-commitment save batch |

#### 7.6.17 Decisions (D-gatespec-n)

- **D-gatespec-1** `[UNCLEAR] The inventory's size — none ruled; the coordinator's brief (it says 45 places; #359 at b4812289 lists 64, R1 to R63 with R28 split; its first draft 45) — options: the 45 of the first draft; all 64 — all 64, plus #374's R25a and this pass's R65 and R66: dropping the 19 added in round 1 would leave places unruled — revisit if the coordinator meant another list.`
- **D-gatespec-2** `[CRITICAL] A8 against A9 — depends on ruling 6 (OPEN) — options: (a) no cap; (b) a cap at 49,999, the band failed back; (c) the floor kept at 50,000 by factory life; (d) backing sized for the band — (a) tentatively, as the owner's "I don't want refusals" reads; (b) kept as L12's alternative text, not in force; HH-12 rows 9 and 10 red until the ruling — revisit with ruling 6.`
- **D-gatespec-3** `[DEVIATION] One counting tower of two releases, above 49,999 a wait of T_tw for the second — depends on ruling 7 (ASSUMED at #359 Q1 (a)) — options: Q1 (a), (a′) fail back after the wait, (b) no cap, (c) two always — (a): no refusal, the single-tower case above 49,999 counted and alerted — revisit at M6 with the owner's confirmation and signet tower uptime.`
- **D-gatespec-4** `[CRITICAL] Both towers down — owner ruling 8, ASSUMED at #359's round-5 recommendation (4.3 at b4812289): (b) wait 10 minutes then fail back by default; (c), release below 50,000 within L9 resting on the device, ONLY when an always-on watcher or the person's own tower is declared — options: (b) by default with (c) for a declared watcher or own tower (round 5); (c) for every member (round 4's recommendation, withdrawn in round 5: targetable, mostly empty under L9, and blocked from settling by LH-1's soft gate, so for the default member it adds a device-dependent exposure for little received); (a) wait to the deadline — round 5's: it is the study's final reviewed recommendation and the plan's "the recommended option" read through its citation; the coordinator's first brief had stated round 4's (c)-for-everyone, kept here as an owner option — revisit with ruling 8's confirmation at M6 and signet tower uptime.`
- **D-gatespec-5** `[UNCLEAR] The floor's rows — ruling 10 (DECIDED: 50,000 for the 33-day factory), ruling 11 (OPEN) — options for 34 to 90 days: 78,000 (A1b), 134,000 (#355), 67,000 (#359's match); above 90 days: no row, the 90-day row, the no-history 150,000 — 78,000 assumed for 34 to 90 days; 150,000 above 90 days is not sourced as a row: no study computes one, and P_none (#310 9.1 item 5, #355 rule 6) is reused because a floor refuses nothing, so a higher line only discloses more; the 31- and 32-day factories stay on the 33-day row tentatively, against #359 2.5a's 78,000 for 31 to 60 days — revisit with ruling 11.`
- **D-gatespec-6** `[UNCLEAR] G5 by reference to the pre-signing map, still in review — depends on #373 (PRESIGN-MAP.md at 4e951946: TR-2 as fix round 3 rewrote it, TR-7's two tips from fix round 4, D-presign-32 choice (c), D-presign-35) and ruling 9 — options: restate a tower rule here (round 1 of this pass restated #373's round-2 rule, which #373 withdrew: a late waker burned up to the payment, one server froze the climb or triggered backed rungs); cite the map by reference and state only the invariants this spec needs — by reference with five invariants (RG-16): one tower procedure in one place, so this spec cannot drift from it again — revisit when #373 is approved (RB-15).`
- **D-gatespec-7** `[OPTIONS] The host's rung signatures travel in a message of their own, sent when the release step comes — depends on ruling 50 (ASSUMED: in-flight cover F = 20,000, allowance first) and D-cover10-41 — options: inside commitment_signed; a member request then the host's answer; the host's message unasked as soon as the payment is committed (round 1: stale after a G1 wait, so a covered payment waiting its turn was returned as cover denied); the host's message when the payment's release step comes — the last: claim_rung_sigs (1062) is sent by the host when the payment is next to release on a quiet commitment, again only if that commitment changes before the release, so one set per release as 0W.6 asks, and T_cov runs only from the payment's turn — revisit if M8 changes cover.`
- **D-gatespec-8** `[DEVIATION] No copy configured keeps L5's refusal — depends on D-norefuse-3 and the owner's A8 — options: keep the refusal at commit; commit and fail back after T_tw — keep: a refusal at once is kinder to the payer than a hold that can only fail; every member has a tower by default once SL2-B7 ships — revisit with SL2-B7.`
- **D-gatespec-9** `[DEVIATION] The revoked-state bound grows to UNPROTECTED_MAX + 4 × (htlc_min − 1) — depends on ruling 5 (P-4, OPEN) and D-norefuse-21 — options: keep L6 (a) counting trimmed incoming payments at commit (a refusal); accept the larger bound — the larger bound, stated and tested (WT-T25's variant): the host forfeits its whole output to cause it — revisit with ruling 5.`
- **D-gatespec-10** `[OPTIONS] The automatic families registered under ruling 9 — ruling 9 (DECIDED), ruling 50 (the owner's tentative decision of 2026-12-21/22: in-flight cover, F = 20,000, allowance first; ASSUMED), rulings 17 and 18 (LH-1 rulings 3 and 4: the late ladder, ASSUMED for the spec only), D-presign-24 (the member's caps) — options: register only the member-funded families; also cover rungs under ruling 50; also the late ladder — penalty, claim, backed, coin and payout posting registered; cover rungs registered tentatively on ruling 50 (AX-R1's tentative status); the late ladder, the hooked twin and the host's sweep ladder not registered (refused until registered) — revisit with rulings 17, 18, 50 and D-cover10-6.`
- **D-gatespec-11** `[DEVIATION] The planned HH cases are listed here, entered in THREAT-MODEL-2 by each gate's first build PR — depends on nothing ruled — options: add them to THREAT-MODEL-2 5.2 now as owed; list them here — here: a spec-only PR should not change the hostile suite's guarded inputs, and each case needs its switch and harness named with its code — revisit at the first G-piece PR.`
- **D-gatespec-12** `[DEVIATION] The alerts' attention codes are named in payment.md 29 and registered in local-api.md 11.4 with the code — depends on ruling 54 (DECIDED: actionable alerts in 1.0) — options: register now; with the code — with the code: local-api.md's codes carry fields the build fixes — revisit at the alerts piece.`
- **D-gatespec-13** `[OPTIONS] The hold's delay stays out — depends on ruling 12 (Q-hold, OPEN) and MP-21 — options: (iv) without the delay; (a) with the delay and rule (i) — (iv): 1.0 is planned, built and claimed as (iv) until MP-21 passes and rule (i) passes two reviews — revisit with ruling 12 and MP-21.`
- **D-gatespec-14** `[UNCLEAR] A restored copy's completion at broadcast under C12 (D-cover10-47) — depends on ruling 12 — options: allow W2's completion for copy n = own_high only; forbid it (the restored member waits) — allow for n = own_high only, never an earlier epoch: the guard proves n current — revisit at the spec review of exit.md 6.9; HH-W9 (a) depends on it.`
- **D-gatespec-15** `[UNCLEAR] Trimmed payments exempt from the hold — depends on ruling 12 and ruling 73 (OPEN, trimmed payments and PM-13) — options: exempt (0W.1 item 1); hold them too — exempt: a trimmed payment is fee on every commitment, so holding protects nothing — revisit with rulings 12 and 73.`
- **D-gatespec-16** `[OPTIONS] Automatic spends confirmed once at join — ruling 9 (DECIDED: once at join) against #359's recommendation (re-confirm on material changes and yearly) — options: once; once plus re-confirmation when a bound would rise — once at join, and a new confirmation only before a family's bound would rise above what was confirmed (otherwise the spend is outside the member's caps) — revisit with D-presign-24.`
- **D-gatespec-17** `[DEVIATION] C2 makes the fifth payment of a burst meet L3 more often — depends on ruling 5 — options: raise max_accepted_htlcs; disclose — disclose: a capacity limit, the host fails the fifth upstream, never the member (R4) — revisit with signet burst measurements (D-norefuse-12).`
- **D-gatespec-18** `[DEVIATION] Numbers taken — none ruled — kind 1062 (after 1060), tower kinds 48 and 50 and record 52, blob_kind 4 (3 is #374's late blob), journal 0x00050020 (0x0005001a is the test sentinel, 0x0005001e is JOURNAL-COMPACTION's proposed revocation_kept) — checked unused on main and every open branch on 2026-12-22 — revisit at each merge (RB-12).`
- **D-gatespec-19** `[OPTIONS] When the seal may leave — depends on ruling 7 (ASSUMED, one counting tower of two with a cap above 49,999) and D-norefuse-10 (strict mode) — options: the seal on the first stored (round 1: a host-run tower could read the secret of a payment then failed back by RG-13 or RG-20); the seal only after every stored the mode requires (one; two, or one at T_tw above 49,999; two in strict mode), sending the seal being the decision to release, after which no fail-back; keep the order and promise only accounting — the second (RG-12a, a MUST): a tower holding only the blob learns nothing from a payment that is failed back, and the one-tower residual exists only where the mode accepted it — revisit with ruling 7's confirmation at M6.`
- **D-gatespec-20** `[OPTIONS] Which held payment is next to release — none ruled — options: lowest HTLC id; first irrevocably committed; the member's choice told to the host — lowest HTLC id among the pending, irrevocably committed, unreleased payments: both sides compute it from the channel state alone, so the host knows when to send claim_rung_sigs without a request message — revisit if local multipath (RG-7) needs another order.`
- **D-gatespec-21** `[UNCLEAR] A declared always-on watcher is not a counting tower — depends on ruling 7 and ruling 8 — options: count it as a tower for RG-12 and G-5; count it only to select RG-13's option (c) — only for RG-13: #359 lets a declared watcher change only the towers-down case, and it holds no tower session the member can verify; the person's own tower counts as a tower when it answers stored — revisit with ruling 8's confirmation.`

**Rationale for 7.6.** An unreleased payment is the payer's money, so refusing it at commit protects nothing a wait at release does not; only a released, unsettled payment can be lost, and C2 allows one per channel. That is the whole bound: one payment per channel and incident, plus the member's own small sends. The gates make the bound real before any refusal goes: G1 is the bound itself, G2 and G3 make the released payment claimable by someone other than the phone, G4 makes the count honest, and G5 stops a censor from holding the claim on a cheap rung. The cost: a released payment below its protection level, or one resting on one tower or on the phone, can be lost; each is counted, shown and capped, and the join screen says so.

## 8. Opening, inside the creation round

### 8.1 When

The first channel exchange happens inside the creation round, by the channel engine's messages, after the host has verified every member's partial signatures and before it releases the creation tier's results (`safety-rule.md` 4.3, `signing-round.md` section 6 step 6). The host releases the results only after every channel reports "commitment stored for the new outpoint"; a member acknowledges a creation only after its own channel engine reports it (CH-7, CH-13). The round step by step for host and member, the channel index reserved before any key of it is derived, the failure rule for a host with several channels and the kill points of both roles are in `docs/notes/d2-open.md` 3, 4 and 6 (SL2-B9 spec pass, 2026-12-12).

### 8.2 The opening messages

The numbers, encodings and strict order are `messages.md` 14.2. Commitment 0 is signed only in `funding_created` and `funding_signed`, never in `commitment_signed` (SL2-B9 spec pass, 2026-12-12; `docs/notes/d2-open.md` 5). The verification nonces in `open_channel` and `accept_channel` live in memory only (CN-7). An opening interrupted by a restart, a lock or a reconnection after `open_channel`, before both commitment 0s are journaled fully signed (CN-8), is aborted, never resumed (fix round 1, 2026-12-13; `docs/notes/d2-open.md` 6, OF-5). `channel_ready` also needs the member's own `commit0` record: a factory that goes Live without one, on C11's late-Live path, opens no channel.

As BOLT 2 `open_channel` / `accept_channel` / `funding_created` / `funding_signed` with the simple taproot channel fields, carried in Gazpacho's message type (CN-OP-1), with these differences:

- The funding outpoint and amount are not sent: each side computes them from the tree (CN-1); `funding_created` carries the leaf txid only as a check.
- The host's `open_channel` carries: its basepoints and first two per-commitment points, `A_h`, its verification nonce for its commitment 0 (`next_local_nonce`), `W_host`, `commit_feerate`, `max_accepted_htlcs`, and its own penalty ladder's terms (for its penalties against the member's commitments).
- The member's `accept_channel` carries: its basepoints and first two per-commitment points, `A_m`, its verification nonce, W (at least its own minimum, CH-15), its `max_accepted_htlcs` and `max_htlc_value_in_flight`, the CH-16 key K (4.3), `channel_reserve_satoshis` = `host_reserve` (7.2: exactly the seat's `join` record 10, 0 by default; OD-16 (b)), and **its own penalty ladder's terms**: the rates of CH-5 and the rung count `R_rungs` (rev152a M5). These are the member's protection, so the member sets them, never the host. `htlc_min` is computed from the member's rung 0 (4.6); `htlc_protect_rate` is a fixed protocol value (CH-25 (iii)), not a term either side sends. **Under the ladder profile (10.3a)** the ladder terms are exactly `R_rungs` = 4 and the rates 10,000, 20,000, 50,000 and 200,000 sat/kvB (17 bytes, `messages.md` 14.2 record 30), and the host's `open_channel` carries the same bytes for its own ladder; neither side sends any other.
- `funding_created` (host) and `funding_signed` (member) carry the partial signatures on the other side's commitment 0 with the signing nonce (`partial_signature_with_nonce`). Commitment 0 has no payment, so no HTLC signature.
- `channel_ready` is sent when the factory's funding output is buried to the terms' depth and the member holds every transaction on its path and its payouts (`safety-rule.md` C11; groundwork 2.1). It carries the verification nonce for commitment 1. Payments start after both have sent it.

### 8.3 The member's checks at opening

The source and bound of every term checked here, and the member's check of the host's stop dates, are in `docs/notes/d2-open.md` 8 (SL2-B9 spec pass, 2026-12-12). A refusal is `round_abort` reason 131 (`messages.md` 7.9).

The member (reader) MUST refuse the opening, and so the creation, unless: the funding output matches CN-2; W is at least its own minimum and `W_host` at most its own maximum (open point 37); `commit_feerate` is within 6.2's bounds; `max_accepted_htlcs` ≤ 4 (7.5); the host accepted the member's ladder terms unchanged (a host that sends ladder terms for the member, or answers with other values, is refused; rev152a M5); the host's balance on commitment 0 is the whole channel output and the member's is 0; and the host's partial signature verifies against the member's own commitment 0. **Under the ladder profile (10.3a)** each side refuses a `penalty_terms` record (in `open_channel` or `accept_channel`) that is not exactly the profile's 17 bytes, so both sides compute the same `htlc_min` and the same rungs, and a build of the one-rung profile (5 bytes) and a build of the ladder profile never open a channel together: the opening fails with `penalty_terms` (2026-12-17; first 2026-12-08, revcha H-1, revchb H1).

### 8.4 The opening split

The member starts at zero. Commitment 0 pays everything to the host, with the member's anchor present (4.4). A member balance comes only from payments (or, later, a fee credit or a rotation), each an update subject to the zero-balance gate (14).

**Rationale.** The opening has to sit inside the round so that no member acknowledges a factory in which the host could not be closed on (CH-7, CH-13); the round's own nonce rules cannot sign commitments (`safety-rule.md` 4.3). BOLT's opening messages are kept, with the factory's facts replacing the funding transaction's, because one opening path serves later ordinary channels too (groundwork decision 9).

## 9. The update protocol

### 9.1 Messages

BOLT 2 "Normal Operation" as written, with simple taproot channels' fields [S: groundwork 1.1, 1.2]:

| Message | Sent by | Carries, in addition to BOLT 2 |
|---|---|---|
| `update_add_htlc` | either | — (the onion is the payment specification's) |
| `update_fulfill_htlc`, `update_fail_htlc`, `update_fail_malformed_htlc` | either | — |
| `update_fee` | host only | — |
| `commitment_signed` | either | `partial_signature_with_nonce` (98 bytes); the 64-byte `signature` field all zero; `htlc_signatures` as 64-byte BIP 340 signatures under `SIGHASH_ALL` (the receiver appends 0x01, CN-12), one per HTLC transaction of the receiver's commitment in output order |
| `revoke_and_ack` | either | `next_local_nonces`: one entry, (funding txid, verification nonce for the sender's next commitment) |

An update is "irrevocably committed" as BOLT 2: both commitments contain it and both previous commitments are revoked. Update accounting is BOLT 2's, unchanged: a node "only adds those updates to its own commitment transaction when the remote node acknowledges it has applied them via `revoke_and_ack`" ("Normal Operation" [S]). So a host commitment includes a host update only if the member's `revoke_and_ack` acknowledging it precedes the member's `commitment_signed` for that commitment (9.3).

### 9.2 CH-11 and CH-12 in the flow

- **CH-11:** the member co-signs the host's commitment in every update. In BOLT 2's order (9.3) the member signs and journals its `commitment_signed` for the new host commitment in the same batch as its `revoke_and_ack` (S1, S2), and sends the one right after the other; so the member revokes nothing without having co-signed the host's new commitment, and the host revokes its own only after receiving that co-signature. Should the `commitment_signed` be lost, the host's previous commitment, which the member co-signed, stays valid until the host itself revokes it, so H19 holds throughout; BOLT 2's retransmission resends it (12.1). The member refuses an update otherwise. This is BOLT 2's ordinary flow; it is stated because H19 rests on it.
- **CH-12:** the member sends no `update_fulfill_htlc` until the payment is **irrevocably committed** (9.1, BOLT 2): present in the host's latest commitment, which the member co-signed, and in the member's latest, with every earlier commitment of either side that lacks it revoked (rev152b R2-M1); nor while any host commitment below the host's current number is unrevoked; and, when its balance plus pending incoming payments after the update would exceed `UNPROTECTED_MAX`, until a counting copy has acknowledged every penalty-record entry up to the update that committed the payment (L9).

### 9.3 A payment to the member, step by step

1. Host: `update_add_htlc`, then `commitment_signed` for the member's commitment `n_m + 1`, with its partial signature and its signatures on the member's HTLC transactions.
2. Member: runs L1 to L8 and L10 (7.3), rebuilds commitment `n_m + 1` and its HTLC transactions, verifies everything, completes commitment `n_m + 1` (CN-8), signs the anchor-only children (4.4, 5.3), builds the host's commitment `n_h + 1` **including the host's `update_add_htlc`** (which the `revoke_and_ack` below acknowledges, 9.1) and signs it and its HTLC transactions, and journals S1 and S2 in one batch (9.4). It then sends, in **BOLT 2's order**, **first** `revoke_and_ack` for `n_m` with its next verification nonce, **then** `commitment_signed` for the host's commitment `n_h + 1` (rev152b R2-M1, which reverses fix round 1's order; CH-11 holds as 9.2 says). The nonce rules are unchanged: `n_m + 1` was completed and its secret nonce erased before either message was sent (CN-8).
3. Host: verifies the member's signatures on `n_h + 1` and sends `revoke_and_ack` for `n_h`. The payment is now in both latest commitments, and both previous ones are revoked once the member has checked that secret.
4. Member: checks the secret, appends it to the penalty record, signs the ladders, writes the penalty-file entry, journals the tower blobs, all in one batch (9.4 S3); sends the blobs (11). Only now is the payment irrevocably committed (9.1).
5. Member: once L9 holds, including that the payment is irrevocably committed, sends `update_fulfill_htlc` (9.4 S4), and the removal runs as another round of steps 1 to 4 in the other direction. **Never earlier**: before step 4 the host's latest valid commitment may lack the payment (it is `n_h`, or under any other accounting a `n_h + 1` without it), and a host that closes on it after learning the secret would take the payment upstream while the member's output for it does not exist (SIM-CH-25).

A payment from the member is the mirror image; the member checks nothing beyond its balance, and its release rule does not apply (it releases no secret).

### 9.4 What is saved before what is sent

| # | Before | The member journals, in one batch | Why |
|---|---|---|---|
| S1 | sending `commitment_signed` | the update set it covers, `n_h + 1`, the funding outpoint, the txid of the host commitment `n_h + 1` it signs (revchb M3), and the txid of every host HTLC transaction it signs | CH-24: the second-stage penalty names that txid; CN-13: no other host commitment `n_h + 1` is ever signed, and a resend reproduces both txids |
| S2 | sending `revoke_and_ack` for its own `n_m` | the fully signed commitment `n_m + 1` (CN-8; the secret nonce already erased); commitment `n_m` marked revoked, its signed form erased and only its txid kept for identification (rev152b R2-N1, defence in depth against a bug that would broadcast it); every host HTLC signature, the payment details of every output (hash, amount, expiry, direction), its signed anchor-only children | It must be able to broadcast and claim from `n_m + 1` once `n_m` is revoked, after any restart |
| S3 | anything that depends on the host's revocation of `n_h` (a fulfil, a credit) | the `(n_h, secret)` entry of the penalty record (CH-19), the penalty ladders of host commitment `n_h` and the penalty-file entry, the `guard` record with this channel's `revoked_high` = `n_h` (`safety-rule.md` R6; revcha M-4), the backup counter and the ciphertexts of the tower blobs (`watchtower.md` 2.4) | CH-12, CH-19, CH-20; R6: a restore judges the record's completeness against `revoked_high` |
| S4 | sending `update_fulfill_htlc` | the release record of the payment secret (CH-10) | A released secret not on record loses the payment |
| S5 | sending `funding_signed` (SL2-B9 spec pass, 2026-12-12; it said "its first partial signature in the creation round", which 8.1 contradicts) | its commitment 0 complete (8.2), the host's partial signature on it verified, and the `funding_signed` bytes, resent byte for byte after a restart, never signed again | CH-7 |

**Anchored batches** (2026-12-08, revcha M-4; S5 added 2026-12-13, fix round 1 of #243, revbsa L-5). S2, S3, S4 and S5 are anchored batches (`journal.md` 4 step 4: the channel engine marks them so): after the journal's second sync the mark file's entry is appended and synced, and for S3 the guard file is replaced and the penalty entry appended (S3 changes the penalty file), all before the batch is confirmed and so before any send. A failure of any of these is a storage failure. Their record type numbers are open (CN-OP-1).

The host keeps the mirror rules for its own commitments and penalties. Never journaled, never derived: secret nonces of either kind (CN-7, CN-10). BOLT 2's persistence guidance ("a single persistent write to disk for each `commitment_signed` sent or received") is met by S1 and S2 [S: groundwork 1.2].

**Rationale.** BOLT 2 states no "save before send" rules; these are the ones Gazpacho's journal needs so that a crash at any point leaves the member able to close on its latest commitment and to answer every revoked host commitment (simulator test SIM-CH-4).

## 10. Revocation, the penalty record and penalties

### 10.1 Receiving a revocation

At every `revoke_and_ack` from the host for number n, the member (reader) MUST:
1. check the secret against the host's per-commitment point for n (CH-23) and refuse it otherwise (13.3);
2. derive the revocation private key for n from its revocation basepoint secret (CH-18) and the secret;
3. build and sign the ladders of 10.3 for host commitment n;
4. journal S3 (9.4) in one batch, then send the blobs (11).

### 10.2 The penalty record (CH-19)

Per channel, as `exit.md` CH-19 lists: the `(n, secret)` entries, one per revocation, appended; the revocation basepoint index and restore epoch (CH-18); the host's delayed-payment and payment basepoints; `to_self_delay` (W); the channel output; the `payout_script`; the highest number revoked. CH-19's `use_revocation_leaf` field is fixed at 1 under this draft's `to_local` (4.3; the revoke leaf always exists), so it is kept in the format for upstream's sake and checked equal to 1. The record alone rebuilds only the `to_local` penalty; payment-output penalties need that state's payment details, which the ladders (penalty file, tower blob, folder copy) carry (CH-OP-4).

### 10.3 Penalties: one per output, as ladders

For a revoked host commitment n, the member signs (O-1, P4):

| Target (`watchtower.md` 2.2) | Spends | Path | Rungs |
|---|---|---|---|
| 0 | `to_local` of host commitment n | script path, the revoke leaf, with its control block | CH-5's ladder |
| 1 | each payment output of host commitment n | key path, `revocation_pubkey` tweaked by that output's two-leaf tree | CH-5's ladder; best effort (`exit.md` P5); **one rung under the ladder profile (10.3a)** |
| 2 | output 0 of each host HTLC transaction of number n (its txid from S1) | key path, `revocation_pubkey` tweaked by the second-stage leaf | CH-5's ladder; the guarantee |

Each rung: version 3; one input, nSequence the relative lock `lock_k = ⌊k · L / (R_rungs − 1)⌋` for R_rungs ≥ 2 (rung 0 none, `lock_0 = 0`; a ladder of R_rungs = 1 is rung 0 alone and has none, as `exit.md` 5.4, `watchtower.md` 2.2, the tower build plan's E5; revcha H-1 (b); `R_rungs` is the rung count, called R in `exit.md` 5.4; rev152a L-8), L = `send_by_delta` − ⌈A/2⌉ (`exit.md` 5.4); one output, the factory's `payout_script` (CH-OP-1, recommendation adopted: decision CN-D7); lock time 0; `SIGHASH_DEFAULT`; no anchor and no output anyone else can spend (CH-17); its fee from the swept value, each rung's fee above the rung below by at least the incremental relay fee times its size, and a higher rate. The unlocked member MAY also re-sign live and bump by a child from the penalty's own output (P1).

### 10.3a The ladder profile (owner, 2026-12-17)

(Rewritten 2026-12-17, SL2-B6c, from the one-rung profile of 2026-12-08 (revcha H-1, revchb H1), on the owner's answer to Q2 for penalties: `docs/reviews/pensize-study.md`, option 7 (the study, reconstructed in fix round 1 from this document's figures and the branch's measurements; the owner's condition named three levels, and four on targets 0 and 2 is decision D-penladder-10 there). Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.)

The owner allows pre-signed fee levels on the member's **penalties only**, as an exception to owner decision 3; every other pre-signed transaction keeps one rate. Every penalty of 10.3 is built as follows, and neither side sends or accepts other terms (8.2, 8.3):

- **Rungs.** Targets 0 and 2: `R_rungs` = 4, at 10, 20, 50 and 200 sat/vB (rung 0 at `penalty_rate` = `htlc_protect_rate`; the further rates fixed by the profile, not chosen per channel). **Target 1: one rung, at 10 sat/vB**, best effort as `exit.md` P5 says: the host can take a payment output only through its HTLC transaction, whose txid is fixed (CH-24) and whose output then waits W against the full target-2 ladder (D-penladder-1, checked by the chain race in `tests/channel/test_channel_ladder.c`). What one rung costs against a full target-1 ladder, said plainly: with the market above 10 sat/vB, a host that publishes its HTLC transaction late moves the payment to the second stage, and the member recovers it there short by the 330-sat anchor the HTLC transaction pays its broadcaster (5.3), at most 8 × 330 = 2,640 sat a state; the host pays that transaction's package at the market to do it. If the host never publishes it, the output waits, unspent, until the market falls to 10 sat/vB; the host has no other path to it. Each rung's fee is ⌈rate × its signed size⌉ from the swept value.
- **Locks** (CH-17, `exit.md` 5.4): rung 0 none (nSequence 0xFFFFFFFF); rung k ⌊k · L / (R′ − 1)⌋ blocks, R′ the rungs the ladder kept and L = W − B − A − M − ⌈A/2⌉ at `exit.md` 4.3's constants (B 3, A 6, M 14): L = W − 26. With W = 144 the locks are 0, 39, 78 and 118 blocks; with the study's proposed W = 2,016 for the real network (and its own constants) 0, 616, 1,232 and 1,849. A W below 29 leaves no room for rising locks and is outside the profile.
- **The fee is never more than half the swept value** (owner, 2026-12-17; CH-25 (ii)). A rung whose fee would exceed half the output, or leave less than 330 sat, is dropped with every rung above it, and the locks are spread over the rungs that remain (4.6). **The `to_local`'s rung 0 is never dropped** (fix round 2, revcha R2-M1, kept): below twice its fee it pays half the value (and leaves at least 330 sat), at a rate below 10 sat/vB, where the one-rung profile paid all but 330 sat (D-penladder-3). The host's floor (7.1) keeps every host `to_local` at 330 sat or more, so every revoked state has a target-0 penalty. **Nor does any rung pay below the relay floor** (0.1 sat/vB, Bitcoin Core's default; fix round 1, rev306a L1), since such a rung could never be sent. A rung 0 that pays half and leaves 330 clears it from a `to_local` of 345 sat (330 + ⌈0.1 × 145⌉ for the largest rung). No state the member signs comes lower: L10 holds the host's floor on **both** commitments, and the host's output on the member's commitment is smaller than its `to_local` on its own by at least 90 sat (the member's keyed 330-sat anchor against the host's 240-sat P2A, 4.4) plus the difference in commitment fee. So a host `to_local` is at least max(P(r), 330) + 90 = 420 sat and more (measured at the test channel's rates with P(r) = 253: 423 sat; `tests/channel/test_channel_ladder.c` `relay_floor`). Behind that, `gz_ch_penalties` refuses (`GZ_CH_E_ARG`) a rung 0 below the relay floor rather than sign it, and the shape check (`gz_ch_ladders_ok`) refuses any rung below it, so a file loaded from disk cannot hold one.
- **The most of the member's own money a penalty fee can take** (owner, 2026-12-17). A rung's fee comes from the output it sweeps, which is the host's in the revoked state; it reaches money the member is owed only where the host's share in that state is thin. It never exceeds half of any output: at most 29,000 sat on a `to_local` (200 sat/vB × 145 vB) and 22,200 sat on a second-stage output (200 × 111 vB), and the member keeps at least half of every output it sweeps. Across one revoked state the fees together are at most half of what is swept, so at most half the channel (50,000 sat at T1's 100,000). The fee cap of `local-api.md` 19.2 does not hold a rung back: a penalty is deadline-bound and goes above the cap (FC-2, `feecap.h`).
- **Thresholds.** `htlc_min` = `htlc_safe` = 2,220 sat, unchanged (4.6).
- **Order** (S3, the penalty file, the tower's blob): target 0's rungs, then per untrimmed payment in output order its target-1 rung and its target-2 rungs, each ladder lowest rung first (`gz_ch_ladders_ok`). The watcher sends every rung of a triggered ladder at each block, lowest first; the chain refuses a rung before its lock and takes each higher one as a replacement of the rung below.
- **The unlocked member keeps P1**: it SHOULD re-sign live above the ladder whenever its estimate exceeds the highest unlocked rung, and MAY bump a live penalty by a child from its own output.
- **The plain risk.** A locked or absent member with a large output loses it only if the market stays above 10, then 20, then 50 sat/vB for the stretch each rung waits for its lock (39 to 40 blocks each on signet; about 4.3 days each at the study's proposed real-network values), and then above 200 sat/vB for the last ⌈A/2⌉ + M + B + A blocks before W (about 28 hours there). Outputs of 2,220 to 4,439 sat have rung 0 only and lose if the market stays above 10 sat/vB for all of W, as under the one-rung profile; at most 8 are pending. A payment output whose target-1 rung is too low and whose HTLC transaction the host never publishes stays unspent: the host has no other way to take it, so it is delayed, not lost, until the market falls to 10 sat/vB or the unlocked member re-signs.
- **The penalty file's bound, and what "frozen" means** (fix round 1, rev306a L4; D-penladder-11). Until the penalty file has its own disk storage (SL2-B7), the member holds it in memory with fixed bounds (`channel_watch.h`: 14,336 rungs, 3 MiB of signed bytes, 4,096 entries). Before any step that may sign a new host commitment, the member's node checks that the file has room for two more revocations of the fullest shape (44 rungs each); when it has not, the channel is **frozen**. How soon depends on the payments in flight at each revocation: at least 1,000 revocations with none or two pending (2,619 and 1,018 measured), but **324 when 4 are pending each way at every revocation** (`tests/channel/test_rev2nd200.c`). Frozen means, for the member: no new payment or invoice on that channel (`not_live`), every channel message but a revocation dropped, no reconnection, the payment tick held (`chan-watch-full` in the log). The money is safe: every revoked state already held stays watched and its penalties are sent on a breach; the revocation the host still owes fits (the room kept for two); the latest commitment is held fully signed; pending payments are claimed on chain by the exit engine at their go-on-chain heights, as with a silent host. For the host: the member answers nothing on that channel, so payments to it fail, and a payment it offered that the member has not settled is timed out on chain. The channel stays unusable until the member leaves (its own exit) or the factory ends (the payouts at E), or a build with the disk file (SL2-B7) lifts the bound; a restart does not, since the file is rebuilt from the journal. At two revocations per payment, 324 revocations is about 160 payments made while 4 others are always pending each way, which an ordinary phone wallet does not reach.
- **Owed** (separate pieces): waking the person when a breach meets a market above the highest unlocked rung (`docs/notes/presigned-safety.md` D-presign-9 (b)); a tower closing a finished session (the study's option 12); the tower blobs themselves (SL2-B7), which use this order.

### 10.4 The host's penalties against the member

The host answers a revoked member commitment the same way, with its own ladders paying its own script; it may use towers (`watchtower.md` 7.3). The member never publishes a revoked commitment: it broadcasts only its latest completed one (CN-8), and a restored wallet broadcasts none of a pre-restore channel (CN-9).

**Rationale.** These are `exit.md`'s rules (CH-5, CH-17, CH-18, CH-19, O-1, P1 to P6) applied to this draft's scripts. Version 3 lets rung 0 go out while the revoked commitment is still unconfirmed, as its one TRUC child (`watchtower.md` 4.2); that is the "version of penalties" `watchtower.md` leaves to this document.

## 11. What the watchtower gets at each update

### 11.1 By event

| Event | The member sends each tower it uses | The folder copy |
|---|---|---|
| Opening (once per factory and tower) | `session_open` with `state_blob_size` (11.2) | — |
| `commitment_signed` either way, the member's own revocations, `update_fee` | nothing: no host state has been revoked | nothing |
| Host `revoke_and_ack` for n | a **state blob** for host commitment n: locator from its txid T_n, the header, and the target 0, 1 and 2 ladders in `watchtower.md` 2.2's canonical order; and a **backup blob** with every record entry this tower has not acknowledged (`watchtower.md` 2.4) | the newest record entries not yet acknowledged (at most 8) and the state's penalty-file entry (every ladder of that state, CH-19), as one copy item of one fixed size (`watchtower.md` 2.4.2; SL2-B7) |
| Every run while the channel output is unspent | `extend` of `retain_until` where due (`watchtower.md` 2.5) | — |
| The channel output spent by a payout or a current commitment | nothing more; blobs expire | — |
| After a restore | reads only (`backup_read`); no write for a pre-restore channel (`watchtower.md` 2.4) | reads only |

The update counts for L9 (CH-20 (b)) when one counting copy has acknowledged both blobs of that state (`watchtower.md` 5, 7.2). The member resends every blob a tower has not acknowledged, so a lost write is repaired by the next (CH-19).

### 11.2 `state_blob_size`

The size of the largest state the channel allows: the header, one `to_local` ladder, and two ladders for each of the at most 8 payment outputs (7.5), each of at most its rungs under 10.3a (small outputs have fewer, 4.6), rounded up to a multiple of 1,024 bytes (`watchtower.md` 2.2). Each record has 5 bytes of kind and length; the header body is 7 bytes; a ladder's body is 38 bytes before its rungs, and each rung adds 4 bytes of length. With `V_0` the size of a `to_local` rung (its witness holds the revoke leaf and a 65-byte control block: 297 bytes) and `V_1` that of a key-path rung (162 bytes), R_0 = R_2 = 4 and R_1 = 1:

```
state_blob_size = 1,024 · ⌈(12 + (43 + R_0·(4 + V_0)) + 8·((43 + R_1·(4 + V_1)) + (43 + R_2·(4 + V_1)))) / 1,024⌉
                = 1,024 · ⌈(12 + 1,247 + 8·(209 + 707)) / 1,024⌉ = 1,024 · ⌈8,587 / 1,024⌉ = 9,216 bytes
```

(`gz_ch_state_blob_size`; the fullest state's ladders, built by the tower's own encoder, fit it and not 1,024 bytes less: `tests/channel/test_channel_ladder.c`.) **The owner's condition** (2026-12-17): at most 10,240 bytes, and at most 20.5 MB of state blobs per 1,000 ordinary payments on a tower. An ordinary payment revokes two host states (the test counts them in the simulator), so 1,000 payments store 2,000 × (9,216 + 16 bytes of tag) = **18.46 MB** of state blobs (the one-rung profile at 12 + 12: 22.5 MB). Each revoked state also stores one backup blob (`watchtower.md` 2.4), the same under every profile: 1,024 bytes plus its tag while the tower acknowledges (up to 20 entries unacknowledged), 2,048 plus the tag from 21. **What a tower really stores per 1,000 payments is therefore 20,544,000 bytes** (18,464,000 of state blobs and 2,080,000 of backup blobs, both built by the tower's own code in the test): **above the 20.5 MB line by 44,000 bytes (0.2 %)**. The line is kept on the state blobs, and the total is held exactly, so any growth fails; whether the owner's "about 20 MB" counts the backup blobs is D-penladder-4, for the owner. A tower whose `max_blob` is below 9,216 + 16 cannot be used for this channel.

**Rationale.** A tower acts only on revoked host states, so it gets nothing until the host revokes, and then everything it needs at once, keyed by the revoked state's txid as BOLT 13's draft does. The tower learns nothing from the member's own updates.

## 12. Reconnection and restore

### 12.1 Ordinary reconnection

`channel_reestablish` as BOLT 2 "Message Retransmission", with `next_local_nonces` (one entry: the funding txid and a **freshly drawn** verification nonce for the sender's next commitment; every secret nonce held before is erased first, CN-9) [S: groundwork 1.1]. Retransmission as BOLT 2: `revoke_and_ack` and `commitment_signed` in their original order; a resent `commitment_signed` carries a new partial signature under the nonces just received, for the same commitment and HTLC transactions as journaled in S1 (CN-13: the same txids); a member that already completed that number ignores it (CN-8). A member whose S1 holds a host commitment for a number MUST NOT co-sign a different one for that number after a reconnection, whatever update set the host retransmits; it fails the channel instead (13.3; SIM-CH-26).

**A released secret is final across a reconnection** (fix round, rev2nd197 H-1; tentative). BOLT 2 forgets the updates no `commitment_signed` covered, but a side's own `update_fulfill_htlc` is kept: its secret has left (S4), so after `channel_reestablish` the side sends it again, with no release check run a second time (L1, L7, L8, L9). A released payment is never failed back: if the other side never takes the fulfil, or the channel fails or stops, it is claimed on chain by `go_on_chain_by` (13.3). Each side's `revoke_and_ack` check against its own secret fails the channel when that secret is not at hand (rev2nd197 L-5).

### 12.2 When one side is behind

- **The host proves the member is behind** (BOLT 2: a `your_last_per_commitment_secret` valid for a number above what the member holds): the member MUST NOT complete or broadcast any commitment of that channel, MUST stop the channel, sends `close_request` (CH-21), and shows `restored_channel_at_risk` (`exit.md` 10.2). It is in the position of a restored wallet (12.3).
- **The member finds the host behind** (the host's numbers below the member's records): the member keeps its penalty ladders ready, sends `close_request`, and stops the channel. A host behind may publish a revoked commitment, which the ladders answer.
- Any other mismatch: the channel fails (13.3).

### 12.3 After a restore

As `exit.md` 6.7, CH-20 (c) and CH-21, with nothing added: every channel that existed before the restore is assumed stale; the wallet MUST NOT send `channel_reestablish` for it, MUST NOT complete its own commitment (CN-9), and MUST NOT write tower blobs for it; it sends `close_request`, reads its towers' and folders' backup blobs, merges them, and counts the penalty record complete only as `watchtower.md` 2.4 says. A channel with a complete record is `restored_channel_closing`; otherwise `restored_channel_at_risk`. The towers' state blobs still answer a breach. At E the payouts pay the member its capacity if the channel output is still unspent (`exit.md` S20).

**The current state's payment outputs are outside what a restore protects** (2026-12-08, revcha L-4). Blobs hold revoked states only, so a restored wallet has no details (hash, expiry, scripts) of the payment outputs on the host's **current** commitment, and may have lost the release records (S4) of secrets it had released. If the host publishes its current commitment, those outputs may be unclaimable by the member, and the host's timeout path takes them. This is part of `safety-rule.md` 11's restore exclusion; the value is bounded by the member's pending incoming payments, so by L4's `max_htlc_value_in_flight`. The wallet shows the pending incoming value as `at_risk` after a restore. Putting the S4 release records and the current state's payment details into the backup blob would close it; that is left open (CN-OP-13).

**Rationale.** BOLT 2's data-loss protection tells the host that the member is behind before the host has to commit to anything; a host that cheats would then publish a commitment revoked after the backup. CH-21 removes that signal. A restored wallet holds fully signed old commitments in its journal; CN-9 forbids broadcasting them, because the restored copy may hold a revoked state. No nonce is ever recreated, so a restore cannot leak a key (CN-7).

## 13. Ending

### 13.1 The ways a channel ends

- **Payouts at E** spend the channel output (`exit.md` 3, 4): the member receives at least its capacity, so at least its balance (CH-14).
- **The host's forced exit** (H-1, H6): the host publishes the path and its latest commitment, which the member co-signed (H19); the member's balance is its `to_remote` on it, at its receive-chain script (CH-16).
- **The member leaves alone** (`exit.md` 6.3): it publishes its path and then its latest commitment with the anchor-only child; it claims its payments through its HTLC transactions and sweeps after `W_host`.
- **A cooperative close** is a factory operation in 1.0.0 (friendly close, rotation; `exit.md` 7.2), because a channel-level close spends the channel output, which exists on chain only once the path is published. The channel engine has no `shutdown` or `closing_complete` in 1.0.0.
- **`close_request`** (CH-21): the host answers within `close_answer_blocks` by publishing the member's path and its current commitment, and pays for it (register row 184). There is **no cooperative close of the channel output** in 1.0.0 (2026-12-08, revchb L1; draft 1.2 also allowed one "the member co-signs"): the channel output's key is the member's factory key aggregate (CN-2), and a key-path spend signed outside both the channel engine's CN-7 to CN-10 and `signing-round.md` 8 would have no nonce rules. The member (reader) MUST NOT co-sign any spend of the channel output other than a commitment (CN-3a, CN-4).

[MILESTONE-ONLY] MT-13, No cooperative close of a channel's output; `close_request` answered by forcing. Here: no cooperative close of the channel output; `close_request` answered by publishing. Real 1.0: early leave: pay out over Lightning (a), `close_request` with a cooperative answer (c1), a departing output at rotation (c2). Designed: `docs/full-scope/01-early-leave.md` 4.4.

### 13.2 Freezing

The channel engine stops at `exit_started` (CH-8): it decides no new signature or revocation and never fails a payment back after it. A channel never continues on chain after its path is published (groundwork decision 12).

### 13.3 Failing the channel

"The channel fails" means: no further update is signed; the member sends `close_request` and treats the channel as leaving (13.1); it fulfils nothing it has not already released, and claims what it has released on chain by `go_on_chain_by` (`exit.md` 4.4). It never broadcasts a commitment other than its latest.

## 14. The zero-balance gate

**CN-17.** A member's wallet credits nothing in a channel unless its factory is a design-2 factory, derived from the held set and the saved `tree_profile` record as `safety-rule.md` 12 says, never from a slice flag. In a factory that is not (every INTERIM factory, including every factory built by the current import):
- the member signs no commitment in which its main output or any payment output it would receive is above zero: no incoming payment is committed, so none is failed back either; the host offering one is refused (7.4, L1);
- the channel exists at commitment 0 only (8.4), with both commitments signed, so the creation's CH-7 and CH-13 hold;
- `update_fee` is accepted within bounds, since it changes only the host's side.

**CN-18. When the gate fails on a channel that already holds a balance** (a builder change, a damaged record, a restore): `safety-rule.md` 12's fail-closed rules: no new credit, no lowered owed amount, `gate_failed`, and leaving by the held path. The channel engine freezes as at `exit_started` (13.2).

*In code (2026-12-12, register row 590; built on tentative owner decisions, 2026-12-07).* "Holds a balance" is what the member is owed in the channel: its balance plus the payments the host offered it, the amount the gate is asked with. The member's engine freezes when the gate answers `GZ_ZB_GATE_FAILED`, at the start (derived again at every start from the held set, never saved) or when asked for a credit (an incoming offer, a release). Frozen, it signs, revokes, sends a secret, fails back, offers and takes nothing, so its latest commitment stays as it was. What it still does protects the member: a payment owed it that is irrevocably committed and on that commitment is kept, not failed back: its secret goes in the release record (S4) and is never sent, so `gz_chcl_released` lists it and `gz_chcl_package` claims it on chain with an HTLC-success before `go_on_chain_by` (4.4); the member ends with its balance and that payment, on chain (D-cn18-1, revcnb M-1). It takes the host's `revoke_and_ack` and re-establishes after a reconnection (sending nothing again), so every host commitment it replaced stays revoked and punishable (10.1; revcnb M-2). It takes the secret of a payment it made (`update_fulfill_htlc`), its proof of payment (revcnb L-4). The payment engine issues and sends nothing over it (`not_live`). The broadcast of the claim at `go_on_chain_by` is the node's (SL2-D3b), not built yet for any released payment: until it is, CN-18 is not counted as money-safe for a payment owed at the freeze (revcna L-1; register row 590). The node raises `gate_failed` once per channel and run, and the exit engine starts leaving alone with `exit_started` reason 6 `gate_failed` at the next tip (`exit.md` 6.1). The close path signs no close for that factory (`close.md` CCL-7). Rule 34 (`channel_rules.h`): switched off, the same flow fails the payment back and the member's owed amount falls (test `channel_interim_off34`).

**CN-19. Slice 2 needs design 2.** Slice 2's payment needs a member balance, so it needs a design-2 factory: the design-2 tree and payouts (upstream #508) imported and passing every check of `exit.md` 3.3. Until then, a Slice 2 build on signet can run the channel's messages at zero member balance only; the payment tests run in the simulator (19), on design-2 trees as `exit.md` 11.1's tests do. **"Then" is named** (SL2-B9 spec pass, 2026-12-12): a member balance needs switches S-B (`design2` derived from the gate) and S-C (the L8 stand-in stop removed) of `docs/notes/d2-open.md` 10. Both are turned by one commit of B9d, which merges only when every precondition of that note's section 11 holds. `UNPROTECTED_MAX` stays in force after it.

**Rationale.** Owner decision 1 (2026-12-03): design 2 before any member holds a balance. Under the INTERIM tree the host's timeout takes the channel output at the end height, so a member balance there would be the host's to take (`exit.md` 1.2).

## 15. Departures, recorded

Each row is a [DEVIATION] in the tagged form of section 16 where it is new in this draft; rows taken from `exit.md` cite their row.

| # | From | Departure | Why | Where decided |
|---|---|---|---|---|
| D1 | Simple taproot channels, funding | Funding key = tree's MuSig2 of the two factory keys in signer order, not `KeySort` of separate `funding_pubkey`s | The leaf's output is built by the tree; it never moves in 1.0.0 | CN-2; decision CN-D2 |
| D2 | Simple taproot channels (version 2) | Commitments and HTLC transactions are version 3 (TRUC) | Anchors and one-parent-one-child packages; no pin on the member's child slot | CH-2, CH-23, CH-25 |
| D3 | BOLT 3 | No obscured commitment number; lock time 0; nSequence 0xFFFFFFFE, and 1 on the host's commitment; in a solo-tree factory 1 on both (CN-1b, 2026-12-17) | C8 nSequence rule; the number is found by txid or by `to_local` | CH-23; C8 |
| D4 | BOLT 3 (BIP 69 order of all outputs) | `to_local` first, `to_remote` second, payments sorted as BOLT 3, anchor last | CH-23's fixed positions | CH-23 |
| D5 | Simple taproot channels, `to_remote` | On the host's commitment, the member's output is a key-path-only BIP 86 receive-chain script, the same in every state, with no `1 OP_CHECKSEQUENCEVERIFY` | A restored wallet finds it by its gap-limit scan; closes `exit.md` open point 33 | CH-16; decision CN-D4 |
| D6 | Simple taproot channels, anchors | Member's commitment: one member-keyed 330-sat anchor, key path only (no `OP_16 OP_CHECKSEQUENCEVERIFY` leaf, BOLT 3 `option_anchors`' 16-block path by which anyone may sweep the anchor once the commitment is buried; dropped so that only the member can ever spend it, revchb N1), present in every state; host's commitment: a keyless 240-sat P2A; no anchor for the other side | A coinless member's commitment cannot be pinned; the host's is the host's risk | CH-2; `exit.md` P2 |
| D7 | The designer's 0-fee commitments (1242/1: "With 0-fee commitment transactions, …"), BOLT 3's `zero_fee_commitments`, and BOLT 2/3's fee model | Commitments pay `commit_feerate` (at least the tree rate R), from the host's side; every anchor is host-funded; `update_fee` kept, host only | A coinless member's commitment relays and confirms alone at R or above without a package, while only one public server takes packages; the host still pays all of it | 6.2; decision CN-D5 |
| D8 | BOLT 3 / simple taproot channels, HTLC transactions; the designer's HTLC transactions at "the same feerate as the commitment transactions" (topic 1143 post 21 [S]; revchb N1) | `SIGHASH_ALL` by both sides (not `SINGLE|ANYONECANPAY`), exactly one per payment output per number, zero fee with a 330-sat broadcaster-keyed anchor; payment output = amount + 330 | Fixed second-stage txids (option C) | CH-24, CH-25; `exit.md` 10.1.2 |
| D9 | BOLT 3 trimming | Payments trimmed below `htlc_min` (rung 0 of both penalties plus 330; under the ladder profile, `htlc_safe` at `penalty_rate`, 10.3a), with shorter ladders for small payments and one `UNPROTECTED_MAX` budget for what no output enforces | Every untrimmed payment has rung 0 of both ladders | CH-25 |
| D10 | BOLT 3 secrets | The host's per-commitment secrets are random, stored one by one; the member's follow BOLT 3 | CH-OP-3 | CH-OP-3; decision CN-D3 |
| D11 | BOLT 2 reserves; the designer's reserve on the host | No reserve on the member; the host's floor is P(r) plus anchors and fee; the member-imposed host reserve (`host_reserve`, as the member's `channel_reserve_satoshis`) is the member's opt-in, 0 by default (owner OD-16 (b), 2026-12-13; `terms.md` 4.2a) | The designer's 0% client reserve (1242/2); and his incentive, "the clients do impose a minimum reserve on the LSP … then the LSP always has something to lose at the timeout" (1242/1 [S]; revcha M-5): without `host_reserve` a host may stand to lose nothing at E | 7.1, 7.2; CN-D18 |
| D12 | BOLT 2 data-loss protection | A restored wallet sends `close_request`, never `channel_reestablish` | CH-21 | CH-21 |
| D13 | BOLT 2 `max_accepted_htlcs` (up to 483) | At most 12 each way | Tower blob size; TRUC size | 7.5; decision CN-D6 |
| D14 | BOLT 5 penalties | One penalty per output, as time-locked ladders without anchors, version 3, paying the member's `payout_script` | Key-less towers; pinning | CH-5, CH-17, CH-OP-1 |
| D15 | Upstream SuperScalar and `exit.md` CH-23's "upstream format" | `to_local` and payment outputs use simple taproot channels' scripts (NUMS internal key and a revoke leaf on `to_local`; 2-of-2 second-stage leaves), not upstream's (revocation key as internal key, single-key claim leaves with CSV) | Option C needs 2-of-2 second-stage leaves; the standard scripts have vectors | Decision CN-D1 |
| D16 | The designer (topic 1242 post 2: "watchtowers with uptime uncorrelated with their actual LN node", for the LSP) | The member's penalty data, every ladder of every revoked host state, goes to a key-less tower it chooses, by default the Gazpacho public tower. Co-signing the host's commitment at every update (H19) is ordinary Poon-Dryja and not a departure (rev152b N5) | Design 2 leaves a revoked host state valid for ever; a member that is offline needs an independent answer | CH-19, CH-20; `watchtower.md` |
| D17 | Upstream (random revocation basepoints) | The member's revocation basepoint is derived in its own family (CH-18) | Restore can sign a penalty | CH-18 |
| D18 | BOLT 2 (an invalid update fails the channel; limits are enforced by failing back) | `update_refused`: the member declines to sign an update that breaks a limit the host should have kept, and the host rolls it back | CH-14 and CH-25 (iv) say "refuse"; failing the channel for a host-side rounding slip would cost every member a close | 7.4; decision CN-D12 |
| D19 | Simple taproot channels' nonces (counter-derived verification nonces; completion at broadcast); the designer, for the cooperative exit's transfer to the LSP (not for commitments): "the client has to persistently retain the scalars behind the `R` shares" (1242/1 [S]; revchb L3) | Random, memory-only verification nonces; each commitment completed on receipt and journaled fully signed; fresh nonces after every restart | No secret nonce is ever recreated, so a rolled-back journal cannot leak the factory key (`signing-round.md` 8; the designer's warning in 1242/1) | CN-7 to CN-9; decision CN-D13 (rev152a H1, L-5; rev152b L3) |
| D20 | The designer's BOLT 2 extension profile (topic 1242 post 1, "Necessary BOLT Extensions"): an even `channel_factory_identifier` TLV in `open_channel` (`protocol_id`, `factory_id`, `csv_delta`); `option_zeroconf` set by the initiator; `push_msat` for a starting balance; a deterministic initiator; a base node and extender split; a hand-over-hand outpoint change signing old and new outpoints on each `commitment_signed` | BOLT 2 messages inside Gazpacho's own message type with no factory TLV (the factory is known from the round); `csv_delta` replaced by L8's expiry rule for payments to the member and by 7.3's host timing rule for payments the member offers (revchb L2); no `option_zeroconf` flag, `channel_ready` at the factory funding's burial depth (8.2); no `push_msat` (the member starts at 0, 8.4); the host is always the initiator; no extender split; no outpoint change in 1.0.0 (CN-OP-4) | One program on both sides, opening inside the creation round; advanceless trees | 8; rev152b L1, rev152a L-5 |
| D21 | BOLT 2 closing (`shutdown`, `closing_complete`, `closing_sig`) and the extension's closing nonces | Not used in 1.0.0: a cooperative close is a factory operation; no cooperative spend of the channel output at all, `close_request` included (revchb L1) | The channel output exists on chain only after the path is published; a spend of it outside the channel engine would have no nonce rules | 13.1; rev152a L-5 |
| D22 | The designer's pseudo-Spilman leaf (topic 1242 post 1: several clients, `A&B&L` with a liquidity stock, new state chained on old) | One member per leaf, no shared stock, no chaining: in 1.0.0 the leaf is pseudo-Spilman in name only | Owner decision 9 (advanceless trees, K = 1); `refdocs` TEMP row 125 | 0; rev152b L1 |
| D23 | BOLT 3 trimming of main outputs below dust | No main output is trimmed: the host's floor keeps its own at 330 or more; a member balance below 330 is raised to 330 at the host's cost | The member's balance never pays a fee; CH-23's restore identification needs the host's `to_local` | 4.5, 4.6; rev152a L-1, L-7; rev152b L2 |
| D24 | The designer's several-rate client commitment: "For the client side commitment transasction, use multiple versions with various feerates" (topic 1143 post 21 [S], its typo kept) | One pre-signed rate on the member's commitment, host-funded keyed anchor | Owner decision 3 (no multiple pre-signed fee rates), restated with row 193; the member's commitment is its own choice to publish and the host pays its anchor (register row 218, DESIGN-2-BUILD D2B-9: CONFLICT) | 6.1; decision CN-D17 (2026-12-08, revcha M-1) |
| D25 | Register row 193's mechanism, "pays to push them out through the P2A anchor" | The member's commitment and every HTLC transaction carry a 330-sat anchor keyed to their broadcaster, not a P2A; the principle (the interested party pays above R) is kept | A P2A child slot on the member's HTLC-success lets the host pin it until expiry and take the payment by its timeout path (CH-25), and a stranger could take a coinless member's commitment's slot (CH-2) | 4.4, 5.3; decision CN-D16 (2026-12-08, revchb M1) |

[MILESTONE-ONLY] MT-14, One member per leaf (K = 1). Here: D22, a pseudo-Spilman leaf in name only (and D21, no channel-level close: see the marker of 13.1). Real 1.0: shared leaves (K > 1) with sales; K = 1 leaves keep only a minimum spare. Designed: `docs/full-scope/02-liquidity-sales.md` 4; `docs/full-scope/04-rotation-laddering.md` 10.

## 16. Design decisions

In the project's tagged form: `[TAG] title — position — options — choice and reasoning — revisit`.

- **CN-D1. [DEVIATION] Commitment output scripts: simple taproot channels, not upstream.** — `exit.md` CH-23 says commitments follow upstream's format with three departures; `docs/SLICES.md` says Slice 2 needs "Lightning's standard taproot format"; option C needs 2-of-2 second-stage leaves, which upstream's single-key leaves lack. — (a) upstream's scripts with 2-of-2 leaves grafted on; (b) the extension's scripts throughout, keeping CH-23's three departures and its txid identification; (c) the extension byte for byte. — **(b)**: one standard set of scripts with published vectors, and only the departures safety needs; (c) is impossible with C8's nSequence 1 and CH-16. CH-23's first sentence must be amended to say so (CN-OP-3). — Revisit if the host must run upstream's channel code, or if the coordinator keeps CH-23 as written.
- **CN-D2. [DEVIATION] Funding key from the tree.** — The extension sorts two fresh funding keys; the import aggregates the factory keys in signer order. — (a) the tree's output; (b) ask upstream for a leaf builder taking a standard funding script. — **(a)** for the first milestone: the output never moves (CH-22) and one member per leaf keeps it a two-party key. — Revisit for the moves of the receiving-room phase of 1.0 (groundwork decision 1).
- **CN-D3. [UNCLEAR] Shachain or flat secrets.** — The job brief says "revocation (shachain)"; `exit.md` CH-OP-3 decided flat random secrets for the host on 2026-12-03, as upstream; the designer suggested dropping shachain (topic 1143 post 34, groundwork 1.6). — (a) shachain both ways; (b) flat both ways; (c) member shachain, host flat. — **(c)**: CH-OP-3 stands for the host (no record format change), and the member's own secrets cost nothing to generate by BOLT 3. The record grows 40 bytes per update; a factory's life bounds it. — Revisit if the owner wants shachain for the host: the member then adds BOLT 3's insert check and the record and backup blobs become constant-size.
- **CN-D4. [DEVIATION] The member's output on the host's commitment: key path, no CSV.** — The extension has `<key> CHECKSIGVERIFY 1 CSV` under NUMS; open point 33 asked for the script. — (a) BIP 86 key path; (b) the extension's script with a receive-chain key, and a scan that knows it. — **(a)**: a standard wallet scan finds it; the one-block delay protects the carve-out, which TRUC replaces; the member could take the host commitment's child slot, which hurts only the host, which can evict it. — Revisit if pinning the host's forced exit becomes a practical attack.
- **CN-D5. [DEVIATION] Commitment fee: a fixed, host-paid rate, not zero** (retagged from [OPTIONS]; rev152a M4, rev152b M1). — The designer: "With 0-fee commitment transactions, *which* participant pretends to be the initiator and which one pretends to be the acceptor becomes irrelevant" (topic 1242 post 1, "Necessary BOLT Extensions" [S]): zero-fee commitments with exogenous bumping, and no opener role, so no `update_fee`. `exit.md` CH-2 asks for "a fee fixed in advance". — (a) zero fee, as the designer; (b) `commit_feerate` ≥ R, paid from the host's side. — **(b)**, owner to confirm: a coinless member's commitment then relays and confirms alone at R or above without a package, which matters while only one public server accepts packages; the host still pays every satoshi of it. **What (a) would remove:** `update_fee` and CN-15's bounds on it, the opener role, the fee term in the host's floor (7.1, L10), CN-15a's rate check (EXIT-FEES C1 would then fall on the anchor child instead), SIM-CH-10 and SIM-CH-18, and `fee_commit` in 4.5; every commitment would then need its anchor's child to confirm. — Revisit when package relay is common on public servers, or if the owner chooses the designer's zero.
- **CN-D6. [OPTIONS] `max_accepted_htlcs` = 12 each way.** — BOLT allows 483; `zero_fee_commitments` 114. — 12, 30, 114. — **12**: members only send and receive; every payment output doubles a ladder in every padded tower blob. — Revisit with measured blob sizes (V-CH-11) and payment patterns.
- **CN-D7. [OPTIONS] Penalties pay `payout_script`.** — CH-OP-1 recommends it. — (a) `payout_script`; (b) a fresh receive index per revocation. — **(a)**: a restored wallet finds it, no message needed. — Revisit if address reuse across penalties is judged a privacy problem.
- **CN-D8. [OPTIONS] HTLC signature sighash, resolved.** — Merged CH-24 and CH-19 say `SIGHASH_ALL`; draft 1 chose `SIGHASH_DEFAULT` and so contradicted them (rev152a M1). — `SIGHASH_ALL` (0x01) or `SIGHASH_DEFAULT` (0x00); both commit to the whole transaction. — **`SIGHASH_ALL`**, aligned with `exit.md`; no change to `exit.md` is proposed. — Revisit only if the coordinator prefers 0x00, which would then amend CH-24 and CH-19 together.
- **CN-D9. [CRITICAL] Slice 2 is blocked on design 2.** — The zero-balance gate forbids any member balance in an INTERIM factory; every factory the current import builds is INTERIM. — (a) import #508 first; (b) relax the gate for signet. — **(a)**, fail closed; (b) would break owner decision 1. — Revisit when #508 lands.
- **CN-D10. [OPTIONS] The exit-fees note's commitment check.** — `EXIT-FEES.md` (merged #150) recommends the member refuse any host commitment whose own rate is below R, and leaves R to the owner. — (a) check against R; (b) no check, accept the B-28 stall. — **(a)**, CN-15a, at whatever R the owner sets; `commit_feerate` ≥ R already. — Revisit with the owner's choice of R.
- **CN-D11. [UNCLEAR] Unverified details, mostly cleared.** — The extension changed materially on 2026-10-19 (pull request 1352). — Both reviews of #152 checked 4.3's and 5.1's scripts, the NUMS point and the HTLC inputs' nSequence byte for byte against the merged text: cleared. The verification-nonce derivation is no longer used (CN-7). — What remains is V-CH-13: reproduce the extension's own vectors for the parts kept unchanged. — Revisit at the next review round.
- **CN-D12. [DEVIATION] Refusing an update.** — BOLT 2 fails the channel on an invalid update; CH-14 and CH-25 (iv) say the member "refuses". — (a) fail the channel; (b) a Gazpacho `update_refused` and a rollback, failing the channel only if the host persists. — **(b)**: upstream already rolls back refused offers, and a close costs the host a forced exit. Safe either way for the member: nothing refused is ever signed by it, and the re-sent commitment n is completed once under a fresh nonce (CN-8, SIM-CH-20). The host may have signed the refused version; it holds that version and its payments until n is revoked (7.4, qr197 H1). — Revisit if the rollback adds a state the update protocol cannot recover from (simulator SIM-CH-9).
- **CN-D13. [DEVIATION] Nonces: random, memory-only, and the commitment completed on receipt** (rev152a H1, rev152b L3). — `signing-round.md` 8: secret nonces are random, never derived deterministically and never recreated; the extension's counter scheme derives the verification nonce from the shachain and completes the commitment only at broadcast; the designer warns that old backups "may cause the client to reuse `R`, which can leak a private key" (1242/1), right after prescribing, for the cooperative exit's transfer to the LSP, that "the client has to persistently retain the scalars behind the `R` shares" (1242/1 [S]; revchb L3, 2026-12-08); completing each commitment on receipt removes the need that prescription answers, since no nonce has to outlive its one signature. The MuSig2 key here is the member's factory key (CN-2), which also signs the payout. — (a) the extension's derived nonces, recorded as an exception to `signing-round.md` 8; (b) random nonces persisted to disk, as the extension also allows; (c) random, memory-only nonces, each used for one completion made on receipt, the finished commitment journaled. — **(c)**. **Why it is safe:** each secret nonce is drawn from the operating system's random source, used for exactly one partial signature, on a commitment the member has just verified, and erased before any reply; it is never written, derived or recreated, so no journal state, restore or rollback can bring it back, and no second aggregate nonce can ever meet it. A restart only loses nonces not yet used, and BOLT 2's reestablish already sends fresh ones. The finished commitment in the journal is a transaction, not a key secret. No amendment to `signing-round.md` 8 is needed. Rollback detection (CN-9) is best effort and the key's safety does not depend on it; an undetected rollback can at worst lead the member to broadcast a revoked commitment, which it never does unasked. — Revisit if a commitment must ever be completed later than its receipt (for example to re-sign at a new rate), or if a journal could be read by someone other than the member.
- **CN-D14. [OPTIONS] Who sets the member's penalty ladder** (rev152a M5). — Draft 1 had the host send the ladder terms. — (a) the host proposes and the member checks bounds; (b) the member sends its own terms in `accept_channel`. — **(b)**: the ladder is the member's protection, so the member alone chooses it; `htlc_protect_rate` is fixed. — Revisit if `htlc_min` must be agreed differently for the two directions.
- **CN-D15. [UNCLEAR] Penalty rungs under owner decision 3 (Q2): Slice 2's one rung** (2026-12-08, revcha H-1, revchb H1). — The designer, for the client side, several rates ("use multiple versions with various feerates", topic 1143 post 21 [S]); owner decision 3 and row 193: no multiple pre-signed fee rates; the tentative P1 (register row 10) keeps penalty ladders (`exit.md` CH-5, CH-17); whether decision 3 reaches penalties is Q2 (register rows 209, 218; `docs/SLICE-2-PLAN.md` S2-D17). Draft 1.2 specified only ladders, so a one-rung build read literally was rung 0 at r_min (0.1 sat/vB), with `lock_k` dividing by zero and `htlc_safe` unreachable. — (a) one rung at r_min; (b) one rung at `htlc_protect_rate` or the member's higher choice, with `htlc_min` = `htlc_safe` recomputed from it; (c) the full ladder now. — **(b)**, 10.3a, fail closed: one rate per transaction is inside decision 3 under any reading; (a) loses the revoked state in any fee rise; (c) may contradict an owner decision. **The residual, said plainly: a fee spike above `penalty_rate` for the rest of W makes the penalty late, a loss**, which only the unlocked member's live re-sign (P1) can answer. — Revisit at the owner's answer to Q2 (SL2-B6c). Code: now (SL2-B6b builds the one rung at `penalty_rate`; SL2-B1a computes `htlc_min` from it). **Answered 2026-12-17:** the owner allows fee levels on penalties only, in the small form (10.3a, the ladder profile; SL2-B6c built).
- **CN-D16. [DEVIATION] Keyed anchors, not P2A, on the member's commitment and on the HTLC transactions** (2026-12-08, revchb M1). — Row 193 (owner, 2026-12-07): "whoever has a real economic interest in getting the coins out pays to push them out through the P2A anchor"; ours: CH-2, CH-25, 4.4, 5.3. — (a) P2A everywhere; (b) keyed anchors where the member broadcasts. — **(b)**: a keyless child slot on the member's HTLC-success lets the host pin it until expiry and take the payment by its timeout path (CH-25), and on a coinless member's commitment lets a stranger take the slot (CH-2); row 193's principle, the interested party pays above R, is kept and only its mechanism changes. The host's commitment keeps its P2A, as row 193 says. — Revisit if TRUC sibling eviction is shown to defeat that pin for a coinless member. Code: now (SL2-B1a, as already specified).
- **CN-D17. [CONFLICT] The designer's several-rate client commitment** (2026-12-08, revcha M-1; register row 218, DESIGN-2-BUILD D2B-9). — The designer (1143/21 [S]): several fee-rate versions of the client's commitment, funded from the client's own side; owner decision 3: no multiple pre-signed fee rates. — (a) follow the designer for the member's commitment; (b) one rate, host-funded keyed anchor. — **(b)**, owner decision 3: the member's commitment is the member's own choice to publish, its fee comes from the host's side, and above it the member bumps with its anchor; a late own commitment delays the member's coins, it does not lose them. — Revisit with Q2 if the owner chooses the wider scope (`docs/SLICE-2-PLAN.md` Q2 (f)). Code: none.
- **CN-D18. [DEVIATION] The host reserve, pending owner question 6** (2026-12-08, revcha M-5, revchb L4; **answered 2026-12-13 by OD-16 (b): no reserve by default, the member's opt-in at C_leaf, `terms.md` 4.2a; the deviation from the designer's default reserve is D-sparedoc-2 in `docs/design-2026-12/SPARE-LIQUIDITY.md` 11**). — The designer: "the clients do impose a minimum reserve on the LSP … then the LSP always has something to lose at the timeout" (1242/1 [S]), and nodes carry "any channel reserve imposed by clients on the LSP" (1143/26 [S]); CH-14 alone lets the member's balance reach the capacity, so a host can stand to lose nothing at E and leave the fees above R to the member (DESIGN-2-BUILD row 9, D2B-21). — (a) `host_reserve` ≥ C_E always (7.2, CH-2), carried in BOLT 2's `channel_reserve_satoshis`; (b) a new field; (c) none, accepting the fee shift; (d) 0 by default, the member's opt-in. — **(d), the owner's OD-16 (b), 2026-12-13** (was (a), proposed): BOLT 2's field carries it, declared first in `join` record 10; the deviation from the designer's default reserve is recorded as D-sparedoc-2. — Revisit as D-sparedoc-1 (`docs/design-2026-12/SPARE-LIQUIDITY.md` 11). Code: L2a is in the channel engine with 0 meaning none; the setting, C_leaf, record 10 and the display are SL2-B5's.

## 17. Open points

| # | Point | Owner | Recommendation |
|---|---|---|---|
| CN-OP-1 | Message numbers, TLV types and encodings for the channel messages and `close_request` inside Gazpacho's message type; the channel area's journal record types and which are anchored (9.4; revcha M-4) | `messages.md`; `journal.md` | With the next messages pass (`exit.md` open point 39) |
| CN-OP-2 | Derivation branches of the member's channel keys, CH-18's family, the anchor key and the per-commitment seed | `docs/notes/keys.md` | Fix before any code (CH-18) |
| CN-OP-3 | Amend `exit.md` CH-21: the host answers `close_request` only by publishing (13.1, D21; fix round 2, revcha R2-L2). Amend `exit.md` CH-23 to name this document's scripts (CN-D1), close open point 33 (CN-D4), and add the commitment fee to CH-14's host floor (EXIT-FEES section 9; 7.1) | Coordinator | After this draft's review |
| CN-OP-4 | The receiving-room phase of 1.0: moving the funding output; standard funding keys | That phase's specification | Groundwork 2.3, decisions 1 to 3 |
| CN-OP-5 | `close_answer_blocks` | `exit.md`; owner | 144 on signet. Specified 2026-12-12 (Slice 3, proposed): `exit.md` 4.3 `CLOSE_ANSWER_BLOCKS`, floor (D + 3)·A + M_host, and CH-21 |
| CN-OP-6 | The member's own maximum for `W_host` and its minimum W | Owner; `terms.md` | W ≥ 144 signet, ≥ 2,016 mainnet (CH-15); `W_host` ≤ 144 |
| CN-OP-7 | The member's default ladder rates and `R_rungs`, which fix `htlc_min` and `state_blob_size` | Owner; `exit.md` CH-5 | **Closed 2026-12-17:** 10, 20, 50, 200 sat/vB, `R_rungs` = 4 on targets 0 and 2, 1 on target 1 (10.3a); `htlc_min` 2,220 sat, `state_blob_size` 9,216 bytes |
| CN-OP-8 | The rate R on the host's commitments (EXIT-FEES `[CRITICAL]`) | Owner | CN-15a works at any R |
| CN-OP-9 | Which servers accept the HTLC transaction's package (Core 28+); how the wallet checks that a counted server accepts packages, and `PKG_CHECK` (L7 (b); revcha M-3) | Chain port | `exit.md` open point 14; `PKG_CHECK` = 144 blocks; until a check exists, L7 (b) counts every such payment toward L6 (fail closed) |
| CN-OP-10 | The payment specification: onion, invoices, the host's node | Owner; new spec | Groundwork 2.8 |
| CN-OP-11 | V-CH-13: the extension's own vectors for the parts kept unchanged (CN-D11) | This spec | Next review round |
| CN-OP-12 | Q2: does owner decision 3 reach the member's penalties (and its own commitment)? Fixes whether 10.3a stays or the ladders of 10.3 return (CN-D15) | Owner; register rows 209, 218; `docs/SLICE-2-PLAN.md` Q2 | **Answered for penalties 2026-12-17:** ladders, the small form (10.3a); the member's commitment keeps one rate |
| CN-OP-13 | After a restore, the current host commitment's payment outputs (12.3): put the S4 release records and the current state's payment details into the backup blob? | This spec; `watchtower.md` 2.4 | Decide with SL2-B7; until then, part of the restore exclusion |
| CN-OP-14 | (Independent verification 2026-12-09, `docs/reviews/verifyscope-2026-12-09.md` M5, Medium; gap G21.) The member's channel limits in the host's node (register row 264, tentative): `fee_ceiling` mapped to the member's absolute fee cap is a category error. `fee_ceiling` bounds the commitment fee *rate* the host may set by `update_fee`, which drives trimming and dust exposure; tied to the spend cap, a person raising that cap silently raises their dust exposure. `min_expiry_delta` must be at least the member's own worst-case exit time from its held tree's depth, (d + 3)·A + B + margins (topic 1242 post 1 [S]), never a constant. The tip given to the engine must be the counted, trusted tip (T_dl), never one server's claim | Owner; `exit.md` open point 18 | Give `fee_ceiling` its own term (`exit.md` open point 18, option c). Derive `min_expiry_delta` from the held tree. Fail closed on an unknown tip |

## 18. Test vectors to produce

Each in `tools/spec-vectors.py`, section CH, with expected bytes, txids and amounts, built by an independent reference (Python), and checked by the C engine's unit tests:

| # | Vector |
|---|---|
| V-CH-1 | The funding script from two factory keys in signer order with the BIP 86 tweak, against the import's leaf output 0 |
| V-CH-2 | Key derivation (BOLT 3 appendix E, reused unchanged) |
| V-CH-3 | The member's per-commitment secrets (BOLT 3 appendix D, reused), and the host's flat secrets checked against their points |
| V-CH-4 | Commitment transactions, host's and member's: commitment 0 (member at zero), balances both sides, 1, 2 and 24 payments, a payment at `htlc_min` − 1 (trimmed) and at `htlc_min`, a member balance of 1, 329 and 330 sat (raised to 330 by `topup`), the host exactly at its floor; every output value and the fee, checked against 4.5 |
| V-CH-5 | HTLC-success and HTLC-timeout for each payment of V-CH-4, their txids, both signatures under `SIGHASH_ALL`, and their anchor-only children |
| V-CH-6 | The member's anchor-only child for a commitment and its package rate |
| V-CH-7 | Penalty ladders for a revoked host commitment with two payments: targets 0, 1 and 2, every rung's lock, fee and output |
| V-CH-7a | The ladder profile (10.3a): the penalties of V-CH-7's state, four rungs at 10, 20, 50 and 200 sat/vB on targets 0 and 2 and one at 10 sat/vB on target 1, each rung's relative lock (0, then ⌊k·L/(R'−1)⌋), fee and output; `htlc_min` = `htlc_safe` at 10 sat/vB; the half-value cut's thresholds for payments (2,220 / 4,440 / 11,100 / 44,400 sat) and `to_local` (5,800 / 14,500 / 58,000 sat); and rung 0 of a revoked `to_local` below 2·F(0, 10 sat/vB) paying min(F, v/2, v − 330) (D-penladder-3) |
| V-CH-8 | The state blob plaintext and ciphertext for V-CH-7, and a backup blob (`watchtower.md` 2.1, 2.4) |
| V-CH-9 | `htlc_min`, `htlc_safe`, the dropped rungs of a small payment's ladders, and the host's floor (7.1), at `commit_feerate` 0.1, 1 and 10 sat/vB; and `htlc_min` = `htlc_safe` under the ladder profile at `penalty_rate` 10 sat/vB (the only rate it allows) |
| V-CH-10 | No nonce vector: nonces are random (CN-7). Instead, a transcript check over V-CH-4's states: every member partial signature uses a distinct nonce, and none is produced twice |
| V-CH-11 | `state_blob_size` at 12 + 12 payments and `R_rungs` = 8, and under the ladder profile (11.2): 4 + 4 payments, 4 rungs on targets 0 and 2 and 1 on target 1, 9,216 bytes; a full state's tower blob fits it and not 8,192 |
| V-CH-12 | Restore identification: a host commitment's number found by matching `to_local` from the record, including a state with the host exactly at its floor (its `to_local` present, rev152a L-1) |
| V-CH-13 | The extension's own vectors for the parts kept unchanged (`to_local`, payment outputs, second-stage outputs), reproduced |
| V-CH-14 | The member's commitment cost (6.4): the sizes `V_cm(k)` for k = 0, 1 and 24, `V_ao`, `V_wc`, `V_sw`, `V_htlc` and `V_sw2` to the vbyte from signed transactions; `C_commit`, `C_sweep` and `C_pay` at 0.1, 1 and 10 sat/vB; and T1-4's `C_leave` with the commitment at R = 0.1 and r = 10 sat/vB (15,306 sat [R]) |

## 19. Simulator tests

Each asserts outcomes: amounts at the right scripts, txids, and who can spend what, from the confirmed transactions alone (`exit.md` X-I6). Each rule's test is also run with the rule switched off and must then show the loss.

| # | Scenario | Pass when |
|---|---|---|
| SIM-CH-1 | Payments both ways, many rounds | Both balances change by the amounts; every commitment pair verifies; the host's output equals 4.5's formula |
| SIM-CH-2 | The member leaves alone with two payments in flight (one incoming with secret, one outgoing expired), coinless | Its HTLC transactions confirm with the anchor-only children at the anchor-only rate; it receives balance + incoming at its scripts after `W_host` |
| SIM-CH-3 | H-1: the host forces out a member with a balance and a payment | The member's `to_remote` at its receive-chain script equals its balance; the payment resolves by its leaf |
| SIM-CH-4 | Crash at every journal point S1 to S5, both sides, then restart | No loss: the member can close on its latest commitment and answer every revoked host commitment |
| SIM-CH-5 | Host publishes a revoked commitment with two payments while the member is locked; only a tower runs | Every output reaches the member's `payout_script` less ladder fees; with the host's HTLC transaction winning the race on a payment output, the second-stage ladder takes its output. Under the ladder profile, member locked, at markets of 5, 15, 40 and 150 sat/vB: the lowest rung above the market confirms once its lock has passed, and the amounts at `payout_script` equal each swept value less ⌈rate × size⌉ of that rung; no rung confirms before its lock; a watcher that starts late still sweeps (`tests/channel/test_channel_ladder.c` chain_race) |
| SIM-CH-5a | The Slice 2 profile's two edges (10.3a): (a) the rung built at r_min (0.1 sat/vB) instead of `penalty_rate`, market at 5 sat/vB for all of W, member locked, only a tower; (b) the rung at `penalty_rate` = 10 sat/vB, market at 20 sat/vB for all of W; (c) as (b) with the member unlocked; (d) (fix round 2, revcha R2-M1) the host pays the member until its `to_local` is 2,800 sat in state n, goes on to its floor, then publishes revoked state n; member locked, tower only, market at 10 sat/vB; and the same with a revoked `to_local` of 1,000 sat and the market at 4 sat/vB (its rung pays 670 sat, about 4.6 sat/vB on about 145 vB [R]) | (a) shows the loss: the host's delayed path takes the revoked `to_local`, so the rule's test fails with the rate check removed; (b) the same loss under the one-rung profile, recorded as its residual; under the ladder profile (2026-12-17) the 50 sat/vB rung confirms after its lock instead; (c) the member re-signs live above the market and its `payout_script` receives the swept value less the live fee. (d) the target-0 rung exists and confirms: `payout_script` receives the revoked `to_local` less the rung's fee (at `penalty_rate`, or at most half the value under the ladder profile: 1,400 sat at 2,800 and 500 sat at 1,000, D-penladder-3), and the host's delayed path receives nothing. With the rung dropped by the half-value cut, the host keeps the 2,800 sat |
| SIM-CH-6 | A re-sent `commitment_signed` with a different HTLC transaction | Refused; channel fails; the journaled txid is the one in the tower blob |
| SIM-CH-7 | (a) A re-sent `commitment_signed` for a completed n with a new host signing nonce; (b) the member's journal rolled back to before n's completion, with no restore, and the host re-sending n with a new nonce (rev152a H1); (c) a reconnection without a restart while commitment n is pending (rev152b R2-L2) | (a) ignored, no partial produced; (b) the member signs only under a freshly drawn nonce; across the whole transcript no member nonce appears twice, and the factory key cannot be computed from the transcript; (c) the `channel_reestablish` carries a new verification nonce, the old secret nonce is erased, and n is completed under the new one only |
| SIM-CH-8 | CH-12 / L9: a payment above `UNPROTECTED_MAX`, tower slow to acknowledge | No secret released until the acknowledgement; below the cap no wait |
| SIM-CH-9 | Each cap L2 to L8 exceeded by one sat or one block; and L7 (b): no counted server has accepted a package within `PKG_CHECK` blocks, with a protected-size incoming payment and the budget L6 too small for it | Refused or failed back as 7.4; nothing credited; with L7 (b) removed, the payment is committed, released, and on the member's commitment its HTLC-success is refused by every server until the host's timeout path takes it |
| SIM-CH-10 | `update_fee` below the tree rate, above the ceiling, or breaking the host floor | Refused; channel fails; the member's output unchanged at every rate accepted |
| SIM-CH-11 | Restore from a stale backup, the host publishing a commitment revoked after it | `close_request` only; no `channel_reestablish`; with a tower, the penalty takes it; without, the loss is recorded and shown `at_risk` |
| SIM-CH-12 | Restore with two towers, one answering "none" for its newest blobs | Merge gives the full record; completeness judged against the guard |
| SIM-CH-13 | An INTERIM factory: the host offers a payment | Refused; the member's balance stays 0 on every commitment signed |
| SIM-CH-14 | The gate fails after a balance exists | `gate_failed`; the channel freezes; the member leaves by its held path and receives its balance |
| SIM-CH-15 | Payments at `htlc_min` − 1, `htlc_min`, `htlc_safe` − 1 and `htlc_safe`, with the budget L6 one sat from full | Trimmed or unprotected ones counted toward L6 and the one that overflows it refused; every rung kept leaves ≥ 330 sat; a revoked state then costs the member at most `UNPROTECTED_MAX` (`watchtower.md` WT-T25, WT-T26). Under the ladder profile the same at `htlc_min` = `htlc_safe` computed at `penalty_rate`: no payment is untrimmed but unprotected |
| SIM-CH-16 | The host behind on reconnect; the member behind on reconnect | 12.2's actions; no commitment completed by a member proven behind |
| SIM-CH-17 | Payouts at E with a payment in flight and the channel output unspent | The member receives at least its capacity |
| SIM-CH-18 | A host commitment at own rate R − 1 sat/kvB, at R, and without its anchor | The first and third are refused and not co-signed; R is co-signed (EXIT-FEES C1) |
| SIM-CH-19 | HTLC signatures under 0x00, 0x03 and 0x83, and one that does not verify (CN-12, CN-14) | Each refused; no commitment completed, the state unchanged, the channel failed; under 0x01 accepted |
| SIM-CH-20 | Refuse, roll back, re-sign: the host offers a payment breaking L6, the member refuses it, the host re-sends `commitment_signed` for the same n without it under a new nonce (rev152a M2) | One completed commitment n, one member partial signature for n; the refused version never completed |
| SIM-CH-21 | Opening refusals (8.3): a funding script mismatch, W below the member's minimum, `W_host` above its maximum, `commit_feerate` out of bounds, `max_accepted_htlcs` 13, a non-zero member balance at commitment 0, host-supplied ladder terms (rev152a M5, L-6) | Each refused; no creation acknowledged; the member's own ladder terms used whenever it is accepted |
| SIM-CH-22 | A 13th payment toward the member (7.5); an INTERIM factory's incoming payment (L1) | Refused, never committed |
| SIM-CH-23 | A restored wallet, and a wallet that detects a journal rollback, each holding fully signed old commitments (CN-9) | Neither broadcasts nor completes a pre-restore commitment; the completed commitments exist only in the encrypted journal, never in the penalty file, a copy or a tower blob (CN-11) |
| SIM-CH-24 | A member balance of 1 sat and of 329 sat; the host exactly at its floor (4.5, L10) | The member's output is 330 sat on both commitments, the host's output carries the `topup`; one sat more for the host is refused |
| SIM-CH-25 | Early release (rev152b R2-M1): a payment of 50,000 sat to the member; the member's code is driven to release the secret (a) after step 2, before the host's `revoke_and_ack` for `n_h`; (b) with a host commitment `n_h + 1` that lacks the payment (built as if `commitment_signed` preceded `revoke_and_ack`), the host's `revoke_and_ack` for `n_h` received; (c) after step 4 in BOLT 2's order. In (a) and (b) the host then closes on its latest valid commitment | (a) and (b): no `update_fulfill_htlc` sent and no S4 record (L9, CH-12); the forced close on `n_h` or the payment-less `n_h + 1` leaves the member's balance unchanged and the host cannot claim upstream with a secret it never received; in (b) the member's `commitment_signed` check fails, since it builds `n_h + 1` with the payment. (c): released; on a forced close the member's payment output of 50,000 sat exists on the host's commitment and is claimable by the member with the preimage |
| SIM-CH-26 | CN-13 (revchb M3): a reconnection in which the host's retransmitted updates would yield a different host commitment `n_h + 1` than the one journaled in S1; then the host revokes `n_h + 1` and publishes it | The member refuses to sign the variant and fails the channel; across the transcript the S1 txid is the only host commitment `n_h + 1` ever co-signed; the published revoked `n_h + 1` is the S1 one, and the tower's penalty sweeps it to `payout_script`. With the check removed, the host publishes the unrecognised revoked variant and keeps the member's balance in it |
| SIM-CH-27 | Opening under the ladder profile (8.3): an `accept_channel` with `R_rungs` = 2, one with rung 0 at 9 sat/vB, one with the one-rung profile's 5 bytes | Each refused by the host (`penalty_terms`); a member configured so refuses to send it; no creation acknowledged |

## 20. Review checklist

1. Section 4.3: are the scripts exactly the extension's final text (CN-D11)? Can any output of the member's commitment be spent by the host before the commitment confirms?
2. Section 4.5: does any fee or anchor ever come out of the member's output, at any rate or HTLC count, apart from 6.1's one bounded exception?
3. Section 5: is each HTLC transaction's txid fixed by the signatures exchanged? Can the host obtain a second signed variant?
4. 9.3 and L9: can the member release a payment secret before the payment is irrevocably committed (BOLT 2 order, R2-M1)?
5. CN-7 to CN-9: is there any path on which one secret nonce signs twice, or a secret nonce is stored, derived or recreated?
6. Section 7.3: is every loss named in `exit.md` covered by a cap, and is any cap checked only at commit and not at release where it must be both?
7. Section 9.4: at each crash point, can the member close and answer every revoked state?
8. Section 10: can the record and ladders rebuild and sign every penalty of every revoked state, and does any copy let a thief do anything but pay the member?
9. Section 12: does any reconnection path tell the host that the member is behind before the host has committed?
10. Section 14: can any message credit a member in an INTERIM factory?
11. Section 15: is any departure missing?
12. Section 10.3a: does any path sign a penalty below `penalty_rate`, or let `htlc_min` and `htlc_safe` differ under the ladder profile? Is the residual (a fee spike above 200 sat/vB for all of W, or above 10 sat/vB on a first-stage payment output the host never claims) stated wherever the profile is?
13. Section 6.1: does any sentence say "the host pays" without "up to R" (row 193)?
