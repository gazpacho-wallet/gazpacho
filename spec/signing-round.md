# The signing round

Specification draft 5, 2026-12-03. **Draft 5 applies the signing checks (section "Changes in draft 5") and is not itself reviewed.** Draft 4, 2026-11-12, amended 2026-11-17 (BD, section 2; the amendment is not itself reviewed). Status of draft 4: draft 3 corrected after a third, joint review of the five Slice 1 specifications (`docs/reviews/spec-review-3.md`), which judged draft 3 "ready after listed changes" and found that no finding needs a different cryptographic design. Draft 4 has not itself been reviewed. The parts on proving fault are this project's own design and have had no outside review. Values marked **proposed, owner to confirm** are Slice 1 choices the owner has not objected to and has not yet confirmed.

A signing round produces group signatures for a set of transactions. One engine runs every round in Gazpacho: creating a factory, updating a layer, rotating, closing. It follows the MuSig2 standard (BIP 327) and uses the imported signing code, with the exceptions in section 13.

Companion documents: `safety-rule.md` (draft 5), `messages.md` (draft 3), `terms.md` (draft 3) and `journal.md` (draft 4), brought in line with this draft; `exit.md` (draft 4).

Marks used where it matters: **[C]** read in the imported code (file and line); **[S]** checked in a primary source (the secp256k1-zkp headers at the pinned commit were read for this draft; statements about BIP 327 rely on the passages review 2 fetched and quoted); **[R]** reasoning, not yet checked by a source or a test. Line citations into the import are at the pin `e6573950` unless they name `50f7fa13`, the pin of the re-import of 2026-11-16 (`core/superscalar/IMPORT.md`); passages that re-import changed cite the new pin.

## Changes, 2026-12-17: the solo tree (job solospec; owner question 1)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** SAFE lane; not itself reviewed; the code is not yet built (`docs/design-2026-12/SOLO-TREE.md` 6). New section **13a**: how the creation round builds, checks and signs a solo-tree factory (`terms.md` 4.2b): the items, the one tier, and the import's prefix build that is the solo tree's second build (E1). Sections 4.1, 5 and 13 are otherwise unchanged.

## Changes, 2026-12-12: the opening inside the creation round (SL2-B9 spec pass)

Built on tentative owner decisions (2026-12-07); not itself reviewed. SAFE lane. Source: `docs/notes/d2-open.md` 3 and 6. Section 14.2 is no longer "not specified yet". Step 7 under design 2: the host saves the combined result as soon as every partial signature is verified, before the opening, and releases it only after every commitment 0 is stored. A host restart (not a restore) with that result saved resumes the attempt instead of starting a new one (D-sl2b9spec-7). A restored host never resumes (`safety-rule.md` H13).

**Fix round 1 of #243 (2026-12-13; reviews revbsa and revbsb).** The host resumes after a restart only when its saved result **and every member's commitment 0, journaled fully signed**, are durable. Verification nonces live in memory only (`channel.md` CN-7), so an opening interrupted at any earlier point fails the attempt (revbsa H-1; D-sl2b9spec-7, D-sl2b9spec-12). Before release, a status request gets no result (revbsb L-2).

## Changes, 2026-12-12: the minimum spare (balance gate B0-3)

Built on tentative owner decisions (OD-16, 2026-12-07); not itself reviewed. SAFE lane. Section 4.1's leaf-split row follows the proposal's spare rule (`messages.md` 7.2 record 52; `terms.md` 4.2a). Rule 1 builds every new design-2 tree with the import's capacity mode: every capacity c, leaf stock S_min(R), sized bottom-up. Rule 0, the half split, stays for INTERIM trees and saved design-2 factories.

## Changes, 2026-12-09: the cooperative close (`close.md`)

**Built on tentative owner decisions (2026-12-07) and decision register row 252; not itself reviewed.** A marked, dated exception to the frozen proto specs (D2B-19). The close round, purpose 4, is specified in `close.md` 6: a pause check (`close_check`, `close_answer`), then one tier with one item, every participant a signer; no `round_ack`; a retry keeps the funding outpoint and the member's output identical (`close.md` 6.5), the reverse of creation's H11. Sections 5 and 10 point there. Draft 3 of `close.md` (review A-L4): section 10's Unfinished bullet names the close as its exception: an Unfinished close is an offer, not a forced exit.

## Changes, 2026-12-08: payouts in the creation tier (DESIGN-2-BUILD S2)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.** Not itself reviewed. A marked, dated exception to the frozen proto specs (`docs/design-2026-12/DESIGN-2-BUILD.md` D2B-19: the note recommends editing `spec/`, which governs the code, and carrying each edit into the new set).

| Change | Where | DESIGN-2-BUILD |
|---|---|---|
| 4.1's end-height and distribution rows follow `safety-rule.md` C8's new rows | 4.1 | SR-7, SR-8 |
| Fix round 1 (revd2sa L3, made in S4): 4.1's tree fee rate row names the member's floor `max(100, min_tree_feerate)` | 4.1 | SR-5 |
| The creation tier under design 2: one nonce per signer per payout; a member signs exactly the payouts whose spent output it is a signer of; payout partial signatures in the same message as the tree's; the aggregated payout signatures released only after every commitment 0 is stored | 5 | SG-1, SG-3 |

## Changes in draft 5 (2026-12-03): the signing checks

Not itself reviewed.

| Change | Where |
|---|---|
| A member with no saved seat key sends no nonce | 2 (BD5) |
| The creation tier holds every payout and the distribution transaction under design 2; channel commitments are not its items; the first channel exchange inside the round | 5, 6 step 8, 14.2 |
| Watches on input 0 of the lobby's funding transactions; H11's common input 0 | 6 step 9, 11, 12.1 |
| Reviews of #138: the state Funded, not live; a closed seat's creation is never Live; "in progress" for one round per output | 7 |

## Changes, 2026-11-17: BD, a one-way binding sent at Ready

**Naming.** BD is the binding decision of 2026-11-17, and BD1 to BD6 are its rules. The binding check called them K1 and K1-1 to K1-6; they were renamed so as not to clash with K1 of `docs/DECISIONS-WITHOUT-OWNER.md` (the chain lag limits) or with the journal's vectors J1 to J6.

**Not itself reviewed.** Owner decision of 2026-11-17 on the check `docs/notes/k1-join-binding-check.md` (option c with its five additions). It reverses one part of review 2's N17, the factory key's half of the binding; N17's other changes (a contribution key per lobby, duplicates refused) stand. The round identifier is unchanged.

| Change | Where |
|---|---|
| The factory key signs only group-signature items, and no binding | 2 |
| The binding is signed by the contribution key only, and sent with the factory key in the seat's first `ready`, not in `join` | 2; `messages.md` 6.3, 6.4 |
| The factory key is derived at the first `ready`, under the seat's saved epoch; it is never derived at `join` | 2 |
| BD5: before the first nonce, the factory key is derived again and compared with the one saved at Ready | 2 |
| `round_propose` carries one binding signature per participant | 4 |

## Changes, 2026-11-16: the host-paid tree fee rate

Not itself reviewed. The fee row of section 4.1 follows `terms.md` 4.4: the rate is at least 100 sat/kvB, the fee is the host's, and the member's ceiling is a sanity bound. The meaning of the fee record does not change: on this pin it carries `fee_per_tx_sat`; at the re-import of #46 record 30 carries the rate itself, equal to `tree_feerate`, and this rule keeps that.

## Changes after review 3

| Finding | How it was handled | Where |
|---|---|---|
| F1 shape against the import | The level arity is the terms' interior widths followed by the leaf kind 3; the engine checks after building that every leaf is a one-member pseudo-Spilman leaf; test 12 checks the leaf kinds. Confirmed by building on the build server (`terms.md` section 4.2) | Sections 4.1, 13, 16 |
| F3 restore | S5 rests on the fresh-key rule; reason 12 means "the proposal lacks my current key for this lobby"; the epoch is drawn untagged, so nothing secret is journaled | Section 3 S5; section 8 |
| F4 leaf amount, F17 fixed levels | Leaf and funding amounts, fee per transaction and `fixed_levels` = D are functions of the terms (`terms.md` section 4.2) | Section 4.1 |
| F5 placement | Fixed by this specification at the import's value 0; not a proposal field; `messages.md` has no placement record | Section 4.1 |
| F6 creation states | Unfinished creation becomes Abandoned at the unfinished deadline; one name each for Abandoned and Dead; Dead records are no longer consulted, never removed; late funding re-runs the time checks | Section 7 |
| F7 C7 record | The tree digest is defined (`messages.md` 7.12); S1 saves the tier and item indices | Section 3 |
| F8 chain actions, F15 secret tag | Requirements on the core contract: watch a txid, watch an outpoint, a secret-tagged randomness request | Section 12.1 |
| F9 lost `start` | `start` is signed, saved and resent; a valid proposal for a check the member answered and was chosen in stands on its own | Section 6 step 1; `messages.md` 6.9 |
| F10 same identifier, other bytes | Every case is keyed on the round identifier (rule S6); contribution keys are now inside the identifier | Section 3 |
| F12 key before the lobby | A fresh index per new connection, bound to the lobby at `join` | Section 2 |
| F14 `round_abort` items | Slice 1 aborts whole rounds only; the tier and items are optional odd records | Section 4 |
| F18 hash order | Noted against the upstream fix | Section 12 |
| F24 anchors | Always on in 1.0.0 | Section 4.1 |
| F26 resend after reconnect | The member resends its saved `round_partial_sigs` after `hello` | Section 6, step 5 |
| F27 funding script length | Checked to be 34 bytes before `factory_set_funding` | Section 12 |
| G15, G17 | The nonce function uses the tweaked key-aggregation cache; the member waits one step timeout for the result | Sections 6, 8 |
| F19 stale text | Companion line; `messages.md` is no longer provisional; open point 3 closed | Header, section 17 |
| Slice 1 values | No distribution transaction; short life and host timeout; burial 3; deadlines (all **proposed, owner to confirm**, `safety-rule.md` section 12) | Section 15 |

