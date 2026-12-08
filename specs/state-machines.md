# State machines: every party, every event class

**Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.**

Draft 1 (part T2), 2026-12-08, `specs v0.1`. Status: **proposed, for review; not in force.** Hand-kept, **to be generated** (X3, `README.md` 1) once the catalogue exists. Layout, marks and traceability: `README.md`; parties and words: `00-overview.md`.

**What this is.** For each party (member, host, tower) and each shared object (factory, leaf, channel), every state against every event class, with each cell marked **defined**, **guarded** (the defined answer is a refusal) or **missing**. Every missing cell is listed as an open item (section 5), with the layer part that must close it. The tables describe the **design-2 target** (`00-overview.md` 5); where today's code differs, the Sources column says so.

**Seeded from** the path audit of 2026-12-07 (audit of `main` at `c1e0d51`: 52 inventory rows, 86 events in 13 classes, 362 applicable cells, 94 paths). Its matrices were re-checked here against `spec/` at `origin/main` `68f9b13`, which since added `spec/channel.md` draft 1, and against the designer's posts read first-hand on 2026-12-08. Section 6 lists every change from the audit's marks.

## Contents

1. [Conventions](#1-conventions)
2. [Event classes](#2-event-classes)
3. [The tables](#3-the-tables)
4. [Guarded cells](#4-guarded-cells)
5. [Open items: every missing cell](#5-open-items-every-missing-cell)
6. [Changes from the path audit](#6-changes-from-the-path-audit)
7. [Against the designer, per party](#7-against-the-designer-per-party)
8. [Decision rows](#8-decision-rows)
9. [Code changes this part asks for](#9-code-changes-this-part-asks-for)
10. [Adversarial self-review](#10-adversarial-self-review)

## 1. Conventions

### 1.1 IDs

States: `MS` member, `HS` host, `TS` tower, `FS` factory, `LS` leaf, `CS` channel, numbered within the party. Event classes `E1` to `E13` (section 2). A cell is `<state>×<event>`, for example `MS8×E4`. Open items `OI-n`. These IDs are stable: a later draft may add states, never renumber them.

### 1.2 Granularity

A row is a state as a party sees it; a column is a **class** of events (section 2 names the events in each class). A cell is **defined** only if a spec says what the party does for **every** event of the class that can reach that state; otherwise it is missing, and the open item names the event that has no rule. Finer tables (one column per event) are the generator's job (X3): with 86 events the hand table would be over 4,000 cells, which no reviewer can check.

### 1.3 Marks

| Mark | Meaning |
|---|---|
| **D** | Defined: a spec section says what the party does, and what state follows. |
| **D†** | Defined, with a recorded gap in a detail that another document owes (an encoding, an API code, a port feature, an owner's call). Counted as defined; every D† cell is listed under an open item too. |
| **R** | Guarded: the defined answer is a refusal (`README.md` 4, "refuses"), with the check that makes it. |
| **M** | Missing: no spec says what the party does. Listed in section 5. |
| **–** | Cannot happen: no event of the class can reach that state. |

**How the audit's marks map.** The audit's S becomes D or R. Its M stays M. Its G ("specified with gaps") becomes **D†** where a rule decides what the party does and only a detail is owed elsewhere, and **M** where the core transition has no rule ("not traced", or "in a design note only"). Section 6 lists each case.

### 1.4 Sources column

`[P]` proto spec sections (`spec/…` unless another path is given) and line numbers where the audit gave them; `[D]` the designer's post and line; `[O]` owner decisions and register rows; `[C]` code at `68f9b13`; `[A]` the path audit's inventory or matrix row this row comes from, or "new".

## 2. Event classes

From the path audit, section 2, unchanged so that the two can be compared.

| Class | Events |
|---|---|
| **E1** Messages | proposal, nonces, partials, tier result, `round_complete`, `round_ack`; channel `update_*`, `commitment_signed`, `revoke_and_ack`; `close_request`; `window_checkin` (design); tower `store`, `extend`, `check` |
| **E2** Silence and timeouts | step timeout; signing budget; funding deadline F; unfinished deadline; host silent (`HOST_SILENT_OFFER` 1,008, `HOST_SILENT_WD` 36); a member that never comes |
| **E3** Dates and timelocks | E_life, E_wd, `host_spare_by`, `host_force_by`, `host_stop_credit`, E, E + 1, `go_on_chain_by(h)`, `penalty_send_by`, `second_stage_unlock_by`, S_spare, `retain_until`, `watch_by` |
| **E4** Reorganisation | funding before burial, after burial; a step, payout or commitment reorganised out; a penalty reorganised out; a combined transaction reorganised |
| **E5** Fees | fee spike; pinning on a keyless anchor; a server's floor above R; no package relay; the TRUC 10,000 vB bound |
| **E6** Crash and restart | member mid-round (secret nonces lost); mid-exit; host mid-attempt; tower restart |
| **E7** Restore | from the words only; from an export; from a stale backup; with or without the device guard; from a tower or folder; repeated |
| **E8** Away | locked with a bundle; locked with none; off; off longer than the watch interval; off past `retain_until` |
| **E9** Host misbehaviour | bad proposal; withholds payouts, results or a close; publishes a revoked commitment; replaces the funding; false duplicate payout-script claim; censors a check-in; stops a ladder; completes a stale tier 2; returns an old backup; runs a tower under another key |
| **E10** Member misbehaviour | withholds a nonce, partial or ack; publishes an old state; sockpuppet seats; never comes back; takes a TRUC child slot |
| **E11** Tower failure | down; behind; lost data; withholds or returns stale blobs; quota full; colludes with the host; retention runs out |
| **E12** Chain view | two servers disagree; one source; eclipse; a server refuses v3 or P2A; one public package endpoint |
| **E13** Another factory of the same wallet | concurrent exits needing the same fee coin; a host fault in a sibling factory; a payment in flight across factories; several end dates in one window |

## 3. The tables

Sources for every cell that is not plain D or – are in sections 4 and 5. The member's and the channel's rows overlap on purpose: the member's rows are what the wallet shows and decides, the channel's rows what the channel engine signs.

<!-- generated: specsT2 state-machine tables (hand-run generator, not committed; X3 will replace it) -->

#### Member

| ID | State | E1 | E2 | E3 | E4 | E5 | E6 | E7 | E8 | E9 | E10 | E11 | E12 | E13 | Sources |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| MS1 | Lobby seat: joining, joined not ready, ready, chosen | D | D | D | – | – | D | D | D | R | D | – | D | D | [P] `local-api.md` 1898, `LOBBY.md` 13-21, `safety-rule.md` C7, C8a; [O] rows 12, 21, 33, 38, 39, 41, 52; [A] M1 |
| MS2 | Signing round: Checking, Nonces sent (t), Signed (t), Unfinished | D | D | D | – | – | D | D | M | R | D | – | D | D | [P] `signing-round.md` 7-10; `safety-rule.md` 3; [C] `core/signing/include/gazpacho/signing_outcome.h:13`; [A] M2 |
| MS3 | Complete, awaiting funding, Abandoned (still watched) | D | D | D | D | D | D | D | M | R | D | – | D | D | [P] `signing-round.md` 7; `exit.md` C-4 to C-10; `safety-rule.md` C10, C11; [C] `core/tree/include/gazpacho/tree.h:547` (C11), `core/funding/include/gazpacho/funding.h:599`; [A] M3 |
| MS4 | Live, zero balance (every INTERIM factory; a design-2 factory before any credit) | D | D | D | D | D | D | D | D | D | D | – | D | D | [P] `safety-rule.md` 12, `channel.md` 14 (CN-17), `exit.md` 1.2; [O] owner decision 1, rows 17, 102, 154; [C] gate not coded (row 154); [A] M4 |
| MS5 | Live, balance at most `UNPROTECTED_MAX`, no counting copy | D | D | D | M | D† | D | D | D | D† | D | D | D† | M | [P] `channel.md` 7.2, 9; `exit.md` CH-20, 4.4, 6.1; [O] row 151; [C] no channel engine (`exit_engine.h:216`); [A] M5 |
| MS6 | Live, balance, counting copy acknowledged | D | D | D | M | D† | D | D | D | D† | D | D† | M | M | [P] `channel.md` 9-11; `watchtower.md` 2.4, 5, 6; [O] rows 151, 152, 222; [A] M6 |
| MS7 | Paused: round touching the channel unresolved, close withheld, stale tier 2 | D | D† | D | M | M | D | M | M | D | M | – | M | M | [P] `safety-rule.md` 4.1 rules 4-5, C13; `exit.md` 6.1 `round_unfinished`; laddering only in `docs/design-2026-12/LADDERING-DESIGN.md` 6-8; [A] M7 |
| MS8 | Leaving alone: `exit_started` to `exit_ended` | D | D | D | D† | D† | D | M | D | D | D | D | M | M | [P] `exit.md` 6.3, U-1, X-1, X-2; `local-api.md` 2496; [D] 1143/1 line 167; [A] M8 |
| MS9 | Waiting: left behind, forced by the host, wind-down | D | D | D | D† | D | D | D | D | D† | D | D† | D† | M | [P] `exit.md` 4.4, 6.1 `host_forcing`, `left_behind`, E-4, H-1; [D] 1143/26 line 18; [A] M9 |
| MS10 | After E: payouts going out | – | D | D | D† | D | D | D | D | D† | D | M | D† | M | [P] `exit.md` 6.4, E-6, E-7, H-2; [D] 1242/1 lines 351, 383; 1143/26 line 16; [O] rows 193, 219, 221; [A] M10 |
| MS11 | Restored: `restored_channel_at_risk` or `restored_channel_closing` | M | D | D | D† | D† | M | M | D | D† | – | D | M | M | [P] `exit.md` 6.7, X-5; `channel.md` 12.3; `safety-rule.md` 9, R7, 11; `watchtower.md` 2.4; [O] row 151; [A] M11 |
| MS12 | Ended: Dead, funded not live, paid, void | – | – | D | M | D | D | D | – | – | – | D | – | D | [P] `signing-round.md` 7; `exit.md` C-9, 6.8; [A] M12 |
| MS13 | In a chained pseudo-Spilman leaf, or after a sale (1.1.0) | R | M | M | M | M | M | M | M | M | M | M | M | M | [P] `safety-rule.md` 4.2 (not specified); [D] 1242/1 line 500; 1143/16 lines 121-124; [O] rows 124, 125, 181, 182; [C] creation only (`core/tree/checks.c:331`); [A] member row 20 |

**Member:** 13 states, 152 applicable cells: D 110 (of which D† 19), R 4, M 38; 17 cannot happen.

#### Host

| ID | State | E1 | E2 | E3 | E4 | E5 | E6 | E7 | E8 | E9 | E10 | E11 | E12 | E13 | Sources |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| HS1 | Lobby: draft, open, ready check | D | D | D | – | – | M | M | D | – | D | – | M | D | [P] `docs/LOBBY.md` 13-21; `local-api.md` 2260; `safety-rule.md` H13; [A] H1 |
| HS2 | Signing: collecting nonces, partials, acks | D | D† | D | – | – | D | M | D | – | D | – | – | – | [P] `signing-round.md` 7, 9, 10; `safety-rule.md` H11-H13; [A] H2 |
| HS3 | Funding broadcast, not buried | D | – | D | D | M | M | M | D | – | D | – | M | D† | [P] `exit.md` C-5, C-7, H16; [C] `core/tree/include/gazpacho/tree.h:592` (H1); [A] H3 |
| HS4 | Live, crediting members | D | D† | D | D† | M | D | M | D† | – | D | D† | M | M | [P] `exit.md` 4.4, H6, H7, H14, H19; `channel.md` 9, 10.4; [O] row 7; [A] H4 |
| HS5 | Wind-down: moving, forcing (from `host_spare_by`) | M | D | D | D† | M | M | M | D | – | D | – | M | M | [P] `exit.md` 4.4, H6, H-1, E-1; [D] 1143/26 line 18; 1242/1 line 393; [O] rows 2b, 2c, 220; [A] H5 |
| HS6 | After E | – | D | D | D† | D | D | M | D | – | D† | – | M | – | [P] `exit.md` H20, H-2; [D] 1242/1 line 332; [A] H6 |
| HS7 | INTERIM recovery (Slice 1.5 only; retires with INTERIM) | – | D | D | D | D | D | D | D | – | D | – | D | D | [P] `exit.md` 6.8; [O] rows 56-101; [C] `core/exit/include/gazpacho/exit_engine.h:174`, `:415`; [A] H7 |
| HS8 | Ladder rotation (daily window, rungs, cut) | M | M | M | M | M | M | M | M | – | M | – | M | M | [P] none: `docs/design-2026-12/LADDERING-DESIGN.md` only; [D] 1242/1 line 868; [O] row 137; [A] H8 |

**Host:** 8 states, 79 applicable cells: D 48 (of which D† 9), R 0, M 31; 25 cannot happen.

#### Tower

| ID | State | E1 | E2 | E3 | E4 | E5 | E6 | E7 | E8 | E9 | E10 | E11 | E12 | E13 | Sources |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| TS1 | Offered or chosen, session open, no blob yet | R | D | – | – | – | D | D | – | D† | – | D† | – | D | [P] `watchtower.md` 3, 7.3, 8; [O] rows 152, 176; [A] T1 |
| TS2 | Live, holding acknowledged blobs | D | D | D | M | D | D† | D | D | D | – | D† | M | D | [P] `watchtower.md` 2, 4, 5; [A] T2 |
| TS3 | Behind or not answering | D | D | D | – | – | – | D | D | – | – | D† | – | D | [P] `watchtower.md` 6; [A] T3 |
| TS4 | Lost data, or withholds or returns stale blobs | D | – | – | – | – | – | D | D | D† | – | D† | – | D | [P] `watchtower.md` 2.4, 6, 7; `exit.md` 6.7 item 2; [A] T4 |
| TS5 | Blob past `retain_until` | D | D | D | – | – | – | D | D | – | – | – | – | – | [P] `watchtower.md` 2.5; `safety-rule.md` 11; [A] T5 |
| TS6 | Breach seen, ladder publishing | – | – | D | M | D† | M | – | D | D | – | – | D† | D | [P] `watchtower.md` 4, 10; `channel.md` 10.3; [O] row 209; [A] T6 |
| TS7 | Holding old-leaf-state or forward chain-step blobs (1.1.0) | M | M | M | M | M | M | M | M | M | – | M | M | M | [P] `watchtower.md` 2.3 (kind 3 reserved, WT-7); [O] rows 181, 182; [A] T6, T7 |

**Tower:** 7 states, 57 applicable cells: D 40 (of which D† 9), R 1, M 16; 34 cannot happen.

#### Factory

| ID | State | E1 | E2 | E3 | E4 | E5 | E6 | E7 | E8 | E9 | E10 | E11 | E12 | E13 | Sources |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| FS1 | Funding output unspent, before E | M | D | D | D | D | – | D | D | D | D | – | D† | – | [P] `exit.md` 3.1, 4.1, C-6 to C-9, E-1, E-3; [D] 1242/1 line 396; [O] row 220; [A] F1 |
| FS2 | Root and interior kickoffs on chain, interior outputs unspent | M | D | D | D† | D† | – | D | D | D | D | – | D† | – | [P] `exit.md` 3.1, E-7, U-2, X-1, X-2; [D] 1143/1 line 169; [A] F2 |
| FS3 | At or after E, shared outputs unspent | – | D | D | D† | D | D | D | M | D | D | D† | D† | D† | [P] `exit.md` 4.1, 6.4, E-6, E-7; [D] 1242/1 line 351; [O] rows 216, 219, 221; [A] F6 |
| FS4 | Partly cut by a rotation (laddering) | M | M | M | M | M | M | – | M | M | M | – | M | – | [P] none: `LADDERING-DESIGN.md` 7.2; [O] row 137; [A] F7 |
| FS5 | Void: funding double-spent after burial | – | – | D | D | – | – | – | – | D | – | – | D | – | [P] `exit.md` C-9; `safety-rule.md` 11; [A] F10 |

**Factory:** 5 states, 46 applicable cells: D 33 (of which D† 8), R 0, M 13; 19 cannot happen.

#### Leaf

| ID | State | E1 | E2 | E3 | E4 | E5 | E6 | E7 | E8 | E9 | E10 | E11 | E12 | E13 | Sources |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| LS1 | Leaf kickoff on chain; its output into the leaf transaction unspent (key path only, no payout) | – | D | D | D† | D† | – | M | D | D | – | – | D† | – | [P] `exit.md` 3.1, 3.3 (D2-13R); `safety-rule.md` 11 (held set), R7; [D] 1242/1 line 692; [O] rows 2d (Q1), 30, 37; [A] F row 3 |
| LS2 | Leaf transaction confirmed: channel output and spare output unspent | D | D | D | D† | D† | – | D | D | D | D | D | D† | – | [P] `exit.md` 3.1, 5.9, O-1, O-2; `channel.md` 2; [O] row 226; [A] F3 |
| LS3 | Spare-liquidity output, CSV running | M | D | D | M | D† | – | – | D | D | – | – | – | – | [P] `exit.md` 3.1, H-3, 6.4 step 3; [D] 1143/26 line 14; [O] rows 2b, 84; [A] F4 |
| LS4 | Chained pseudo-Spilman step k >= 1 (1.1.0) | M | M | M | M | M | M | M | M | M | M | M | M | M | [P] none (`safety-rule.md` 4.2, `signing-round.md` 14.1); [D] 1242/1 lines 500, 802; [O] rows 125, 126, 182; [A] F8 |
| LS5 | Old leaf state on chain (1.1.0) | – | M | M | M | M | M | M | M | M | M | M | M | – | [P] none (`exit.md` open point 36; `watchtower.md` 2.3); [D] 1242/1 line 202; 1143/16 line 266; [O] rows 126, 181; [A] F9 |

**Leaf:** 5 states, 50 applicable cells: D 23 (of which D† 7), R 0, M 27; 15 cannot happen.

#### Channel

| ID | State | E1 | E2 | E3 | E4 | E5 | E6 | E7 | E8 | E9 | E10 | E11 | E12 | E13 | Sources |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| CS1 | Opening at commitment 0, inside the creation round | D | D | – | – | D | D | D | M | R | – | – | – | – | [P] `channel.md` 8; `signing-round.md` 7; [A] new (no audit row) |
| CS2 | Open, zero balance (the gate holds every credit) | R | D | D | D | D | D | D | D | R | – | – | D | D | [P] `channel.md` 14 (CN-17, CN-18); `safety-rule.md` 12; [O] owner decision 1, row 154; [A] new |
| CS3 | Open, balance at most `UNPROTECTED_MAX`, no counting copy | D | D | D | M | D† | D | D | D | D† | – | D | D† | M | [P] `channel.md` 7, 9, 10; `exit.md` CH-20, 4.4; [O] row 151; [A] new |
| CS4 | Open, balance, counting copy acknowledged | D | D | D | M | D† | D | D | D | D† | – | D† | M | M | [P] `channel.md` 9-11; `watchtower.md` 2.4, 5; [O] rows 151, 209; [A] new |
| CS5 | Update in flight (`commitment_signed` / `revoke_and_ack` pending) | D | D | D | – | D | D | D | D | R | – | D | – | – | [P] `channel.md` 9.1-9.4, 12.1; [D] 1242/1 line 442; [A] new |
| CS6 | Failed, or one side behind: `close_request` sent | M | D† | D | D† | D† | D | D | D† | D | – | D | D† | M | [P] `channel.md` 12.2, 13.1, 13.3; `exit.md` CH-21; [O] row 184; [A] new |
| CS7 | Frozen at `exit_started` | R | – | D | D† | D† | D | M | D | D | – | D | M | M | [P] `channel.md` 13.2; `exit.md` 6.3; [A] new |
| CS8 | Restored, assumed stale | M | M | D | D† | D† | M | M | D | M | – | D | M | M | [P] `channel.md` 12.3; `exit.md` 6.7; `watchtower.md` 2.4; `safety-rule.md` 11, R7; [O] row 151; [A] new |
| CS9 | A current commitment on chain (host's or member's) | – | – | D | D† | D† | D | D† | D† | D | D | – | D† | M | [P] `channel.md` 4, 5, 13.1; `exit.md` H-1, U-1, P-1, O-2; [A] new |
| CS10 | A revoked host commitment on chain | – | – | D | M | D† | D | D | D | D | – | D | D† | M | [P] `channel.md` 10.3; `exit.md` O-1, 4.4 `penalty_send_by`; `watchtower.md` 4; [O] rows 10, 209, 222; [A] new |
| CS11 | Closed: the channel output spent and buried | – | – | D | M | – | – | D | – | – | – | D | – | – | [P] `channel.md` 13.1; `exit.md` 6.4; [A] new |

**Channel:** 11 states, 110 applicable cells: D 83 (of which D† 22), R 5, M 22; 33 cannot happen.

**All parties:** 49 states x 13 event classes = 637 cells; 494 applicable: **D 337** (of which D† 74), **R 10**, **M 147**; 143 cannot happen.

<!-- end generated -->

## 4. Guarded cells

Every R cell, with the check that makes the refusal, and the one D cell whose answer is a named fault (HS2×E10).

- **MS1×E9** R: the member refuses bad terms or a host fault: C7, C8a (`safety-rule.md` 3); a false duplicate-script claim (reason 130) is a host fault, the member leaves and avoids the host (rows 38, 41)
- **MS2×E9** R: the member refuses any proposal that fails C1 to C13 (`safety-rule.md` 3) and records why; a refusal after a partial was sent goes to Unfinished, never Aborted (`signing-round.md` 7)
- **MS3×E9** R: the host withholds payouts or results: the member never acks; Abandoned at the funding deadline F (`exit.md` C-4)
- **MS13×E1** R: in 1.0.0 the member refuses any proposal that would chain a leaf or sell liquidity (C8 leaf kind; creation only, `core/tree/checks.c:331`; row 124)
- **HS2×E10** D: the host names who did not answer or sent something invalid (`signing-round.md` 9) and retries on a new funding outpoint if a partial was released (H11)
- **TS1×E1** R: the tower refuses a malformed or over-quota store with `tower_reject` (11 reasons, `watchtower.md` 3.3)
- **CS1×E9** R: the member's checks at opening (`channel.md` 8.3) refuse a wrong commitment 0 or split
- **CS2×E1** R: CN-17: the member signs no commitment that credits it in a factory that is not design 2; the host offering one is refused (`channel.md` 7.4, 14)
- **CS2×E9** R: any invalid signature or refused revocation fails the channel (`channel.md` 13.3)
- **CS5×E9** R: CH-11, CH-12: the member refuses an update in which it does not co-sign the host's new commitment, and fulfils nothing not irrevocably committed (`channel.md` 9.2)
- **CS7×E1** R: after `exit_started` the channel engine signs and revokes nothing (`channel.md` 13.2, CH-8)

## 5. Open items: every missing cell

Each open item lists its missing (M) cells, its defined-with-gap (D†) cells, what is missing, and its sources. **Part** is the layer or foundation that must close it; **1.0.0?** says whether 1.0.0 needs it.

<!-- generated: specsT2 open items -->
- **OI-1** (part F2, F4; 1.0.0? yes (Slice 2, locked watcher)) — missing cells (3): MS2×E8, MS3×E8, CS1×E8; defined-with-gap cells (0): none.
  M: no transition for a member that locks during a round or while a creation awaits funding; `LADDERING-DESIGN.md` 6.1 says a locked member signs nothing; `signing-round.md` 7 has no locked transition; not traced whether the locked watcher follows creations
- **OI-2** (part F4; 1.0.0? yes) — missing cells (9): MS5×E4, MS6×E4, MS12×E4, CS3×E4, CS4×E4, CS10×E4, CS11×E4, TS2×E4, TS6×E4; defined-with-gap cells (0): none.
  M: a penalty, commitment or final spend reorganised out after burial, or a reorganisation deeper than B after the end: no rule (`exit.md` X-1 gap; 6.8 ends at B)
- **OI-3** (part L5; 1.0.0? yes) — missing cells (12): MS5×E13, MS6×E13, MS8×E13, MS10×E13, HS4×E13, HS5×E13, CS3×E13, CS4×E13, CS6×E13, CS7×E13, CS9×E13, CS10×E13; defined-with-gap cells (0): none.
  M: several factories of one wallet competing for one fee coin, or several end dates in one window: no ordering or reservation rule (`docs/MULTI-FACTORY.md` 2, 7.4; `exit.md` OP31; row 186)
- **OI-4** (part L4; 1.0.0? yes, with laddering (row 137)) — missing cells (7): MS7×E4, MS7×E7, MS7×E8, MS7×E10, MS7×E12, MS7×E13, MS9×E13; defined-with-gap cells (1): MS7×E2.
  D+: `round_unfinished` leaves alone (`exit.md` 6.1); laddering's 'wait until every tier-2 transaction is Dead' (X2) is in the design note only
  M: pause and laddering states exist in `LADDERING-DESIGN.md` 4.3, 6-8 only (Dead by own input, restore of a paused channel, locked during a pause, a sockpuppet completing a stale tier 2, a pause spanning two factories, laddering levels)
- **OI-5** (part F5; 1.0.0? yes) — missing cells (11): MS8×E7, CS7×E7, MS11×E6, CS8×E6, MS11×E7, CS8×E7, MS11×E13, CS8×E13, MS11×E12, CS8×E12, CS8×E2; defined-with-gap cells (1): CS9×E7.
  D+: `exit.md` X-5: a restored wallet never publishes its own commitment; restoring mid-claim is not traced
  M: restore in the middle of leaving alone: not traced (`exit.md` X-5)
  M: a crash during the merge of backup copies: not traced
  M: repeated restores from stale copies: residual of `exit.md` open point 32
  M: factories joined after the backup: found only from a newer bundle or from the host (`safety-rule.md` R7; `exit.md` 6.7 item 5, open point 10)
  M: a restore when the host never answers, or when the chain view is in doubt (`local-api.md` 1637: open)
- **OI-6** (part F1, L3; 1.0.0? yes (Slice 2)) — missing cells (3): MS11×E1, CS6×E1, CS8×E1; defined-with-gap cells (2): CS6×E2, CS6×E8.
  D+: the host answers within `close_answer_blocks` (`channel.md` 13.1); the member's step if it does not is implied (leave alone) but not written
  D+: the locked watcher keeps the penalty ladders (`exit.md` 6.6); a pending close request while locked is not traced
  M: `close_request` (CH-21) is not in `messages.md` (open point 39); who publishes the path for it is row 184
- **OI-7** (part F4; 1.0.0? yes) — missing cells (10): MS8×E12, CS7×E12, MS6×E12, TS2×E12, CS4×E12, HS1×E12, HS3×E12, HS4×E12, HS5×E12, HS6×E12; defined-with-gap cells (0): none.
  M: chain servers that refuse version 3 or P2A while leaving alone (`exit.md` open point 30)
  M: tower liveness is judged against the member's view; the member's view in doubt is not specified (`watchtower.md` 6)
  M: the host's chain view in doubt: not traced for any host state
- **OI-8** (part F4, L5; 1.0.0? no (row 221 puts payouts on the tower later)) — missing cells (2): MS10×E11, FS3×E8; defined-with-gap cells (2): FS3×E11, FS3×E13.
  D+: `watchtower.md` 2.5; mass payouts are tested (`exit.md` 11.4) with no per-wallet ordering rule
  M: nobody publishes the payouts of a member whose device is gone and whose watcher is off: the tower holds no payouts in 1.0.0 (`watchtower.md` 12; row 221, D2B-12)
- **OI-9** (part F5 (host); 1.0.0? yes) — missing cells (7): HS1×E7, HS2×E7, HS3×E7, HS4×E7, HS5×E7, HS6×E7, HS8×E7; defined-with-gap cells (0): none.
  M: the host restores from a backup or loses its data: no rule in any spec (rows 183, 224); an old host state could publish a revoked commitment and be penalised
- **OI-10** (part F5 (host), L5; 1.0.0? yes) — missing cells (3): HS1×E6, HS3×E6, HS5×E6; defined-with-gap cells (0): none.
  M: a host crash in a lobby, between funding broadcast and burial, or in the middle of forcing a member: no resume rule and no record of a half-done forcing
- **OI-11** (part L5; 1.0.0? yes) — missing cells (2): HS4×E5, HS5×E5; defined-with-gap cells (0): none.
  M: the host's fee reserve runs short (H7) during forcing or mass expiry: no path (`exit.md` open point 31; row 14)
- **OI-12** (part L1; 1.0.0? yes) — missing cells (1): HS3×E5; defined-with-gap cells (0): none.
  M: H16 forbids replacing the funding but has no exception for the spend-back of `exit.md` C-5
- **OI-13** (part L4, L5; 1.0.0? yes, with laddering (row 220)) — missing cells (3): HS5×E1, FS1×E1, FS2×E1; defined-with-gap cells (0): none.
  M: friendly close and partial close: no message, no purpose-4 encoding (`exit.md` E-1, open point 12; `LADDERING-DESIGN.md` X4; row 220)
- **OI-14** (part L4; 1.0.0? yes, if laddering stays pulled forward (row 137)) — missing cells (20): HS8×E1, HS8×E2, HS8×E3, HS8×E4, HS8×E5, HS8×E6, HS8×E8, HS8×E10, HS8×E12, HS8×E13, FS4×E1, FS4×E2, FS4×E3, FS4×E4, FS4×E5, FS4×E6, FS4×E8, FS4×E9, FS4×E10, FS4×E12; defined-with-gap cells (0): none.
  M: laddering (rotation) is designed in `LADDERING-DESIGN.md` 5-8 and 11 only; none of its 16 paths or 12 spec amendments X1-X12 is in a spec (row 137)
- **OI-15** (part L2; 1.0.0? no (1.1.0; refused in 1.0.0)) — missing cells (49): MS13×E2, MS13×E3, MS13×E4, MS13×E5, MS13×E6, MS13×E7, MS13×E8, MS13×E9, MS13×E10, MS13×E11, MS13×E12, MS13×E13, LS4×E1, LS4×E2, LS4×E3, LS4×E4, LS4×E5, LS4×E6, LS4×E7, LS4×E8, LS4×E9, LS4×E10, LS4×E11, LS4×E12, LS4×E13, LS5×E2, LS5×E3, LS5×E4, LS5×E5, LS5×E6, LS5×E7, LS5×E8, LS5×E9, LS5×E10, LS5×E11, LS5×E12, TS7×E1, TS7×E2, TS7×E3, TS7×E4, TS7×E5, TS7×E6, TS7×E7, TS7×E8, TS7×E9, TS7×E11, TS7×E12, TS7×E13, LS3×E1; defined-with-gap cells (0): none.
  M: 1.1.0 chained pseudo-Spilman leaves, sales and old leaf states: nothing specified; no sale until the chain-continuation deadline and the poison are (rows 181, 182)
  M: a 1.1.0 sale spends the spare output (`safety-rule.md` 4.2): not specified
- **OI-16** (part L5; 1.0.0? yes) — missing cells (1): MS7×E5; defined-with-gap cells (0): none.
  M: no rule for the unfinished deadline when the exit it triggers is fee-blocked
- **OI-17** (part F4; 1.0.0? yes) — missing cells (1): TS6×E6; defined-with-gap cells (1): TS2×E6.
  D+: durable before ack (`watchtower.md` 5); recovery after a restart is not traced
  M: a tower restart in the middle of publishing a ladder: not traced
- **OI-18** (part F5, L2; 1.0.0? yes, before any credit) — missing cells (2): LS1×E7, CS8×E9; defined-with-gap cells (1): MS11×E9.
  D+: the loss after a stale host-held backup is stated (`exit.md` 6.7, T3) and bounded by row 151; but see OI-18 for the leaf kickoff
  M: **new, [CRITICAL] T2-S1.** The leaf kickoff's output has no payout (row 2d/Q1); a member restored without its held set (a factory joined after its last backup; `safety-rule.md` R7, 11) cannot publish the leaf transaction and has no payout on that output, and backup blobs carry penalty data only (`watchtower.md` 2.4). Once the leaf kickoff is on chain, its capacity and balance depend on the host
- **OI-19** (part L2; 1.0.0? yes) — missing cells (1): LS3×E4; defined-with-gap cells (0): none.
  M: the spare output's CSV clock after its parent is reorganised: not traced
- **OI-20** (part F4, X5; 1.0.0? yes) — missing cells (0): none; defined-with-gap cells (14): MS5×E5, MS6×E5, MS8×E5, CS3×E5, CS4×E5, CS6×E5, CS7×E5, CS8×E5, CS9×E5, FS2×E5, LS1×E5, LS2×E5, LS3×E5, MS11×E5.
  D+: fee rules exist (`exit.md` 5.2-5.5; row 193); the chain port has no package broadcast and only one public package endpoint (`exit.md` X-2, open point 14)
  D+: as MS8
- **OI-21** (part L3; 1.0.0? yes (owner's call, row 209)) — missing cells (0): none; defined-with-gap cells (9): MS5×E9, MS6×E9, MS9×E9, MS10×E9, CS3×E9, CS4×E9, HS6×E10, TS6×E5, CS10×E5.
  D+: penalties are defined as ladders of pre-signed rungs (`channel.md` 10.3), which conflicts with owner decision 3 (no multiple pre-signed rates); the owner's call (row 209)
- **OI-22** (part F4; 1.0.0? yes) — missing cells (0): none; defined-with-gap cells (15): FS3×E4, MS8×E4, MS9×E4, MS10×E4, MS11×E4, HS4×E4, HS5×E4, HS6×E4, FS2×E4, LS1×E4, LS2×E4, CS6×E4, CS7×E4, CS8×E4, CS9×E4.
  D+: a step reorganised out is rebroadcast (`exit.md` X-1); what happens when a commitment or penalty is reorganised out after burial is not stated (see OI-2 for the cells where that is the main event)
- **OI-23** (part F4; 1.0.0? yes (WT-5)) — missing cells (0): none; defined-with-gap cells (7): MS6×E11, TS1×E11, TS2×E11, TS3×E11, TS4×E11, CS4×E11, MS9×E11.
  D+: the response is specified (`watchtower.md` 6); the codes `no_live_tower`, `tower_behind`, `tower_lost_data` and the reject reasons have no `local-api.md` 11.4 code (WT-5)
  D+: cover ends at `retain_until`; the tower never publishes payouts (`watchtower.md` 2.5, 12)
- **OI-24** (part F4; 1.0.0? yes (rows 20, 26)) — missing cells (0): none; defined-with-gap cells (13): MS5×E12, MS9×E12, MS10×E12, FS1×E12, FS2×E12, FS3×E12, LS1×E12, LS2×E12, CS3×E12, CS6×E12, CS9×E12, CS10×E12, TS6×E12.
  D+: the trusted view rules of `exit.md` 4.5-4.6 apply; burial from one possibly lying server and two servers run by one operator are open (rows 20, 26)
- **OI-25** (part the part named in each line; 1.0.0? yes) — missing cells (0): none; defined-with-gap cells (8): HS2×E2, HS3×E13, HS4×E2, HS4×E8, HS4×E11, TS1×E9, TS4×E9, CS9×E8.
  D+: the step timeout fails the attempt; understudies are named in `exit.md` C-3 but absent from `messages.md`, `journal.md` and `signing-round.md` (open point 13)
  D+: host funding slots are specified for INTERIM only (`exit.md` 6.8)
  D+: a member that never comes back is a free seat; free in 1.0 (row 7), the host's cost unbounded (open point 7)
  D+: the host's own tower is only SHOULD (H14); `W_host` is not yet a term (open point 37)
  D+: as HS4 x E8
  D+: a host-run tower under another key cannot be detected; stated limit (`watchtower.md` 7.3)
  D+: tower and host colluding: the threat-model rows are stale (`docs/design-2026-12/THREAT-MODEL-2.md`)
  D+: claims that need an unlock wait for it (`exit.md` X-3)
<!-- end generated -->

## 6. Changes from the path audit

Every mark changed from the audit's, and every row added. Unlisted cells keep the audit's mark (S → D).

**Rows added.**
- **MS13** (member in a chained leaf, 1.1.0): the audit's member inventory row 20 had no matrix row. Its E1 cell is **R** (1.0.0 refuses every proposal that would reach it); the rest are M.
- **TS7** (tower holding old-leaf-state or forward chain-step blobs): the audit's tower inventory rows 6 and 7.
- **LS1** (leaf kickoff on chain, output into the leaf unspent): the audit's factory inventory row 3, not in its matrix. It carries the new finding OI-18.
- **The audit's factory matrix is split** into factory (FS1 = F1, FS2 = F2, FS3 = F6, FS4 = F7, FS5 = F10) and leaf (LS2 = F3, LS3 = F4, LS4 = F8, LS5 = F9) rows. The audit's F5 (channel output spent by a commitment) becomes CS9 and CS10.
- **CS1 to CS11** (the channel): new. `spec/channel.md` draft 1 was not on `main` when the audit ran (the audit: "`channel.md` does not exist", citing `spec/exit.md:1183`).

**Cells raised because `channel.md` now answers them:** MS5×E1 and MS6×E1 (G → D, `channel.md` 9); HS4×E1 (G → D, `channel.md` 9); HS4×E10 (G → D, `channel.md` 10.4, the host's penalties). MS5×E9, MS6×E9, MS9×E9, MS10×E9 (G → D†: `channel.md` 10.3 defines the penalty, which row 209 still disputes).

**Cells lowered from G to M** (the audit said "not traced" or "design note only"): MS2×E8, MS3×E8 (OI-1); MS5×E4, MS6×E4, MS12×E4 (OI-2); MS7×E4, E7, E8, E10, E12, E13 and MS9×E13 (OI-4); MS7×E5 (OI-16); MS8×E7, MS11×E6, E7, E12, E13 (OI-5); MS11×E1 (OI-6); MS8×E12, MS6×E12 (OI-7); MS10×E11 (OI-8); HS1×E6, HS3×E6, HS5×E6 (OI-10); HS1×E12, HS3×E12, HS4×E12, HS5×E12, HS6×E12 (OI-7); HS3×E5 (OI-12); HS4×E5, HS5×E5 (OI-11); HS5×E1 (OI-13); TS2×E4, TS6×E4 (OI-2); TS2×E12 (OI-7); TS6×E6 (OI-17); FS1×E1, FS2×E1 (OI-13); FS3×E8 (OI-8); LS3×E4 (OI-19). The audit counted these as "specified with gaps"; none has a rule that says what the party does.

**Cells set to D† from G** (a rule exists; a detail is owed): the remaining audit G cells, each listed under OI-4, OI-5, OI-6, OI-8 or OI-17 to OI-25.

**Cells set to D from G:** MS2×E10 (the member's transitions on a withheld nonce or partial are defined, `signing-round.md` 7; the understudy gap is the host's, HS2×E2); MS3×E5 (the member's side of C-5 ends Dead, `exit.md` C-5; the H16 gap is the host's, HS3×E5); MS4×E13 (a zero balance needs no cross-factory rule); TS3×E8, TS4×E8, TS5×E8 (the loss is stated and bounded, `safety-rule.md` 11, `watchtower.md` 2.5: a stated outcome is a defined one).

**Cells set to R from S:** MS1×E9, MS2×E9, MS3×E9, TS1×E1 (the audit counted refusals as S).

**Totals compared.** The audit: 36 matrix states, 362 applicable cells, S 197, G 110, M 55. Here: 49 states, 494 applicable cells, D 337 (D† 74), R 10, M 147. The rise in M comes from the 11 new channel rows (22 M), the new 1.1.0 and leaf rows (MS13, TS7, LS1: 25 M), and the G cells lowered above.

## 7. Against the designer, per party

The designer writes no state machines; he describes transactions and who may sign them. Each row below is a point where a party's states rest on a designer statement, classified as `README.md` 6.

| # | Party | Point | Designer [D] | Ours | Class |
|---|---|---|---|---|---|
| S-1 | Member | A member signs only what it has rebuilt, and treats every other member as a possible sockpuppet | "it should assume that `A` is a sockpuppet of the LSP" (1242/1 line 261) | MS2 checks C1 to C13 stand alone | MATCH |
| S-2 | Member | The member never needs to act before E to be paid at least its capacity | "the LSP ***must*** initiate the unilateral exit itself" (1143/26 line 18) | MS9 waits; MS10 publishes payouts (`exit.md` 6.1 `payout`) | MATCH (spec); not coded |
| S-3 | Member | Payments in flight force an on-chain drop when time runs short | "participants ***MUST*** drop the construction onchain" (1143/16 line 140) | MS5, MS6 `go_on_chain_by` (`exit.md` 6.1 `payment_on_chain`) | MATCH |
| S-4 | Member | A restored member's leaf | silent on restores | LS1×E7 missing (OI-18) | GAP, [CRITICAL] T2-S1 |
| S-5 | Member, leaf | A buyer refuses a second spend of a used stock output | "simply refusing to sign for a transaction that spends an already-used liquidity stock UTXO" (1143/16 lines 123-124) | MS13×E1 refuses every sale in 1.0.0 | MATCH in effect; the 1.1.0 rule is GAP (OI-15) |
| S-6 | Host | The host forces silent members out before E and pays | "The LSP is thus obligated to publish *and pay for*" (1242/1 line 393) | HS5 from `host_spare_by` (`exit.md` H6) | MATCH (spec); not coded |
| S-7 | Host | After E the host has nothing | "without any funds going to the LSP" (1242/1 line 332) | HS6 (`exit.md` H20) | MATCH |
| S-8 | Host | A host that restores or loses data | silent | HS1 to HS6 × E7 missing (OI-9; rows 183, 224) | GAP |
| S-9 | Host | Laddering | "a ladder of term deposits in traditional finance" (1242/1 line 868) | HS8, FS4 missing (OI-14; row 137) | GAP, planned |
| S-10 | Host | Recovering through a timeout branch after a ladder rung ends | "recover the funds … via the timeout branch" (1242/1 line 868) | no timeout branch; HS5 forcing or friendly close (row 225) | UNCLEAR (row 225) |
| S-11 | Tower | Watching for revoked states | silent | TS1 to TS6 (`watchtower.md`); before Slice 2 (row 152) | GAP in the designer, closed by our tower; [CRITICAL] rows 156, 222 |
| S-12 | Factory | No host path on any shared output; payouts from E | "at each transaction output of the tree" (1242/1 line 351) | FS1 to FS3 (`exit.md` 3.1) | MATCH (spec); not coded (`core/tree/checks.c:373`) |
| S-13 | Factory | Cooperative exit by signing outputs over to the host | "an output controlled solely by the LSP" (1242/1 line 396) | FS1×E1, FS2×E1 missing (OI-13; row 220) | GAP, planned |
| S-14 | Leaf | Kickoff outputs carry no timeout branch | "the outputs of kickoff transactions do not need the timeout branch" (1242/1 line 692) | LS1: no payout on the leaf kickoff's output (rows 2d/Q1, 30) | MATCH; but see S-4 |
| S-15 | Leaf | Chained (not replaced) leaf states, each with its own payout | "the mechanism *chains* new state on top of old state" (1242/1 line 500); "redistributes that output to the clients" (line 802) | LS4, LS5 missing (OI-15); none in 1.0.0 (row 124) | DEVIATION in 1.0.0, deliberate (row 124); GAP for 1.1.0 (rows 181, 182) |
| S-16 | Leaf | Old state answered by poison or burn | "We can then \"poison\" the old state" (1242/1 line 202); "Call this the \"burn\" transaction" (1143/16 line 266) | LS5 missing; no old state exists in 1.0.0 (`exit.md` 1.1) | MATCH for 1.0.0 (nothing to poison); GAP for 1.1.0 (row 181) |
| S-17 | Channel | Poon-Dryja keeps the latest commitment | "Standard Poon-Dryja mechanisms then ensure that the LSP publishes its ***latest***" (1242/1 line 442) | CS5, CS10 (`channel.md` 9, 10) | MATCH |
| S-18 | Channel | Penalties as ladders of pre-signed rungs | silent | CS10 D† (row 209 against owner decision 3) | CONFLICT between our own decisions (row 209) |
| S-19 | Channel | Several fee rates for the client's commitment | "use multiple versions with various feerates" (1143/21 line 27) | one rate (owner decision 3; row 218) | CONFLICT, recorded (row 218) |

**Counts (19 points):** MATCH 10 (S-1, S-2, S-3, S-5, S-6, S-7, S-12, S-14, S-16, S-17), DEVIATION 1 (S-15), GAP 5 (S-4, S-8, S-9, S-11, S-13), CONFLICT 2 (S-18, S-19), UNCLEAR 1 (S-10). S-5 and S-16 also open 1.1.0 gaps, counted under OI-15, not again here.

**Trustlessness.** The cells where a member's money would rest on the host are: LS1×E7 and CS8×E9 (OI-18, new); MS11×E13 and CS8×E13 (factories joined after the backup, OI-5; `safety-rule.md` 11 already says so); and every M cell of MS13, LS4 and LS5, which 1.0.0 cannot reach because the member refuses to enter them (MS13×E1 R). No other missing cell makes a member depend on the host; most leave a party without a rule for a failure, and the conservative default (leave alone, or wait for E) protects the balance.

## 8. Decision rows

New in this part:

- `[CRITICAL] T2-S1 A restored member, the leaf kickoff on chain, and no payout on its output — designer: kickoff outputs "do not need the timeout branch" (1242/1 line 692); silent on restores — ours: no payout on the leaf kickoff's output into the leaf (owner decision 3 Q1; rows 2d, 30), protected by the member holding the leaf transaction fully signed before it acks (spec/exit.md 3.3, D2-13R); a factory joined after the last backup loses its held set on a restore (spec/safety-rule.md R7, 11), and backup blobs carry penalty data only (spec/watchtower.md 2.4); a restored wallet derives no old factory key (C12) — so once anyone has put the leaf kickoff on chain, the output into the leaf can be spent only by the leaf transaction the member no longer holds, or by the host and member's key path, and the member's capacity and balance depend on the host handing the transaction back — options: (a) the counting copy (row 151) also holds the member's held set for the factory (at least the signed leaf transaction, its payouts and the path), written and acknowledged before the member's first credit in that factory, and a copy counts only if it holds it; (b) restore a payout on that output (reverses Q1); (c) accept and state the loss — choice (a), fail closed: no credit in a factory until an independent copy holds its held set; it keeps Q1, adds no transaction, and uses the tower and folder already approved (row 151) — revisit if the held set is too large for tower quotas (spec/watchtower.md 11), then (b) — code: later, with the tower's backup blobs and the zero-balance gate (Slice 2, before any credit); spec: F5 and L2.`
- `[OPTIONS] T2-S2 Channel states have no names in the proto specs — designer: silent — ours: spec/channel.md describes behaviour by section, spec/local-api.md has no channel state enumeration (the audit's member row 9) — options: (a) name CS1 to CS11 as above in L3 and map them in X3 to the API; (b) leave the channel stateless in the docs — choice (a): the restore, freeze and failure rules (channel.md 12, 13) refer to states that otherwise exist only implicitly — revisit at L3's review — code: later (channel engine, Slice 2).`
- `[UNCLEAR] T2-S3 "Locked" during a creation round — designer: silent — ours: spec/signing-round.md 7 has no locked transition; LADDERING-DESIGN.md 6.1 says a locked member signs nothing — options: (a) lock = restart: secret nonces gone, Aborted if no partial was sent, else Unfinished; (b) block the lock until the round ends — choice (a), fail closed: it reuses the restart rule that already exists and never lets a locked wallet sign — revisit if laddering needs locked members to take part in rotations (row 150) — code: check later (Slice 2, the locked watcher, row 208); spec: F2.`
- `[OPTIONS] T2-S4 Mark G cells as defined-with-gap or missing — the path audit's G covered both — options: one mark; split — choice: split (D† and M, section 1.3), so that the open-item list counts only cells where no rule decides what a party does — revisit never — code: none.`

Existing rows these tables rest on (not restated): 2d/Q1, 7, 10, 14, 17, 20, 26, 30, 102, 124, 125, 126, 137, 151, 152, 154, 181, 182, 183, 184, 186, 187, 193, 206, 208, 209, 218, 219, 220, 221, 222, 224, 225.

## 9. Code changes this part asks for

Docs only: this part changes no code. What the tables show must change in code, and when:

| When | Change | Cells | Rows |
|---|---|---|---|
| **Before any credit (Slice 2), already planned** | The member's zero-balance gate, derived from the held tree, with an outcome test that blocks the first channel PR | MS4, CS2 (their R and D marks assume it) | 17, 102, 154, 223 |
| **Before any credit (Slice 2), new** | A counting copy holds the factory's held set before the first credit (T2-S1 option a) | LS1×E7, CS8×E9 | T2-S1, 151 |
| **With design 2 (piece B1, B2, C1 of `DESIGN-2-BUILD.md`), already planned** | Accept a design-2 tree (end height 0, payouts on every shared output, nSequence 1) through the full design-2 checks; today `core/tree/checks.c:373` refuses any payout and `:403` refuses E = 0 | MS2, MS3, FS1 to FS3 | 212, 213 |
| Later (Slice 2, locked watcher) | Locked wallet during a round behaves as a restart | MS2×E8, MS3×E8, CS1×E8 | T2-S3, 208 |
| Later (host track) | Host restore rules | HS×E7 | 183, 224 |

**No code change is needed now for safety:** today no member can hold a balance, because the member refuses any payout (`checks.c:373`) and no channel engine exists (`core/exit/include/gazpacho/exit_engine.h:216`).

## 10. Adversarial self-review

1. **Did any missing cell get hidden as D?** Each audit G was re-read and lowered to M unless a rule decides the party's action (section 6). Where I raised a cell (channel.md now exists), the section that answers it is named.
2. **Does any R rely on the host's code?** No: every R is a member or tower refusal (section 4). The host has no R cells; its guards are policy (row 102).
3. **Is the design-2 target presented as built?** No: the head says the tables describe the target, and the Sources column and section 9 say what the code does today.
4. **Owner decisions checked:** 1 (no balance under INTERIM: MS4, CS2); 3 (nSequence 1, no multiple rates: S-18, S-19); 3 Q1 (no leaf-kickoff payout: LS1, and T2-S1 keeps it); 3 Q4 (no key handover: no handover state exists); 9 (advanceless, K = 1: MS13, LS4); the backup decision (row 151: MS5, MS6, CS3, CS4); the tower before Slice 2 (row 152: TS rows); exit-fee R (row 193: D† cells of OI-20); laddering pulled forward (row 137: OI-14 is the largest 1.0.0 gap).
5. **Designer checked:** the inversion (1143/26; 1242/1 lines 332, 351, 383, 393, 442, 615), the kickoff output (line 692), chaining and redistribution (lines 500, 802), poison (line 202), burn (1143/16 line 266), the second-spend refusal (1143/16 lines 123-124), on-chain drop (1143/16 line 140), sockpuppets (1242/1 line 261), client fee rates (1143/21 line 27). Every quote was checked against the raw text fetched 2026-12-08.
6. **Granularity risk.** A class-level cell marked D may hide one event of the class without a rule. Mitigation: section 1.2's rule (D only if every event of the class reaching the state has one); the per-event tables are X3's job.
7. **Not done:** the audit's 94 paths are not re-audited here (they belong to X2 and L5); the per-cell sat accounting is not here (X2); `spec/local-api.md`'s user-visible states are not mapped (X3, T2-R2).
