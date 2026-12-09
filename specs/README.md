# Gazpacho specifications (new set)

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Draft 1 (part T2), 2026-12-08; fix round 1 the same day (reviews rev161a and rev161b). Status: **proposed, for review. Nothing here is in force yet.** Until a part of this set is approved, the code follows the frozen proto specs in `spec/` (owner, 2026-12-07: "keep the current spec docs as the gazpacho proto specs and lets build some new ones").

This file says how the new set is laid out, how every part is written, which source wins when sources disagree, what the conformance words mean, and how every requirement is traced to its sources.

## Contents

1. [Layout](#1-layout)
2. [The layer template](#2-the-layer-template)
3. [Authority order](#3-authority-order)
4. [Conformance words](#4-conformance-words)
5. [Traceability](#5-traceability)
6. [Classification marks](#6-classification-marks)
7. [Versioning and the proto specs](#7-versioning-and-the-proto-specs)
8. [Decisions taken in this part](#8-decisions-taken-in-this-part)

## 1. Layout

Option D, approved by the owner on 2026-12-07 (recorded as: the hybrid, "a layered spine following SuperScalar, shared foundation parts, generated cross-cuts, and the machine-checkable model in stages"). The research behind it is the docstyle report of 2026-12-07, section 2.2 (register row 189).

| Part | File (planned) | Holds | Written in |
|---|---|---|---|
| **00** Overview | `00-overview.md` | parties, words, the guarantee and its assumptions, design 2 as the model | T2 (this PR) |
| State machines | `state-machines.md` | every party's states against every event class, each cell defined, guarded or missing; seeded from the path audit of 2026-12-07 | T2 (this PR); later generated into X3 |
| **02** Paths | `02-paths.md` | every path, with a sat-exact ledger summing to the funding and the worst case for each party; the hand-kept X2 | T3; later generated into X2 |
| **03** Transactions | `03-transactions.md` | every transaction field by field, its script, sighash, fee and anchor, and the vectors; the layers' §4 collected, with X4 and X5, hand-kept | T3; later split into L1 to L5 §4 and generated into X4, X5 |
| **F1** Messages and transport | `F1-messages.md` | envelope, TLV, numbering registry, transport, discovery | later part |
| **F2** Signing ceremonies | `F2-signing.md` | MuSig2 rounds, tiers, nonces, proof of fault, exposure records | later part |
| **F3** Safety rules | `F3-safety.md` | every check a member and a host run before signing; each check names the layer section it protects | later part |
| **F4** Chain view and watching | `F4-chain-watching.md` | tip, depth, burial, reorganisations, deadline arithmetic, the member's watcher, the locked watcher and the key-less watchtower | later part |
| **F5** Storage, journal and backups | `F5-storage.md` | journal records, encryption, backups, restore, the device guard | later part |
| **L1** Factory tree | `L1-tree.md` | kickoff nodes, the advanceless 1.0.0 tree, end-date payouts on every shared output | later part |
| **L2** Leaf | `L2-leaf.md` | the pseudo-Spilman leaf, the spare liquidity (L-stock), chain steps and sales (1.1.0) | later part |
| **L3** Channel | `L3-channel.md` | the Poon-Dryja channel inside the leaf: a profile of BOLT 2, 3 and 5 | later part |
| **L4** Laddering | `L4-laddering.md` | rotation, several factories, migration windows | later part |
| **L5** End of life | `L5-end-of-life.md` | the whole-factory timeline that composes L1 to L4: creation, normal ends, the end date, forced exits, mass exit | later part |
| **X1** Invariants and the model | `X1-model.md` (generated) | the model's properties, bounds, results | generated |
| **X2** Path catalogue | `X2-paths.md` (generated) | every path of every party, one table, by ID, with sat-exact accounting | generated |
| **X3** Per-party views | `X3-<party>.md` (generated) | everything a host, a member or a tower does; the state machines | generated |
| **X4** Vectors | `X4-vectors.md` (generated) | transaction and message vectors, checked in CI against the text | generated |
| **X5** Fees | `X5-fees.md` (generated) | who pays at each step, from each layer's "Transactions" section | generated |

The foundations hold rules that apply to every layer, stated once. A layer cites a foundation's requirement by its ID; it never restates it.

**Fees and the watchtower** have no foundation of their own in option D. Fees are written once per transaction in each layer's section 4 and collected into X5; the watchtower is part of F4. See [OPTIONS] T2-R1 in section 8.

**Until the generators exist** (stage 1 of the model plan: a catalogue under `specs/model/` from which X1 to X5 are produced), X2, X3 and X5 are hand-written and marked "hand-kept, to be generated". The state machines of this part are the first of them. Part T3 adds `02-paths.md` (X2) and `03-transactions.md` (the layers' transactions with X4 and X5); their path and transaction IDs (`PA-…`, `TX-…`) stay when the layers and generators take them over (T3-1 in `02-paths.md` 11.3). Their amounts are fixed by section AC of `tools/spec-vectors.py`.

## 2. The layer template

Every layer file (L1 to L5) has exactly these sections, in this order, with these numbers, so that a reviewer can compare the same section across layers. A section that has nothing to say keeps its heading and says "None", with the reason.

| § | Section | Contents | Model |
|---|---|---|---|
| 1 | **Summary** | One paragraph a newcomer can read. | superscalar.win's page summaries |
| 2 | **Designer's position** | What the designer says about this layer, quoted (15 words at most per quote) with the post and line; every point classified (section 6 below); every non-MATCH with its decision row. | the docstyle report 2.2 |
| 3 | **States** | Table: state, meaning, who holds which signed transactions, next states and the events that lead there. A cross-reference to `state-machines.md` (later X3). | `spec/signing-round.md` 7 |
| 4 | **Transactions** | For each transaction: version, lock time, inputs and nSequence, outputs in order, scripts, signers, valid from, **fee source and fee rate**, and vectors. | BOLT 3; `docs/design-2026-12/DESIGN-2-BUILD.md` 1.2 |
| 5 | **Requirements, by actor** | "The host:", "The member:", "The watcher:", "The tower:", each a numbered list of MUST, MUST NOT, SHOULD, MAY. Each requirement has an ID and its sources (section 5 below). | BOLT 2 |
| 6 | **Rationale** | Why, kept apart from the requirements. Nothing normative here. | BOLT 2 |
| 7 | **Paths** | Each path: ID, status (S specified, G gaps, N not specified), numbered steps (who acts, which transaction, deadline, who pays), "Watches", "If a step fails → path ID", "Ends with", and a **sat-exact accounting line for every party**. | `spec/exit.md` 7 |
| 8 | **Enforced versus assumed** | What script, signatures and lock times enforce; what is assumed; who bears it if the assumption fails; the bound. | `spec/exit.md` 5.8 |
| 9 | **Attacks** | Attack, "It can", "Stopped by", "Not stopped, or gap", impact. No scores. | `docs/THREAT-MODEL.md` 2 |
| 10 | **Tests and model coverage** | For each requirement ID: the test, the vector, and the model property that covers it, or "none" as an open item. | the docstyle report 3 |
| 11 | **Open items and decisions** | Every open item, and every decision row taken in the part, in the form of section 5.3. | — |

Section 11 is an addition to the docstyle report's ten sections: the job rules require every decision to be recorded in the part that takes it. Foundations (F1 to F5) use the same template; their section 7 lists the paths of every layer that rely on them instead of paths of their own.

## 3. Authority order

When sources disagree, the higher one wins, and the disagreement is recorded as a decision row. A lower source never silently overrides a higher one.

1. **The designer's own posts** (ZmnSCPxj): Delving Bitcoin topic 1143 and topic 1242, read first-hand as raw Markdown (`delvingbitcoin.org/raw/<topic>/<post>`). The owner, 2026-12-06: "the original design as proposed by the original designer and refined in blogposts is best". Within the designer's posts, **the later refinement wins over the earlier**: 1143/26 ("Inversion of Timelock Default") and 1242/1 ("we should use the 'inversion of timeout default' technique in actual implementations", 1242/1 line 615) replace the host-favoured timeout of 1143/1.
2. **The owner's decisions**: only register rows whose status is **OWNER** (or ACCEPTED, the owner's acceptance of 2026-12-03), and the owner-decisions notes. An owner decision that departs from the designer is a DEVIATION or a CONFLICT with its row; it is followed, and the departure is stated at the requirement. Rows the owner approved **tentatively** on 2026-12-07 (TENTATIVE-OWNER-YES: rows 10, 56 to 105 (row 102 among them), 137, 144, 153) rank here too, but every citation marks them "tentative", and they are compared with the owner's final answers.
3. **Proposals**: register rows with any other status (PROPOSED, TAKEN by the coordinator, builder or plan recommendations, OWNER'S CALL not yet answered, OPEN). They rank **no higher than this spec set**: a part may adopt one, and must then say so, but a proposal is never cited as an owner decision, and a departure resting on one is "proposed", never "deliberate".
4. **This new spec set**, once a part is approved.
5. **The proto specs** in `spec/`, for anything the new set does not yet cover. They govern today's code.
6. **Evidence only, never authority:** upstream SuperScalar code and pull requests, superscalar.win, other wallets (Soup and others), the BOLTs where this set does not profile them.

**A tie** between two owner decisions, or a reading the designer leaves open, is taken the safer way (fail closed) and recorded as [UNCLEAR]. When reviewers disagree on a severity, the stricter rating wins (project rule).

**The trust principle** stands above every choice of option: the owner, 2026-12-07, "in superscalar you should not be trusting the host or lsp, that's the whole point". It restates the designer's constraint, "We must ensure that the LSP cannot steal funds" (1143/1 line 12). A requirement that would make a member's money depend on the host's honesty, its availability or its data is a [CRITICAL] row, whichever source proposes it.

## 4. Conformance words

As BOLT 1 and RFC 2119 / RFC 8174, and only when written in capitals:

| Word | Meaning |
|---|---|
| **MUST**, **MUST NOT** | An absolute requirement. A party that breaks it does not conform. For a member, every MUST that protects its money is enforced by its own checks before it signs, by its own watcher, or by a tower it chose holding transactions it pre-signed; never by the host's code or the host's data. |
| **SHOULD**, **SHOULD NOT** | Recommended. A party may depart for a stated reason, and the departure must not cost another party money. |
| **MAY** | Optional. |
| **refuses** | The party sends no signature, no ack and no secret for the message, records why, and, where a reason code exists, sends it. A refusal never releases anything already promised. |

Requirements are grouped by actor, BOLT 2 style: "The host:", "The member:", "The tower:", "The watcher:" (the member's locked watcher, `spec/exit.md` 6.6, which runs with no keys), and, where the code needs it, "The signer:" (the key-holding half, `signer/`). Every requirement says which party it binds; a requirement on the host is **never** cited as a protection of a member (register row 102: "Host-side guards are never member protection").

## 5. Traceability

### 5.1 Requirement IDs

`<part>-<actor><n>`: for example `L3-M7` (layer 3, member, requirement 7), `F3-H2`, `F4-T4`. IDs are never reused; a withdrawn requirement keeps its ID with "Withdrawn" and the reason. Every requirement carries, after its text:

> Sources: **[D]** the designer's post and line, or "silent" · **[P]** the proto spec section it replaces or matches (`spec/<file>` §n), or "new" · **[O]** the owner decision or register row **with its status** (owner, tentative, or proposed), or "none" · **[C]** where code enforces it today (`file:line`), or "not coded" · **Class:** MATCH, DEVIATION, GAP or CONFLICT (section 6).

A requirement with "silent", "new", "none" and "not coded" in all four is allowed, but it must be classified and, unless it is plainly MATCH, carry a decision row.

### 5.2 Quotes

At most 15 words per quote, in quotation marks, followed by the route and line: "(1242/1 line 393)". Line numbers are those of the raw Markdown as fetched on the date the part states. A paraphrase is never presented as a quote.

### 5.3 Decision rows

Every deviation, gap, conflict, ambiguity or choice between options is recorded in one line:

`[DEVIATION|UNCLEAR|OPTIONS|CRITICAL] title — designer or docs position (route, quote) — our position (spec or code ref) — options — choice and reasoning — what would make us revisit it — code: now / later (which slice) / none`

GAP and CONFLICT are classes (section 6), not tags; a GAP takes [OPTIONS] or [CRITICAL], a CONFLICT takes [DEVIATION] or [CRITICAL]. New rows are numbered within the part (`T2-…`) until the coordinator gives them register numbers. The register is kept by the project coordinator and is not yet public; rows are cited by number and status, and a public index of the cited rows is owed (a blank to fill).

### 5.4 State machines and paths

States and event classes have stable IDs now (`state-machines.md` 1.1); single events and paths get theirs in X3 and X2, which this part defers. IDs are prefixed so they never collide with the proto specs' path IDs (`exit.md`'s C-1, E-1, P-1 and S1 to S13): event classes are `EC1` to `EC13`, the overview's points `OV-n`, the state machines' points `SM-n`. A requirement that changes what a party does in a state cites the state and event IDs; a path cites the states it passes through. The X3 generator, once built, checks that every cell marked defined is backed by a requirement ID.

## 6. Classification marks

| Class | Meaning | Needs |
|---|---|---|
| **MATCH** | We do what the designer says. | the quote |
| **DEVIATION** | We do otherwise. "Deliberate" only with an owner decision (section 3, item 2); "proposed" when it rests on a proposal row (item 3); "by accident" otherwise. | a decision row |
| **GAP** | The designer or the docs describe something we have no plan for. | a decision row and an open item |
| **CONFLICT** | One of our decisions contradicts the designer or another of our decisions. | a decision row; [CRITICAL] if money or trust is at stake |

Cell marks in the state machines are separate: **D** defined, **R** guarded (the defined answer is a refusal), **M** missing, **–** cannot happen (`state-machines.md` 1.3).

## 7. Versioning and the proto specs

- **The set** has a version, `specs v0.x` while drafts, `specs v1.0` when every part needed for 1.0.0 is approved. Part T2 is `v0.1`; part T3 (02, 03) makes it `v0.2`.
- **Each part** carries a draft number and date at the top, and a short "Changes" list for each draft after the first.
- **Approval** is per part, by the owner, through a reviewed pull request. An approved part says, at the top, which proto-spec sections it replaces; those sections then get a one-line pointer to the new part in a later PR. Until then the proto section governs the code (register row 227, D2B-19: edits needed by today's code go into `spec/` and are carried into the new set).
- **Wire and on-chain versions** (message versions, record versions, terms versions) are F1's and F5's, not the set's.
- **The proto specs are frozen** as reference: no new rule is written only in `spec/`; a rule needed by code now goes in both (row 227).
- **Generated sections** sit between `<!-- generated: X -->` and `<!-- end generated -->` markers. CI fails if the text differs from the generator's output (once the generator exists). Nothing in this part is generated yet.

## 8. Decisions taken in this part

- `[OPTIONS] T2-R1 Where fees and the watchtower live — the docstyle report's layout had F5 Fees and a separate G1 Watchtower; the owner-approved option D lists F1 to F5 as messages, signing, safety, chain view and watching, storage — options: (a) add F6 Fees; (b) fees per transaction in each layer's §4, collected into a generated X5; (c) a hand-written fee part — choice (b): it follows the approved list exactly and keeps the fee next to the bytes that pay it, which is where a member checks it (register row 193: "enforceable, because the rate is in the signed transactions"); the watchtower goes in F4 as "watching" — revisit if X5 is not generated by the time L1 and L3 are drafted — code: none.`
- `[OPTIONS] T2-R2 Gazpacho's own parts (local API, UX states) — the docstyle report had G1 to G3 "not part of the shared protocol"; option D does not list them — options: (a) G-parts; (b) the local API stays in its proto spec until a later part; (c) fold UX states into X3 — choice (b) plus (c): every user-visible state is mapped to a protocol state in X3, and the local API keeps its proto spec, since it is not protocol — revisit when the public site needs a UX reference — code: none.`
- `[UNCLEAR] T2-R3 A separate state-machine file before the generators — option D makes per-party views generated (X3), the job asks for them now — options: wait for the generator; write them by hand now — choice: by hand now, marked "hand-kept, to be generated", seeded from the path audit, so that the missing cells are known before L1 to L5 are written — revisit when the catalogue (stage 1) exists; the hand table then becomes the generator's first test — code: none.`
- `[OPTIONS] T2-R4 An eleventh template section for open items — the docstyle report's template has ten — options: put open items in the rationale; a separate section — choice: §11, so a reviewer finds every open item of a layer in one place and the rationale stays non-normative — revisit never — code: none.`