## Changes from draft 2

| Finding | What changed | Where |
|---|---|---|
| N1 restore and the restart frame | A restored party never contributes with a key from before the restore; a replayed proposal naming one is refused | Section 3 rule S5; `safety-rule.md` section 9 |
| N4 no acknowledgement, no reconnect request | `round_ack` and `round_status_request` added; the host keeps results; creation has a step 9 | Sections 4, 6, 10 |
| N5 parameters never listed | New section 4.1, every setting that changes the tree's bytes, with source and C8 range; build sequence in section 13 | Sections 4.1, 13 |
| N6 retries against one tree per output | A retry after any released partial signature uses a new funding outpoint; the exposure record is written before the first partial signature | Section 11; `safety-rule.md` C7, H11 |
| N7 four contradictions | Rules per (round, tier, item); item indices unique in the round; tier inside the signed nonce; Aborted only before any partial signature; restart answer per item | Sections 1, 3, 4, 7 |
| N8 nonce function | `musig_generate_nonce` no longer named; the engine calls `secp256k1_musig_nonce_gen` directly with randomness from the port, tagged secret, and the message and an extra input | Sections 8, 13 |
| N9 channel states in tiers | Not specified in draft 3; requirement stated | Section 14.2 |
| N10 layer-update identifier | Not specified in draft 3; requirement stated | Section 14.3 |
| N2 leaf change | Draft 2's "Leaf change" tier withdrawn | Section 14.1 |
| N11 frozen terms | Both terms digests in the identifier; values frozen across attempts | Sections 3, 11 |
| N13 import hazards | Guard table extended; the overflow guard corrected; all session kinds mapped | Sections 12, 13 |
| N14 Unfinished | Stays paused, asks on reconnect, exits after a deadline; option of the host signing first in two-party tiers recorded | Sections 7, 10, 17 |
| N15 fault table | Two rows weakened; evidence includes the identifier's preimage; unsigned nonce sets stated | Section 9 |
| N16 unfunded creation | Funding transaction in the proposal; records end when a funding input is spent elsewhere; Abandoned state | Sections 4, 7 |
| N17 contribution key | Per lobby, two-way binding, duplicates refused, factory-key sentence corrected | Section 2 |
| N18 nonces at the ready check | Stated as incompatible with the identifier rules as written | Section 11 |
| N19 rotation | Partial rotation falls back to paying across | Section 5 |
| L8 deterministic last-signer nonce | Recorded, not adopted | Section 17 |

Review 1's residuals that this document carries: F4 (state table per tier) by N7; F5 (tier wording, indices, digests, restore) by N1, N7, N11; F6 (randomness) by N8; F10 (evidence, key) by N15, N17; F14 (hazards) by N13.

## 1. Parties and scope

- The **coordinator** is the host. It is also a signer in every transaction.
- **Members** are the other signers. Each talks only to the host.
- A round covers one or more **items**. An item is one transaction input to be signed. It has: an index, **unique within the round across all tiers** (0, 1, 2 … in tier order); its kind (tree node, distribution, penalty, or one input of a multi-input node; section 13); the output it spends; the signature digest; the ordered keys of its signers; and its **signing mode** (key path with a stated tweak, or script path with a stated leaf). A member signs only the items on its own path. Because the round identifier is unique, (round identifier, index) names an item uniquely everywhere.
- Items are grouped into ordered **tiers** (section 5).
- The engine does not decide whether signing is safe. It asks the safe-to-sign module (`safety-rule.md`) and obeys it.
- Every item is signed with a 64-byte signature, the default hash type and no annex.

## 2. Keys

- The **factory key** is the member's key in the group signature, one per lobby, derived under the current restore epoch (`safety-rule.md` section 9). Within the protocol it signs **group-signature items only**: since BD (2026-11-17) it signs no binding statement and no protocol message. The import also pays two kinds of output to it: the distribution transaction's outputs [C: `factory.h:1258-1261`] and the penalty transaction's outputs [C: `factory.h:536-541`]. So it will later sign ordinary single-signer spends of those. Draft 2's "signs nothing but group-signature items" was wrong for the import. A payout destination other than the factory key is to be requested from SuperScalar; it fits owner decision 6 ("a destination per member").
- The **contribution key** signs the member's round messages. It is derived **per lobby**, under the restore epoch, and is never the member's long-lived node key. In `messages.md` it is the member's per-lobby BOLT 8 key. Published evidence (section 9) therefore links nothing beyond the lobby.
- **Which key before the lobby is known** (review 3, F12). The member opens a connection with a BOLT 8 key before it may know the lobby (a `hello` with scope zero lists lobbies). Rule: for every new connection that is not for a lobby it already has a seat in, the member allocates a **fresh key index** (saved in `key_index`, with the guard of `safety-rule.md` R6, before the handshake), and uses that key as BOLT 8 key; if it joins a lobby on that connection, that key becomes the lobby's contribution key, bound to the lobby by the saved `join`. Its factory key is the key at the next index, derived at the seat's first `ready` and bound there (BD). A connection for a lobby with a seat reuses the seat's key. An index allocated and never used for a join is simply skipped; nothing ever reuses it.
- **Binding, one way** (BD, 2026-11-17, replacing draft 4's "both ways"; `docs/notes/k1-join-binding-check.md`). The contribution key signs `TH("gazpacho/bind", lobby || factory key || contribution key)`. The member sends that signature and the factory key in the seat's **first `ready`**, not in `join` (`messages.md` 6.4). The factory key signs no binding. Every participant's binding signature travels to every signer in `round_propose`, so anyone can check that each contribution key vouches for its factory key. The host keeps one (contribution key, factory key) pair per seat for the lobby's whole life and refuses any key that another seat, past or present, used (`messages.md` 6.4, rule BD1). The member checks that its own pair is in the list exactly once (`safety-rule.md` C7).
- **When the factory key is derived** (BD). Never at `join`. At the seat's first `ready` the member derives the factory public key at the seat's key index plus one, under the restore epoch saved with the seat, and saves it before sending (`messages.md` 6.4, BD2 and BD3). If the saved epoch is not the current one, the seat is stale and no `ready` is sent. The factory **secret** is derived only to sign the group-signature items of a round and is wiped after them.
- **BD5. Compare again at signing.** Before it generates any nonce for a round, the member MUST derive its factory key again (under the seat's epoch and index), and MUST compare the public key with the one saved at the first `ready` (`journal.md` record `seat_key`) and with its entry in the proposal. On any difference it MUST NOT send a nonce (the same comparison at a later `ready` is BD5a, `messages.md` 6.4). It sends `round_abort` with reason 12 and keeps the seat's factory key unchanged. A difference means the seed in use is not the one that made the seat, for example a mistyped passphrase. Signing with it would release partial signatures that cannot verify, for which the member would be blamed. A member with no saved seat key sends no nonce (fail closed).
- The **host's long-term key** signs terms, proposals and results, and serves as the host's contribution key for its own nonces.
- Every signed protocol message is a tagged hash with a tag specific to this protocol, so it can never equal the digest of a transaction.
- A participant list with any key twice is refused.

Rationale. Draft 4 bound the keys both ways (review 2, N17: "no seat can claim another party's key"). The check of 2026-11-17 (`docs/notes/k1-join-binding-check.md`) found that only the contribution key's half carries evidence. Section 9 proves every fault by the accused's contribution-key signatures, and BIP 327 key aggregation needs no proof of possession. Claiming another seat's factory key gains nothing: nobody else can make partial signatures for it, and the blame falls on the contribution key that claimed it. BD1 and C7 refuse such a list. The factory key's half cost a seed derivation at Join, before the person had pressed Ready.

## 3. What identifies a round

```
round_id = tagged_hash(
    protocol name and version,
    chain (genesis hash),
    host's long-term key,
    outer terms digest, frozen current-values digest,
    funding output and amount,
    ordered participant factory keys and contribution keys,
    purpose, tier structure,
    for every item: index, output spent, signature digest, signing mode, ordered signer keys,
    host's fresh random value for this attempt )
```

- The signature digest already commits to every spent amount and script, every output, lock time and sequence. So every proposal parameter of section 4.1 is bound through the digests. The signer set and signing mode of an item are not in the digest, so they are listed separately.
- The current-values digest already includes the outer digest (`terms.md` section 6). Both are listed, as owner decision 1 describes; the cost is 32 bytes.
- A member computes the identifier from transactions it built itself. A member whose tree differs from another signer's computes a different identifier, so the other signers' nonce signatures fail against it at step 5, before any partial signature. This property is kept on purpose.
- The **contribution keys** are inside (draft 4; review 3, F10): every nonce signature is checked under them and section 9's evidence rests on them, so a round identifier now names the keys its nonces are signed with. 33 bytes per participant.
- The **tree digest** is the same hash without the protocol, host key, terms digests, contribution keys, purpose, tier structure and host random value: it names the transactions alone (`messages.md` section 7.12). C7's record holds it, and "the same tree" means the same tree digest (`safety-rule.md` C7).

**Rules on contributions.** These replace draft 2's single sentence, which read literally forbade every tier after the first (review 2, N7a and b).

- **S1. Save before the first nonce of a tier.** Before a party sends its nonces for a tier, it saves durably: the round identifier, the proposal's bytes, and the tier and item indices it is about to send nonces for (`journal.md` records `round_started` and `round_proposal`).
- **S2. One nonce and one partial signature per (round, item), ever.** A party never sends two different nonces, or two different partial signatures, for one (round identifier, item index). After a restart, an item whose nonce was sent before the restart can never be signed, because its secret nonce is gone. For such an item the party answers only `round_abort`. It never generates a new nonce for it.
- **S3. Resend saved bytes.** A message re-sent after a reconnect is the saved bytes, never a new signature. Public nonces are not resent after a restart (S2).
- **S4. A new attempt has a new host random value** and so a new identifier. *(Added after the signing engine build, 2026-11-12.)* The host's random value is not fresh randomness alone: it is a tagged hash of the randomness port's bytes, the node's **incarnation** (the runner's count of starts, saved before the node does anything else) and a **counter** that the host increments for every attempt it proposes in that incarnation. The engine builder found that a host restored from an old backup whose randomness repeated re-created a round identifier its members had already signed under. With the incarnation and the counter mixed in, two attempts never share a host random value even when the random source repeats.
- **S5. No contribution with a recovery-only key.** A party contributes only to a round whose participant list contains, exactly once, its **current** key for that lobby (`safety-rule.md` C7, "Fresh funding output"); otherwise it answers `round_abort` reason 12. A restored party never derives a key from before the restore, so a replayed proposal, which names the old key, always fails this check; no step tries to recognise the old key (`safety-rule.md` section 9, R4). This is what stops a host from replaying a proposal to a restored member to collect a second signed nonce under an old identifier (review 2, N1).
- **S6. One proposal per identifier.** Every case is keyed on the round identifier, never on the proposal's bytes. A proposal whose identifier the party has saved is the saved proposal, whatever its other fields say (check identifier, attempt, terms version, deadlines, bindings): the party answers as the saved round's state requires (`messages.md` 7.2) and generates nothing new. If its bytes differ from the saved ones and it is validly signed, it is kept as evidence that the host signed two proposals under one identifier (review 3, F10).

## 4. Messages

Carried as factory messages inside the Lightning connection. The encoding is in `messages.md` draft 2, section 7, which follows this draft.

| Message | From → to | Carries | Signed by |
|---|---|---|---|
| `round_propose` | Host → member | Purpose; the parameters of section 4.1; the **unsigned funding transaction**; the ordered participant list with the contribution key's binding signature per participant; tiers; deadlines; the host's random value | Host's long-term key |
| `round_nonces` | Member → host | For each of the member's items in this tier: its index, a public nonce, and a signature over (round identifier, tier, index, nonce) | Each entry by the member's contribution key |
| `round_all_nonces` | Host → member | For each of the member's items: every signer's public nonce with its signature | Carried signatures only |
| `round_partial_sigs` | Member → host | The tier; for each item, its index, the member's partial signature, and a digest of the exact nonce set the member used | Member's contribution key |
| `round_tier_result` | Host → member | The final signatures of a tier | Host's long-term key |
| `round_complete` | Host → member | Everything the member's safety analysis relies on that the tier results did not carry. For a tree-only creation round, nothing beyond closing the round | Host's long-term key |
| **`round_ack`** | Member → host | The round identifier and a digest of what the member now holds (its signed items). Sent after the member has verified and stored every tier result and `round_complete` | Member's contribution key |
| **`round_status_request`** | Member → host | The round identifier. Sent on every reconnect while the round is Unfinished, or Complete and not yet live | Unsigned |
| `round_abort` | Either way | A reason; the tier and items it concerns, if not the whole round (optional; Slice 1 aborts whole rounds only); evidence where fault can be shown | Sender |

- Parameters are sent, not transactions, except the funding transaction. A member builds the tree itself. The funding transaction is sent because the member cannot build it (it spends the host's coins) and must know its txid and inputs: the txid fixes the funding outpoint before anyone signs, and the inputs let the member see when the funding can never exist (`safety-rule.md` C4(d)).
- The nonce signature covers `TH("gazpacho/nonce", round_id || tier || index || public nonce)`. With indices unique in the round, two different signed nonces under one (round, index) are always equivocation, never an honest second tier (review 2, N7d).
- `round_ack` is the host's trigger to fund (`safety-rule.md` H1). Being signed, it lets the host show that each member held its signed path before the funding was signed.
- `round_status_request` is answered with the saved bytes of every `round_tier_result` sent to that member for the round, then `round_complete` if it was sent; or with `round_abort` and its reason if the round failed. The host keeps these bytes until the funding output is spent or the creation is dead (`safety-rule.md` H12).
- One item's nonce set for a 513-signer root is larger than one Lightning message once signatures are included. Every item's data is therefore splittable across messages (`messages.md` section 5).
- A second `round_all_nonces` for the same round and tier with different bytes is rejected and kept as evidence.
- The digest of a nonce set is a tagged hash over the nonces in signer order, each in its standard 66-byte form.

### 4.1 Proposal parameters

For two parties to build byte-identical trees, every input to the imported builder must match. The member rebuilds from four sources: the host's **outer terms**, the **frozen current values** (`terms.md`), the values **derived from the terms** by `terms.md` section 4.2, and the **proposal fields**. Constants of the import are listed so that nobody mistakes them for parameters. Anything not in this table that changes a transaction's bytes is a defect in this table. A proposal field whose value is fixed or derived here must equal that value, or the member refuses (reason 9).

| Setting | Import | Source | C8 rule (`safety-rule.md`) |
|---|---|---|---|
| Participant factory keys, in tree order, host first | Argument of `factory_init_from_pubkeys` [C: `src/factory.c:853-860`] | Proposal (`participants`) | Distinct; own key present once, current epoch, this lobby only |
| Layer step and states per layer | Arguments of `factory_init_from_pubkeys` [C: `src/factory.c:853-860`] | Proposal | Inside conditions. While every level is fixed they change no byte (build server, 2026-11-12: (144, 4) and (1, 2) give the same txids), so Slice 1 fixes them at **144 and 4** to keep one encoding per tree |
| Shape: arity per level | `factory_set_level_arity` [C: `src/factory.c:1164-1176`] with the list `interior ‖ leaf_kind` from the terms' shape entry for the member count (`terms.md` section 4.1), never empty (section 12). **The last entry is the leaf type**; 3 = pseudo-Spilman | Outer terms | As the terms give; inside conditions. After building, **every leaf is a pseudo-Spilman leaf with exactly one member** (`is_ps_leaf`, two signers), the member's own key on exactly one (`safety-rule.md` C8) |
| Fixed levels near the root | `factory_set_static_near_root` [C: `src/factory.c:1189`] | Proposal (`fixed_levels`), which must equal D (`terms.md` section 4.2) | All interior levels in 1.0.0 |
| Members per sub-factory, K | `factory_set_ps_subfactory_arity` [C: `src/factory.c:1059`] | Proposal | 1 in 1.0.0 |
| Placement | `factory_set_placement_mode` [C at `50f7fa13`: `src/factory.c:1313-1325`]; the default sorts by time zone [`:1002`, `:1060`] | **Fixed by this specification; not a proposal field** (`messages.md` has no placement record) | Sequential (`PLACEMENT_SEQUENTIAL`, value 0, `factory.h:60`), written by the engine |
| End height (`cltv_timeout`) | Field, no setter [C: `factory.h:358-359`]; used for every node timeout and the channel timeout leaf [C: `src/factory.c:1632-1644`, `:541-548`] | Proposal (`end_height`), checked against tip + lifetime + wind-down from the outer terms | INTERIM: not past; leaves exit time plus margin; not 0. **Design 2** (S2, 2026-12-08): the builder is given 0, and E (`messages.md` record 24's bounds) is only the lock time of the payouts and the distribution transaction (`safety-rule.md` C8 builder end height row) |
| Tree anchors | Field `use_tree_anchor` [C at `50f7fa13`: `factory.h:472`; `src/factory.c:581-635`]; 240 sat, or 0 at fee rate 0 [`:600`] | Proposal (`tree_anchors`), which must be 1 | **Always on in 1.0.0** (owner decision 6, pay-to-anchor outputs; review 3, F24). Hence interior widths of at most 15 (`terms.md` 4.1) |
| Tree fee rate | Field `tree_fee_rate`, sat/kvB, default 100 [C at `50f7fa13`: `factory.h:386`, `:837`]; each tree transaction pays it for its own exact signed size [`src/factory.c:588-608`]. The import has no fee estimator hook any more | The terms' `tree_feerate` (`terms.md` section 4.2); record 30 carries the rate and must equal it, and each transaction pays ⌈rate × its own signed size / 1000⌉, the one rule of `terms.md` 4.2 | At most the member's ceiling, a sanity bound by default the term's maximum; the rate at least the member's floor `max(100, min_tree_feerate)`, else reason 9 (`safety-rule.md` C8 tree fee rate row; fix round 1, revd2sa L3); the fee is the host's, from the funding (`terms.md` 4.4). Set explicitly, never left to the import's default (C1), although T1's rate equals that default |
| Spare-liquidity delay | `factory_set_l_stock_csv` [C: `src/factory.c:1054`; default `factory.h:50`] | Proposal | Inside conditions |
| Hash path on spare-liquidity outputs, and the hash per node | Fields `use_hashlock_poison` and the member's mirror via `factory_set_node_l_stock_hash` [C: `factory.h:387-398`; `src/factory.c:387-415`] | Proposal (`lstock_hashes`) | One hash per state; no node with index 512 or more carries a hash (section 12). **Slice 1: no hashes, `use_hashlock_poison` written as 0** (no penalties in Slice 1, section 15) |
| Funding txid, output index, amount and script | `factory_set_funding`, which refuses a script that is not a 34-byte P2TR; `factory_build_tree` refuses one that is not the root's aggregate [C at `50f7fa13`: `src/factory.c:1498-1518`, `:2415-2425`] | Proposal: outpoint, amount, script, and the funding transaction itself | Txid equals the funding transaction's; amount equals its output and the terms' funding rule R(root) (`terms.md` section 4.2); script equals its output, is exactly 34 bytes, and is the aggregate (C1) |
| Split of each leaf between channel and spare liquidity | Rule 0: half each [C: `src/factory.c:1299-1323`]. Rule 1 (every new design-2 tree, `terms.md` 4.2a): the import's capacity mode, `factory_set_member_capacities` with every capacity c and `factory_set_leaf_stock(S_min)`, sized bottom-up | Proposal (`spare_rule`, `messages.md` 7.2 record 52; absent: rule 0) | Rule 0: checked by rebuilding. Rule 1: exact amounts, checked by two rebuilds and on the bytes (`safety-rule.md` C8) |
| Channel amount per member | Follows from the funding amount, the fee, the anchors and the shape: equal shares per child, remainder to the last [C: `src/factory.c:1694-1720`, `:1759-1761`] | Outer terms (`channel_sat`) through `terms.md` section 4.2 | Every leaf's channel output at least `channel_sat`; the member's own at least its own minimum |
| Distribution transaction outputs and lock time | Arguments of `factory_build_distribution_tx_unsigned` [C at `50f7fa13`: `src/factory.c:5224-5289`]; TRUC, paying the tree rate for its size, at most 230 members [`factory.h:858-871`] | Proposal (`distribution`), rebuilt by the member | (S2, 2026-12-08; it said "lock time at least the end height ... not in Slice 1".) Design 2: required; lock time exactly E; each output to its member's payout script; the member's output at least its payout capacity (`safety-rule.md` C8 distribution row). INTERIM: refused |
| Transaction version, lock time and sequence of tree transactions | Fixed by the builder: **version 3 (TRUC)**, lock time 0, sequence from the node kind [C at `50f7fa13`: `factory.h:48`; `src/factory.c:217-230`, `:748-783`] | Import constant | Rebuilt; the import's own audit (`factory_check_tree_fees`) also checks the version, the anchor and each fee |

[MILESTONE-ONLY] MT-21, One member per leaf (K = 1). Here: K = 1 in the proposal (and every level fixed, the row above). Real 1.0: shared leaves (K > 1) with sales; K = 1 leaves keep only a minimum spare. Designed: `docs/full-scope/02-liquidity-sales.md` 4; `docs/full-scope/04-rotation-laddering.md` 10.

`messages.md` section 7.2 encodes these fields.

## 5. Tiers

A tier is a set of items that may be completed together. The engine releases a member's partial signatures for a tier only after the member holds and has verified the final signatures of the tier before it.

| Round | Tiers, in order |
|---|---|
| **Creation** | One tier: the tree transactions and, under design 2, every payout and the distribution transaction (`exit.md` 3.3). **Under design 2** (S2, 2026-12-08): a signer gives one nonce per item it signs, so one per payout; a member partially signs exactly the items whose spent output it is a signer of (the tree transactions it is a signer of, every payout on its payout path, and the distribution transaction), and refuses a proposal asking it to sign any other; its partial signatures for the payouts go in the same `round_partial_sigs` as the tree's; its exposure record (`safety-rule.md` C7) is written before that message, and the tree digest covers every payout (`messages.md` 7.12). The host releases its results, the aggregated payout signatures included, only after the channel engine reports commitment 0 stored for every channel (section 14.2; `messages.md` 7.6). Nothing is at stake until funding is buried, and the host funds last. Channel commitments are not items of this tier (section 14.2). An INTERIM proposal signs no payout and no distribution transaction (`safety-rule.md` 12 value 1) |
| **Cooperative close** | One tier, one item (the close, `close.md` 3), every participant a signer, after a pause check (`close.md` 6.1, 6.2). The channel is paused from the first partial signature until the funding output is spent and buried, or the close is Dead (`safety-rule.md` C13). No `round_ack`. A retry stays on the funding outpoint and pays each member that has a partial signature out exactly the same (`close.md` 6.5) |
| **Rotation by closing into a new factory** | 1. The whole new tree with its opening channel states. 2. The transaction that spends the old funding output into the new one. Needs every signer of the old root; if some members do not rotate, rotation falls back to paying across. The opening channel states fall under section 14.2 |
| **Leaf change** | Withdrawn (section 14.1) |
| **Layer update** | Not specified yet (sections 14.2 and 14.3). Draft 2's requirement stands for whoever specifies it: tiers run from the leaves upward, and for the last tier the host sends its own partial signature and every member's to all signers, so any member can complete the state transaction |

## 6. Steps within a tier

1. **Propose** (once per attempt). The host has sent each chosen member a signed `start` (`messages.md` 6.9), which both sides save and the host resends after a reconnect; it then sends `round_propose`. A member accepts a validly signed proposal whose check identifier is one it answered, unless it holds a saved `start` for that check that did not choose it (role 2). It does not need the `start` itself: the signed proposal carries everything, so a `start` lost across a reconnect costs nothing (review 3, F9).
2. **Check.** Each member verifies the host's signature and every binding, rebuilds the transactions, computes the round identifier, runs the safe-to-sign checks, and saves (rule S1). On failure it sends `round_abort` and stops.
3. **Nonces.** Each member generates a fresh secret nonce per item (section 8) and sends the public parts.
4. **Distribute.** When the host has every signer's nonces for the tier, it sends `round_all_nonces`.
5. **Verify and sign.** Each member checks every nonce's signature, confirms its own nonces are present and unchanged, runs the safe-to-sign checks again, then saves in one atomic write the exposure record (`safety-rule.md` C7) and the `round_partial_sigs` bytes, and only then sends them. After a reconnect while the result is missing, the member resends these saved bytes after `hello`, before `round_status_request` (rule S3; review 3, F26), so a host still collecting partial signatures gets them.
6. **Verify.** The host verifies each partial signature as it arrives.
7. **Result.** The host combines, verifies each final signature from the transaction's bytes, saves the result, and sends `round_tier_result`. **When the tier creates channel outputs** (design 2), it combines, verifies and saves the result as soon as every partial signature is verified, before the opening exchange starts, and sends `round_tier_result` only once every member's commitment 0 is stored (G2; `docs/notes/d2-open.md` 3.2, R4 to R6). Saving is not releasing.
8. **Accept.** Each member verifies the final signatures and saves them. The next tier begins, or `round_complete` ends the round. A member waits for the result at most the terms' step timeout after sending its partial signatures; then it is Unfinished (section 7). When the tier creates channel outputs, the first channel exchange happens between steps 6 and 7 (`safety-rule.md` 4.3): the member waits at most the step timeout after sending its partial signatures for the exchange to start, and at most the step timeout after its own commitment 0 is stored for the result; either expiry makes it Unfinished, and a late result is still accepted. An Unfinished member still takes part in the opening exchange for the channel of its accepted proposal until its unfinished deadline (section 7): a late exchange, like a late result, is accepted. (The host starts the exchange only after the slowest member's partial signatures, so a fast member's wait can end first; if it then refused to co-sign commitment 0, H9 would abort the opening for everyone.)
9. **Acknowledge (creation).** Each member verifies and stores `round_complete`, then sends `round_ack`. The ack is never refused for want of a place to follow the factory: that place is checked when the proposal is taken and again before the first partial signature (`safety-rule.md` C7's watch budget, reason 129), and at the ack the member drops an Abandoned factory of a lobby none of whose creations is in progress, leaving that lobby and telling the person (`watch_dropped`), if it needs the place. The host funds only when it holds every chosen member's ack (`safety-rule.md` H1). Each member then watches the funding txid to the burial depth until its funding deadline, and input 0 of the funding transaction, common to every attempt of the lobby, with its spender, until the lobby is resolved or it stops following it under `safety-rule.md` C7's watch budget (section 12.1; C4(d)).

## 7. States

State is kept **per round and per tier**. One tier's failure after an earlier tier released partial signatures does not erase what that earlier tier exposed.

**Member**

| State | Meaning | Leaves on |
|---|---|---|
| Idle | — | `round_propose` → Checking |
| Checking | Verifying and rebuilding | Checks pass and saved (S1) → Nonces sent (tier t). Checks fail → Aborted |
| Nonces sent (tier t) | Holds secret nonces for tier t | Valid `round_all_nonces` → Signed (tier t). Deadline, invalid data, `round_abort`, or restart → **Aborted if no partial signature was ever sent in this round; otherwise Unfinished** |
| Signed (tier t) | Partial signatures for tier t sent; exposure recorded | Valid tier result → Nonces sent (tier t+1), or Complete after the last tier. Step timeout, invalid result, `round_abort` → Unfinished |
| Complete | Holds every tier result and `round_complete` | Ack sent → Awaiting funding |
| Awaiting funding (creation) | Ack sent | Funding buried → Live (`safety-rule.md` C11: the whole tree and payouts held, the seat still open), else Funded, not live. Funding deadline → Abandoned. A funding input spent elsewhere and buried → Dead. The host's `round_abort` (it gave the attempt up: section 10) changes none of these: it is saved with the round, and the member's lobby takes the next check (`messages.md` 7.9) |
| Live | The factory is live (C11) | — |
| Aborted | No partial signature was ever sent | Secret nonces erased; the identifier and items stay refused |
| Unfinished | Partial signatures sent, result missing | Valid result (from `round_status_request` or a resend) → the state it completes. Unfinished deadline → for a creation round, **Abandoned** (there is nothing to exit); for other purposes, exit (section 10). A funding input spent elsewhere and buried → Dead |
| Abandoned (creation) | Funded too late or not at all, or the result never came, or (this wallet) the seat's epoch was replaced by a restore while the round was unresolved and running (`messages.md` 6.4 BD2; `round_ended` reason 12) | Records kept; no longer blocks the member (C10). Funding buried later → Live, only if the seat is still open, the member holds the whole signed tree and the C5 and C8 time checks pass again at that moment; otherwise Funded, not live. A funding input spent elsewhere and buried → Dead |
| Funded, not live (creation) | Its own funding is buried, but it is not live for this member (`safety-rule.md` section 2) | Terminal. Nothing is ever credited in it; it counts as Dead for the watch budget and C10, never for C7: its exposure record is kept, and every later proposal on its funding outpoint is refused, and every ack (reason 11; `safety-rule.md` C7); the person is told (`funded_not_live`). `journal.md` record `round_ended`, outcome funded-not-live |
| Dead | The round's outputs can never exist (C4(d)) | Records **kept but no longer consulted**: they block nothing and count for nothing. Nothing is removed from the journal (`journal.md` record `round_ended`, outcome dead) |

**Names.** "Abandoned" means one of three things: a funding deadline passed, an unfinished deadline passed, or the member's seat for the round's lobby belonged to a restore epoch that a restore from the words has replaced (BD2), so that nothing of the round can be signed or sent again; only an Active or Unfinished round is abandoned for that third cause, never a Complete one (its ack is out and the funding deadline still watches it). "Dead" always means a funding input was spent by another buried transaction; "Funded, not live" always means the round's own funding is buried but the member may not use it. No other document uses any of these words for another's case (review 3, F6).

**Aborted is reachable only while the member has sent no partial signature in the round.** After that, every failure leads to Unfinished, with the exposure recorded, because the host may hold signatures it can complete. A `round_abort` signed by the host, on the round's link, to a member in Signed, or to one that holds the last tier's result and has not yet had `round_complete`, makes the round Unfinished at once, as the table says and as the step timeout would later. It is never Aborted, no abort is sent back, and the lobby hears Retry once. This Unfinished is not saved, as the step timeout's is not: after a restart the round is Signed again and asks the host, whose saved answer for a failed attempt is its `round_abort` (H12); otherwise the step timeout makes it Unfinished. To a member in Unfinished, or in any later state, a `round_abort` changes nothing, apart from the acked case of `messages.md` 7.9. One not signed by the host, or on another link, changes nothing.

**A restart.** Secret nonces are gone. For every item whose nonce was sent and whose partial signature was not, the member sends `round_abort` for those items when asked again (S2). The round becomes Aborted if no partial signature was ever sent, else Unfinished. Saved partial-signature bytes are resent when asked.

**Host:** collecting nonces → collecting partial signatures → tier result → next tier → complete → collecting acks → funded; or failed, with a list of who did not answer or sent something invalid. A host that restarts mid-attempt starts a new attempt (`safety-rule.md` H13), on a new funding outpoint if any partial signature had been released (H11). **The one exception** (SL2-B9 spec pass, 2026-12-12; narrowed in fix round 1, 2026-12-13): after a restart that is not a restore, a design-2 creation attempt resumes if its tier result was saved before the opening exchange **and every member's commitment 0 is journaled fully signed**. It then releases. It resends no opening message and needs no nonce. In every other case the attempt has failed (`docs/notes/d2-open.md` 6, OF-5, OF-6). Before release it answers a status request with no result (OF-9).

A party takes part in at most one round in progress (`safety-rule.md` section 2) touching any given output. The host runs rounds one at a time per subtree.

## 8. One-time secrets

BIP 327 says a secret nonce must never be used to sign twice, since two signatures can reveal the signer's key, and that nonces must not be derived deterministically from the session's parameters [S].

**How a secret nonce is made.** The engine has its own nonce function. It calls `secp256k1_musig_nonce_gen` of the pinned secp256k1-zkp directly [S: `include/secp256k1_musig.h` at commit `6152622`] with:

| Argument | Value |
|---|---|
| `session_id32` | `TH("gazpacho/session-id", secret port bytes ‖ incarnation ‖ counter)`: 32 bytes from the core's **randomness port**, with the request tagged **secret** (a contract change, section 12.1), hashed with the node's incarnation and an in-memory counter (rule below; added after the signing engine build) |
| `seckey` | The secret factory key |
| `pubkey` | The factory key |
| `msg32` | The item's signature digest, which the member computed itself |
| `keyagg_cache` | The item's key-aggregation cache **with the item's tweak applied**: exactly the cache later passed to the partial-signing call. For a script-path item (the penalty, not in Slice 1) that is the untweaked cache. Either would satisfy the library; one is chosen so that two builds are comparable (review 3, G15) |
| `extra_input32` | `TH("gazpacho/nonce-extra", round_id || tier || index)`: the round identifier and item, hashed to the 32 bytes the function takes |

The library documents the message, the cache and the extra input as optional inputs that increase misuse resistance [S]. BIP 327 calls such inputs a defence in depth, to be "viewed as a last resort" [S]. They are used as that, not as the protection. The protection is the fresh `session_id32`. Because `session_id32` is fresh randomness, the nonce is not derived deterministically from the session's parameters.

**Rules.**

- **The randomness port, tagged secret.** In release builds a secret request reads the operating system's random source at the moment of the call. The bytes go only to the caller. They are never journaled, logged, put in an event, or produced by a generator whose state is saved or can be restored. Randomness that **is** saved (the restore epoch, `safety-rule.md` R2; the host's random values, check identifiers and lobby salts, which travel in messages) uses the ordinary, untagged request.
- **How `session_id32` is formed** *(added after the signing engine build, 2026-11-12; the engine builder's decision, now the rule)*. `session_id32 = TH("gazpacho/session-id", s ‖ incarnation ‖ counter)`, where `s` is 32 bytes from a secret-tagged request, `incarnation` is the node's saved count of starts (8 bytes, big-endian), and `counter` is an 8-byte big-endian count kept in memory only, starting at zero in each incarnation and incremented for every `session_id32` made. Neither the result nor `s` is saved. The incarnation and counter add no secrecy; they make sure that a repeating random source (a restored backup, a copied machine, a seeded simulator) still never gives two nonce calls the same `session_id32` within or across incarnations. The fresh secret bytes remain the protection.
- **Three digests local to one implementation** (added 2026-11-18, from `core/signing/signing.c` on `main`; not part of the shared protocol: no other party recomputes them, so they need a definition, not interoperability).
  - `host_random = TH("gazpacho/host-random", r ‖ u64(incarnation) ‖ u64(attempt_counter))`, where r is 32 bytes from the randomness port's ordinary request and the integers are big-endian. The counter is incremented after each use (`RULE:HOST_RANDOM_MIX`). Only `host_random` travels.
  - `all_nonces_digest = TH("gazpacho/allnonces", records)`, where `records` is the received `round_all_nonces` record stream (`messages.md` 4.2): every byte after the 38-byte envelope header, as received, so it would include a record 240 if one were present (this kind carries none, `messages.md` 7.4). It is used only to tell the same bytes from a different copy (7.4). Never sent or signed.
  - The refused-identifier filter: h = `TH("gazpacho/known-filter", round_id)`. For k = 0 to 9, position k is the 24-bit little-endian value of h[3k..3k+2], reduced mod 2^20. The filter holds 2^20 bits. An identifier is refused if it is in the exact list of the newest 256 refused identifiers, or if all ten of its positions are set. So the filter can answer a false "seen" (a fresh identifier refused), never a false "unseen". When a saved proposal is replayed after a restart, only the exact list is used; a filter hit alone never drops a saved round (`RULE:REPLAY_EXACT`, `core/signing/signing.c`).
- **Seeded only in the simulator.** The core is handed its randomness so that a factory can be simulated from a seed (`DESIGN.md` section 4). The seeded source exists only in simulator builds and cannot be linked into a release build.
- **Not used from the import:** `musig_generate_nonce` and the import's nonce pool. Both read `/dev/urandom` themselves, so they cannot take the port's randomness and fail where there is no such file, including a native Windows build; and `musig_generate_nonce` passes no message and no extra input [C: `src/musig.c:9-15`, `:171-209`, `:463-480`]. No imported file needs editing for this: the import itself calls `secp256k1_musig_nonce_gen` with a message [C: `src/musig.c:75-77`] and with an extra input [C: `:198-201`].
- **Memory only.** A secret nonce lives in memory only, and is erased as soon as it has signed or the round ends for any reason. The library itself zeroes a secret nonce when it signs and aborts if handed an all-zero one [S: `secp256k1_musig_partial_sign`, same header].
- **No recreation.** Rebuilding a node from its journal never recreates a secret nonce. Any item found with a nonce sent and no partial signature can never be signed: the member answers it only with `round_abort` (rule S2, section 7).
- **The complete set first.** A partial signature is produced only after the complete nonce set for that item has been received and checked. This is stricter than the standard, which needs only the combined nonce; the individual nonces are needed to verify partial signatures.
- **Copies of a running program,** such as a machine snapshot, can repeat a secret nonce. Nothing in software prevents this; it is listed among the limits.

## 9. Who broke the round

BIP 327 lets honest parties identify a signer who sent a bad partial signature under three conditions: contributions are not tampered with, the nonces are combined honestly, and every partial signature is verified. It warns that whoever combines could otherwise blame an honest signer, and it does not address convincing a third party [S]. The scheme here is our extension.

**What can be shown, and to whom**

| Fault | Evidence | Convinces a third party? |
|---|---|---|
| A member sent a bad partial signature | The host-signed proposal and the **round identifier's preimage**, from which the verifier gets the item's signature digest, tweak or leaf, and signer keys; every signer's signed nonce for the item; the member's signed partial-signature message. The verifier recomputes the session and runs the standard check | Yes |
| The host altered someone's nonce | It lacks the owner's signature and is rejected at step 5 | Not needed |
| A party signed two different nonces for one (round, item) | Both signed nonces. Never honest under rules S1 and S2 | Yes, against that party's contribution key |
| A member names a nonce set that never existed | An unopened digest. That the member *cannot* open it is shown only by a challenge with a deadline that goes unanswered | **No.** It is the host's claim, unless the member answers the challenge |
| The host says a good partial signature is bad | Verification against the set the member named succeeds | Yes, the claim is disproved |
| The host sent wrong final signatures | The host's signature on the result | Yes |
| The host's proposal fails a check anyone can evaluate: a duplicate key, a malformed value, a timeout already past at a stated height, a funding script that is not the aggregate | The host's signature on the proposal | Yes |
| The host's proposal fails a member's private limits (C8) | — | **No.** A third party cannot see the member's conditions; such a refusal is the member's choice, not the host's fault |
| The host sent a malformed or inconsistent nonce set | `round_all_nonces` is not signed as a whole | No. The member can only refuse |
| Someone did not answer, answered late, or sent something malformed | Nothing that a third party can check | No |
| Two parties built different transactions and so signed different identifiers | A disagreement, shown only by rebuilding the tree from the signed proposal | Only with that work |

**Limits, stated plainly**

- **A host that also holds a member seat can break a round and put the blame on that seat.** It gives one member a different nonce from its own seat; the evidence then points at a throwaway identity. The scheme catches a host only when it equivocates under its own key.
- **A host can assert that any member was silent** and leave it out. Apps that keep a history of who stalled record that as the host's claim, not as fact.
- **A valid partial signature does not prove who made it.** The standard says partial signatures are not signatures. Evidence always rests on the signed contribution.
- **Member identities are new per lobby by default,** so proof against a member matters only inside that lobby. Proof against the host's long-term key is the valuable kind.
- **Publishing evidence reveals** the participant keys of the item, hence who is in that factory or branch.
- Checking evidence is a program, not something read by eye.

**After a fault:** the faulty or silent signers are removed together and the host starts a new attempt with a new round identifier, on a new funding outpoint if any partial signature had been released (section 11).

## 10. Never left half-finished

Someone always completes first. The aim is that whoever does gains nothing by withholding.

- **Creation.** The host funds only after every chosen member has sent `round_ack` (`safety-rule.md` H1). A member treats the factory as live only when the funding is buried (C11). A member that withholds its ack costs the attempt, like a silent member: the host must start again without it, on a new funding outpoint. A host that never funds costs the member nothing: the creation becomes Abandoned at the funding deadline, and Dead once a funding input is spent elsewhere.
- **Cooperative close and rotation.** One tier spends the funding output; the channel stays paused until that output is spent or the round is resolved. For the close (`close.md` 6.4, 8): the host broadcasts as soon as it holds the final signature and sends the result to every member; a member holding the result broadcasts the close itself, so a held close cannot be withheld; a missing result leaves the member Unfinished and paused, which under design 2 is an offer, not a forced exit (`close.md` 7.1).
- **Layer update.** Not specified yet (section 14). The requirement that every signer can complete the last tier stands.
- **Unfinished.** A member that has sent partial signatures and lacks the result stays paused on every affected channel. It sends `round_status_request` on every reconnect. If the round is not resolved within the unfinished deadline set in its conditions, it exits; an Unfinished creation round becomes Abandoned instead, since nothing is owed before funding is buried. It never assumes the old state is the only one. A host that withholds a result, or that lost its own secret nonce and so can never complete, leaves the member no remedy but that exit (`safety-rule.md` section 11). **Except the cooperative close** (`close.md` 7.1, 8; draft 3, review A-L4): an Unfinished close under design 2 is an offer, not a reason to exit; the member stays paused (refusing payments) while any of its partial signatures is out; past the unfinished deadline `round_unfinished` offers leaving now or waiting (`exit.md` 6.1) rather than forcing an exit, and the member leaves alone only on the person's choice or a payment date; in the Slice 1.5 form nothing is owed and it leaves only if the person asks.

## 11. Time, attempts and size

- **A time budget, not a count.** With many signers, a fixed number of attempts does not converge: if each of 512 members fails an attempt one time in a hundred, about one attempt in 170 succeeds. The host sets a total time for the round (the terms' signing budget); attempts repeat within it, each preceded by a ready check a few seconds earlier, each without those who failed the last.
- **Frozen values across attempts.** Every attempt within one round's time budget uses the same frozen terms (owner decision 1; `safety-rule.md` C8a). Only the participant set, the funding outpoint and the host's random value may change between attempts.
- **A new funding outpoint after any release.** An attempt that follows one in which any partial signature was released uses a new funding transaction whose input 0 is the previous one's input 0 (`safety-rule.md` H11). An attempt archived under the watch budget (a closed seat's, `safety-rule.md` C7) is not counted for input 0, but another output of its funding transaction is not used for a later attempt (H11). Members refuse a different tree on an outpoint they hold an exposure record for (C7), and they are right to: the members who dropped out are part of the adversary, so the earlier tree may be complete in the host's hands. An attempt that failed in the nonce step may reuse the outpoint: no exposure record exists yet.
- **Nonces at the ready check** would leave one exchange that everyone must complete in place of two. As written it is **incompatible with this specification**: at the ready check there is no proposal, hence no round identifier and no item digests, so the nonces cannot be bound to a round, rule S1 has nothing to save, and the library's misuse-resistance inputs are unavailable. BIP 327 allows early nonces with more care and says they are not compatible with the defence-in-depth inputs [S]. It would need its own pre-round identifier fixed by the ready check, with its own refusal record. It stays off.
- **Deadlines run on each party's own clock.** Someone who can delay messages can push chosen members out of an attempt. That costs them a seat, not money.
- **Size at 512 members** (shape 15, 15, pseudo-Spilman leaves): a member signs roughly 17 to 20 items and uploads a few kilobytes; it downloads on the order of 130 kilobytes per attempt; the host sends on the order of 70 megabytes per attempt and makes about ten thousand verifications. These are estimates. Until the import's defects in section 12 are fixed, a factory is limited to about 128 members.
- **A lighter variant, for later review:** members receive only the combined nonce, a root over all signed nonces signed by the host, and proof that their own nonce is included.

## 12. Guards around the imported code

The engine must do these itself, because the imported functions do not:

| Hazard in the imported code | The engine's guard |
|---|---|
| Setting a signer's nonce twice counts twice, so "all collected" can be true with a slot empty [C: `src/musig.c:307-321`] | Track slots; a repeated `round_nonces` is an error before any call |
| **Setting a partial signature twice counts twice as well**, in the node and the distribution sessions [C: `src/factory.c:2066-2076`, `:4606-4612`] | Same slot tracking for partial signatures |
| Bad input to the signature library can stop the whole program. A failed argument check calls the library's illegal callback, whose default "writes the message to stderr and calls abort" [S: `include/secp256k1.h` at the pinned commit]. Whether an unset session structure fails such a check is expected, not tested | Parse and reject every nonce and signature from the network before it reaches a session function; never pass an unset slot |
| Duplicate participant keys are accepted [C: `src/musig.c:17-36`] | Refuse them |
| A routine exists for a hash type that lets inputs be added [C: `src/tapscript.c:663-680`] | No item may use it |
| The penalty is signed on a script path under the untweaked group key [C: `musig.h:186-195`; `src/musig.c:374-406`] | The signing mode is part of the item and of the round identifier |
| Partial signatures are never verified [C: `src/factory.c:2066-2076`, `:3139-3158`] | `musig_verify_partial_sig` on each as it arrives |
| `factory_session_complete_node` does not verify the final signature [C: `src/factory.c:3139-3158`] | A standard signature check on each signed transaction, from its bytes (section 13, last row) |
| The default placement sorts by time zone over profiles that are all zero, so the order is whatever the C library's sort does [C at `50f7fa13`: `src/factory.c:1002`, `:1060` the default; `:26-43` `cmp_timezone_cluster`; `:65-81` `apply_placement`]. A setter exists since `50f7fa13` | Call `factory_set_placement_mode(PLACEMENT_SEQUENTIAL)` after initialising and before building, and check its result |
| **The layer counter is written out of bounds inside initialisation** from 257 members: `factory_init_from_pubkeys` computes the layer count for a two-way tree and `dw_counter_init` writes `layers[i]` for every i with no bound, into an array of 8 [C: `src/factory.c:880-884`; `src/dw_state.c:36-46`; `dw_state.h:38-41`]. Draft 2's guard ("set the shape immediately after initialising") only overwrites the damage afterwards | No factory of more than 256 members. **Fixed upstream at `50f7fa13`**: `dw_counter_init` refuses more than 8 layers and leaves the counter unchanged [C: `src/dw_state.c:36-40`]; the 256-member limit stays until a larger tree is specified |
| The member's copy ignores the host's spare-liquidity hash for a node index of 512 or more: the check uses the compile-time `FACTORY_MAX_NODES`, not the grown array [C: `src/factory.c:391-397`]. The member then builds a different script from the host's, so the trees diverge. Reported in review 1 (F11); still in the import | Refuse a tree in which a node that carries a hash has index 512 or more (`safety-rule.md` C8). With one member per leaf that is about 128 members [R, from the node bound at `src/factory.c:1917`]. The cap applies only when the optional hashlock penalty is on (SuperScalar's reply, 2026-11-12); a tree with no hashes is not limited by this row. Being fixed upstream in their pull request 486 |
| Re-initialising a node session does not free a live large session first [C: `src/factory.c:3109-3116`; contrast `:2036`] | A fresh tree object per attempt. Each attempt has a new funding outpoint or participant set anyway, hence new transactions |
| `factory_compute_ewt_for_shape` with a level wider than 16 writes past a 16-entry stack array (`split_clients_for_arity` into `parts[]`) [C at `50f7fa13`: `src/factory.c:1184-1190`, `:5833-5834`]: unlike the build, it does not go through `factory_set_level_arity`'s bound (review B of the re-import, L1) | Never call it with a width above 16. Only `tests/scale/tree_shapes.c` calls it, and refuses such widths |
| `factory_set_level_arity` with an empty list read `arities[-1]` [C: `src/factory.c:1176`]. **Fixed at `50f7fa13`**: it refuses an empty or too long list, or a width outside 1 to 16, and returns 0 [C: `src/factory.c:1413-1427`] | Never call it with an empty list; check its result |
| A fee estimator, if set, overrode the fee per transaction and decided whether the distribution transaction had an anchor [C: `src/factory.c:1900-1903`; `src/fee.c:90-97`]. **Gone at `50f7fa13`**: the tree has one rate, `tree_fee_rate`, and no estimator | Set `tree_fee_rate` from the terms |
| The level-arity list's last entry sets the leaf type, and a node at most as wide as its level became one multi-member leaf [C: `src/factory.c:1175-1176`, `:948-955`] (review 3, F1). **At `50f7fa13`** such a node keeps splitting to leaves of the last entry's kind [C: `src/factory.c:1132-1142`] | Write `interior ‖ 3` only; after `factory_build_tree`, check every leaf's `is_ps_leaf` and signer count, and refuse otherwise (kept) |
| `factory_set_funding` returned nothing and silently ignored a script longer than its 34-byte buffer [C: `src/factory.c:1219-1222`]. **At `50f7fa13`** it refuses any script but a 34-byte P2TR, and `factory_build_tree` refuses one that is not the root's key [C: `src/factory.c:1498-1518`, `:2415-2425`] | Check the script is exactly 34 bytes before the call (review 3, F27), and check the call's result |
| `factory_set_node_l_stock_hash` drops an index at or above the **current** `max_nodes` [C: `src/factory.c:411`], and `factory_build_tree` grows the arrays and zeroes the new tail only later [C: `:1919-1936`]. So even after the upstream fix of the 512 check, mirror hashes for high indexes set in section 13's order would be lost | Slice 1 sets no hashes. When the 512 fix lands, set the mirror hashes after the arrays have grown, or ask SuperScalar to grow them first (review 3, F18) |

### 12.1 Requirements on the core contract

Not code changes made by this specification: requirements that `core/gazpacho/include/gazpacho/ports.h`, `action.h` and `event.h` must meet before the signing engine and the creation checks are written. The first four are met by the core contract for Slice 1 (pull request 21, `core-contract-slice1`); the fifth is a duty of the program, not of the core. The last four come from the program skeleton's findings and are met by contract v2 (`docs/notes/contract-v2.md`), in the pull requests named.

| Requirement | Why | Where it is met |
|---|---|---|
| **A secret tag on the randomness port**: a request marked secret, whose bytes are never journaled, logged or put in an event, and come from a seeded source only in simulator builds (section 8) | `session_id32`, and nothing else in Slice 1 | `GZ_RANDOM_SECRET` and `GZ_RANDOM_ORDINARY` (`ports.h`); the simulator refuses secret draws shorter than 16 bytes and checks that no 8 contiguous secret bytes leave in an action (`sim.h`, "secrets never leave") (review 3, F15) |
| **Watch a txid**: report the confirmations of a given transaction, up to a requested depth, and its disappearance in a reorganisation | C11: the member watches the funding txid to the burial depth | `GZ_ACTION_WATCH_TX` (`action.h`), answered by `GZ_CHAIN_TX_CONFIRMED` and `GZ_CHAIN_TX_UNCONFIRMED` (`event.h`); txids in the byte order the chain hashes them (review 3, F8) |
| **Watch an outpoint**: report when a given outpoint is spent, with the spending txid and its confirmations | C4(d) and Dead: the member watches input 0 of the lobby's funding transactions, the same outpoint in every attempt (`safety-rule.md` H11), and optionally input 1; it does not know their scripts (the funding transaction is sent without its previous outputs) | `GZ_ACTION_WATCH_OUTPOINT`, answered by `GZ_CHAIN_OUTPOINT_SPENT`, 0 confirmations meaning not final (`action.h`). The Esplora-style chain view can answer both (`docs/CHAIN-SERVERS.md`) |
| **A restore marker at start**: the program tells the node, before any other event, that this start follows a restore; the node answers with its first save batch (`key_epoch`, `restored`, `guard`) through the runner, as sequence 1 of the new incarnation | `safety-rule.md` R2; `journal.md` section 8 (review 3, F22: no batch is ever written outside the runner) | `restored` in `gz_storage_reader_t` (`ports.h`, the restore marker); the restore epoch is mixed with the incarnation (R2) |
| **The guard's storage duty**: a batch holding a `guard` record is confirmed only after the guard file is replaced and synced as well (`journal.md` section 8.3) | `safety-rule.md` R6 | A duty of the program around the runner, like the journal's; nothing in the runner changes |
| **The key before the handshake**: a connection with a fresh key index is made only after the batch holding that `key_index` (and its `guard`) is confirmed (section 2) | Section 2, review 3 F12: no key is shown to anyone before its index is saved | `GZ_ACTION_CONNECT`, outward, so the runner holds it behind the save (`docs/notes/contract-v2.md` section 3; pull request P4) |
| **Messages carry kind and scope**: a round message is sent and received as (`kind`, `scope`, `records`), so the engine never builds or parses the envelope header | `messages.md` sections 4 and 5: the signature covers kind and scope; the transport splits and reassembles | `SEND` and `GZ_EVENT_MESSAGE_RECEIVED` (contract v2 section 7; P4) |
| **A peer named by its keys**: resends after a restart are addressed to the link (our key, its key), which a restart does not change | Rule S3 and `messages.md` 6: the member resends `round_partial_sigs` after reconnecting | `gz_link_t` (contract v2 section 2; P4); resends at `GZ_EVENT_PEER_CONNECTED` (node rule 6) |
| **An incarnation that a restore of the journal alone cannot rewind**: the restore epoch and nonce inputs mix in the incarnation. A snapshot of the whole data folder or machine rolls it back too and is not defended (storage 6.4); there only the epoch's random draw protects | Section 8; `safety-rule.md` R2 | The start counter `starts.gzs` (contract v2 section 8): a stand-in in P3, sealed in P9; a duty of storage |

## 13. Use of the imported code

| Step | Function in `core/superscalar` |
|---|---|
| Build the tree | At `50f7fa13`: `factory_init_from_pubkeys` [C: `src/factory.c:1024`], then at once, in one fixed order on every party: `factory_set_level_arity` [`:1413`] with `interior ‖ 3` (never `factory_set_arity` in 1.0.0), `factory_set_static_near_root` [`:1451`] with D, `factory_set_ps_subfactory_arity` [`:1245`] with 1, `factory_set_l_stock_csv` [`:1240`], `factory_set_placement_mode` [`:1313`] with 0; write the fields `use_tree_anchor` (1), `use_hashlock_poison` (0 in Slice 1), `tree_fee_rate` (the terms' rate), `build_quiet` (1: no printing; changes no byte), `cltv_timeout`; set the member's mirror hashes with `factory_set_node_l_stock_hash` [`:490`] (none in Slice 1); `factory_set_funding` [`:1498`] with the 34-byte script; `factory_build_tree` [`:2323`], which recomputes the layer counter from scratch [`:2382`]; `factory_check_tree_fees` [`:2578`]; then check every leaf (section 12). Every setter's result is checked; any 0 is a refusal. This order was run on the build server on 2026-11-16 for T1 at 3 to 16 members (`terms.md` section 4.2) |
| Build the distribution transaction, if signed | `factory_build_distribution_tx_unsigned` [`:4516`] |
| Start signing an item | Tree node: `factory_session_init_node` [`:3109`]. Distribution: `factory_session_init_dist` [`:4577`]. Penalty (script path): `factory_session_init_node_poison` [`factory.h:942`]. One input of a multi-input node (K > 1, not in 1.0.0): `factory_session_init_node_input` [`factory.h:893`] |
| Generate a nonce | **The engine's own function** calling `secp256k1_musig_nonce_gen` (section 8). Not `musig_generate_nonce` |
| Record a signer's nonce | `factory_session_set_nonce` [`:2043`], or the `_dist`, `_poison`, `_input` variant; then the matching `finalize` |
| Produce a partial signature | `musig_create_partial_sig` [`src/musig.c:408`] |
| Verify a partial signature | `musig_verify_partial_sig` [`src/musig.c:423`] |
| Record and combine | `factory_session_set_partial_sig` [`:2066`], `factory_session_complete_node` [`:3139`], or the matching variant |
| Verify the result | A standard signature check on each signed transaction, from its bytes |

The imported code keeps one signing session per tree node **for each kind of signature**: each node has a main session and a second, independent penalty session, and the factory has one distribution session [C: `factory.h:173-175`, `:186-196`, `:482-484`]. So two rounds of one kind on one node cannot share one tree object. Section 7's rule of one round per subtree matches that.

## 13a. The solo tree in the creation round (2026-12-17)

Built on tentative owner decisions (2026-12-07). For a proposal with record 54 = 1 (`terms.md` 4.2b).

**Items and tier.** One creation tier (5) holds, in this order: the tree transactions top-down in member order, the distribution transaction, then for each tree transaction top-down its payouts in output order (a tree payout for an output into a node, a channel payout for a channel output). Items: 10 at T1-4, 63 at 23 members ([4, 3]), 170 at 64 ([4, 4, 3]); a member signs those of its own path (5 at T1-4, 9 at 64), and the host every one (`tools/spec-vectors.py` SOLO-P). The channel's first exchange happens inside the round as today (section 6 step 6, `channel.md` 8), on the outpoint of `channel.md` CN-1a. Shared slots, later, add one item per stock and its payouts after their node's channel payouts (`SOLO-TREE.md` 3, reservations 13 and 15).

**Gazpacho's builder builds the tree;** the import cannot (it always ends a one-member subtree with a leaf pair). **The import's prefix build is the second build** (E1, job soloe1: 96 configurations, 2,556 tree transactions and 288 distributions identical):

| Step | What the member does |
|---|---|
| 1. Configure | As section 13's first row, in the same fixed order, with `interior ‖ 3`, D, sub-factory arity 1, `l_stock_csv` 144 (record 32), placement 0, anchors on, the terms' rate, `build_quiet` 1, and **end height 0** (no timeout leaf) |
| 2. Capacity mode | `factory_set_member_capacities` with every member's c′ = c − 546 − fee(1) − fee(2) − 480 (99,197 at T1), `factory_set_leaf_stock(546)`; the funding at `factory_capacity_funding_amount`, which MUST equal R_S(root) (`terms.md` 4.2b); `factory_set_funding` with the proposal's script |
| 3. Build | `factory_build_tree`, then `factory_check_tree_fees` |
| 4. Cut | Drop every leaf kickoff and leaf state, asserting first: each dropped node is a two-signer leaf kickoff under a kept fixed node, or a pseudo-Spilman leaf state under such a kickoff; exactly n leaf kickoffs are dropped and the kept count equals the solo tree's; each dropped kickoff spends exactly the solo tree's channel output at that position (member, script, amount). Any failed assertion refuses (reason 9) |
| 5. Patch and compare | For each kept node top-down: check the import's own unpatched link, re-point its outpoint to the patched parent, set nSequence 1, then compare bytes, txid and BIP 341 digest with Gazpacho's build (`gz_tree_import_compare`) |
| 6. Distribution | The import's capacity branch (`factory_compute_distribution_outputs_balanced`, no client amounts) with the payout scripts and lock time E, compared byte for byte with Gazpacho's (the wrapper `gz_tree_import_distribution` takes capacity mode for this tree) |

**What the prefix build cannot see** (E1 3): what step 5 makes equal (nSequence and outpoints, covered by C8's own rule); the shared MuSig2 KeyAgg convention (host first, unsorted; covered by BIP 327's vectors and regtest spends); the sizing rule itself and the terms' c (covered by `terms.md` 4.2b step 4); commitments and payouts other than the distribution (no second build yet, #508's oracle). **The receipt floor** (`terms.md` 4.2b) guarantees that step 3 never fails on the import's minimum for terms the member joined under.

## 14. Not specified yet

These sections replace draft 2 text that review 2 found wrong or incomplete. Nobody should build from the old text. Section 14.2 is now specified elsewhere (SL2-B9 spec pass, 2026-12-12); it stays here so that its number holds.

### 14.1 The leaf change (to be specified with the sales of the receiving-room phase of 1.0)

[MILESTONE-ONLY] MT-20, No liquidity sales; receiving room fixed for the factory's life. Here: the withdrawn leaf-change tier; no sale round exists. Real 1.0: liquidity sales in K > 1 leaves: chained pseudo-Spilman steps, no host-alone path on any stock output (C-1), one successor txid per stock output (C-15). Designed: `docs/full-scope/02-liquidity-sales.md` 4.

Draft 2's tier "Leaf change" (channel states on the new output, then the new leaf transaction) is withdrawn. It described the imported K = 1 leaf advance, which only moves the channel and makes it smaller by the fee [C: `src/factory.c:2769-2782`]. Owner decision 5 instead has every sale (the receiving-room phase of 1.0) spend only the spare liquidity into a new channel and the remaining stock, with existing channels never moving. The tiers for that operation, and its own hazards (the second-spend guard on the shared stock; the stale-chain penalty firing on honest exits), are to be specified with sales. `safety-rule.md` section 4.2 lists the requirements.

### 14.2 Channel commitments inside rounds

**Specified** (SL2-B9 spec pass, 2026-12-12). This section was titled "to be specified with the channel engine, before Slice 2". The text below states the requirement. Its specification is `channel.md` 8, `messages.md` 14.2, `safety-rule.md` 4.3 and `docs/notes/d2-open.md` 3, 5 and 6. Those texts give the opening's messages and order, the failure rule for a host with several channels, and the kill points of both roles.

Draft 2 put "the first channel states" in the creation tier and "channel states on the new output" in later tiers, and section 8 applied the round's nonce rules to everything the engine signs. That conflicts with the standard taproot channel format, which the project has chosen: the holder of a commitment completes its own signature at broadcast with a verification nonce that must be reproducible weeks later, and the format recommends deriving it from a per-channel shachain (`docs/research/channel-groundwork.md`, Part 1.1). The requirement: channel commitments are signed by the channel engine under the channel format's own nonce rules, outside sections 3 and 8; the round engine releases a tier that creates a channel output only after the channel engine reports the commitment stored for it; "holds" a commitment means holds the peer's verified partial signature and can complete its own; and the first channel exchange takes place inside the creation round, before the host releases the creation tier's results (`safety-rule.md` 4.3).

### 14.3 The layer-update identifier (to be specified with layer updates)

Draft 2's identifier hashes every item's signature digest. In a layer update the first tier would hold every member's new channel states, so member A would need the digests of member B's commitments. A cannot compute them (it lacks B's per-commitment points, HTLCs and balance), and if the host supplied them every member would learn every other member's balance. The requirement: tree items, which everyone can rebuild, are bound into the identifier directly; each member's private items are bound by a per-member digest that only that member and the host check, or are kept out of the round altogether (14.2). No member learns another member's channel state through a round.

## 15. Slice 1 profile

Slice 1 (`docs/SLICES.md`) runs one purpose, **creation**, in a **"creation, tree only"** profile, as review 2, section 5, recommends.

| Part | In Slice 1 |
|---|---|
| Sections 1 to 3 | Yes. Item kinds: tree nodes, and the distribution transaction only if the owner decides it is signed |
| Section 4 messages | `round_propose` (with the funding transaction and section 4.1's parameters), `round_nonces`, `round_all_nonces`, `round_partial_sigs`, `round_tier_result`, `round_complete`, `round_ack`, `round_status_request`, `round_abort` without evidence and without tier or items (whole rounds only). `messages.md` adds an unsigned `factory_funded` hint the member never relies on |
| Section 5 | Creation only, one tier, tree transactions only. No channel states, no payouts other than the distribution transaction if decided, no penalties |
| Sections 6 and 7 | Yes, steps 1 to 9. Member states: Idle, Checking, Nonces sent, Signed, Complete, Awaiting funding, Live, Aborted, Unfinished, Abandoned, Dead. With one tier, "per tier" and "per round" coincide; the encoding still carries the tier |
| Section 8 | Yes, in full, including the randomness port's secret tag and the seeded source in simulator builds only |
| Section 9 | Only as far as naming who failed, to remove them. Evidence is not encoded in Slice 1 |
| Section 10 | Creation and Unfinished |
| Section 11 | Time budget, frozen values, new funding outpoint after a release. Nonces at the ready check: off |
| Sections 12 and 13 | Yes, including section 12.1's contract requirements. Factory size limited to about 128 members by section 12 when the hashlock penalty is on; Slice 1 sets no hashes and needs four participants |
| Section 16 tests | 1 to 5, 4b, 7, 9 to 15 for creation |

**Slice 1 values** (each **proposed, owner to confirm**; the reasons are in `safety-rule.md` section 12):

1. **No distribution transaction**: the creation round signs tree transactions only.
2. **The host recovers its signet coins through a short factory life and the existing host timeout**: it publishes the root kickoff and sweeps the root's outputs through their timeout leaves after the end height less 5 blocks. No close round in Slice 1.
3. **Burial depth 3 blocks** on signet, on both chain servers.
4. **Funding deadline 36 blocks** after the member's ack; **unfinished deadline one signing budget** after its partial signatures.

## 16. How it is tested

1. Honest rounds of every specified purpose, at several sizes.
2. Each message dropped, delayed, duplicated and reordered, at each step.
3. A crash and restart of each party at each step, including a replayed proposal after the restart. No secret nonce may survive; no party may send two different nonces or partial signatures for one (round, item).
4. A restore from an old backup, with randomness that repeats: a signing secret must not repeat.
   - **4b.** A restore from a backup older than an unfinished creation round, then a replayed proposal and a second tree on the same outpoint: both refused, and the member signs no second nonce under the old identifier (review 2, N1).
5. Each fault in section 9: the right party is named, the evidence verifies, and an honest party cannot be framed, including by the restart, by the unopened digest, and by a second tier with the same item numbers.
6. A host that withholds each result in turn: the member loses nothing, stays paused, asks on reconnect, and exits after its deadline.
7. Two overlapping rounds on one subtree: the second is refused.
8. Removal of each rule in turn, each of which must make a specific test fail.
9. Fuzzing of every message decoder, and of the evidence checker.
10. A failure in the partial-signature step followed by a retry: on the old funding outpoint it is refused; on a new one it succeeds. A failure in the nonce step followed by a retry on the same outpoint succeeds.
11. A member that does not ack: the host does not fund; a new attempt without that member succeeds.
12. Two parties build the tree from the same proposal with every row of section 4.1 varied in turn: the transactions are byte-identical when the inputs agree and differ when one row differs. For the terms of `terms.md` T1 at every member count from 3 to 16, the built tree has exactly the leaves of `terms.md` section 4.2: each a pseudo-Spilman leaf with one member, every interior node fixed, every channel at least `channel_sat`; and the shape {4: width 4} of draft 1 is refused. Rows that change no byte (layer step and states under fixed levels; fixed levels above D) are fixed by this specification, so the test checks they are refused when they differ.
13. A second proposal with a saved round identifier but other bytes (another check identifier, attempt, deadline or binding): treated as the saved proposal; no second nonce; kept as evidence (S6).
14. A member that reconnects while the host still collects partial signatures resends them after `hello`, and the round completes (F26). A member that lost `start` across a reconnect still takes part on the signed proposal (F9).
15. A restored member receives a replayed proposal and a second tree on its old outpoint: reason 12 for both, nothing signed, no old key derived.

## 17. Open points

1. **Expert review** of sections 2, 3, 8 and 9 by someone who knows MuSig2.
2. Whether signing protocol messages, group-signature items and later single-signer spends with related keys is provably safe. Separate per-lobby contribution keys are used because no proof was found; the factory key still signs single-signer spends of outputs the import pays to it (section 2). Request to SuperScalar: payout destinations other than the factory key.
3. Closed: `messages.md` draft 2 encodes every message of this draft, including the tier and items of `round_abort`, reason 12 as "the proposal lacks my current key for this lobby", and section 4.1's table.
4. Whether the host with a seat of its own can be denied its escape from blame, for example by requiring seats to be backed by something scarce.
5. Whether nonces at the ready check (with a pre-round identifier) and the lighter variant in section 11 are worth their risks.
6. The size and timing figures are estimates and need measuring.
7. **Who signs first in two-party tiers** (review 2, N14). The host could send its own partial signature with `round_all_nonces`, so that the member always completes first and the host, which is online, carries the Unfinished state instead. BIP 327 does not forbid it. An owner decision for the channel and close rounds.
8. **A deterministic nonce for the host as the last signer** (review 2, L8). BIP 327 allows a deterministic nonce for a signer that sends its nonce after receiving all others (as quoted in review 2; not re-read here). It would let the host survive a crash mid-attempt without a new attempt. Not adopted: it conflicts with this document's simpler rule that no secret nonce is ever reproducible, and the host's crash costs only an attempt.
9. **Requests to SuperScalar:** bound the layer-counter write in initialisation; honour the mirror hash for every node index, and grow the hash arrays before they are set; a setter for placement; free a live session on re-initialisation; a payout destination per member; split a node's coins between children by subtree size (`terms.md` open point 6); make `factory_set_funding` report a script it ignores.
10. **The protocol identifier.** The round identifier's first field stays the 4-byte tag in Slice 1, a fixed alias of the protocol identifier (`messages.md` 4.3). Signing the 32-byte identifier instead happens together with renaming the tags, once the protocol name is agreed with SuperScalar (review 3, F28).
