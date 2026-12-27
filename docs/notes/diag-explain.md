# Diagnostics DG-2: the core explains each step, and the rule registry

Design note, draft 2, 2026-12-09. **Draft 1 reviewed once (revdg2: CHANGES, four Mediums, no High); draft 2 answers it (section 14, "Changes after review"). Draft 2 is not itself reviewed. No code.** It settles the form that `spec/diagnostics.md` (draft 4, PR #183) leaves open for DG-2 (its 15, "the core's step explanation", and 18 item 3, "the engines' rule registry … its form is DG-2's"), so that it can be reviewed before any engine is changed. It also designs the entry types that phase 2 (PR #188) left out, and DG-4's missing piece: keeping a timed choice across a restart.

Built on tentative owner decisions (2026-12-07, 2026-12-08); to be compared with the owner's final answers. The owner asked that diagnostics "catch everything"; the six completeness requirements are in `spec/diagnostics.md` 6.1 (C1 to C6). Paths and names refer to `main` at `bb12096` and to the branches of #183 (`diag-trace`) and #188 (`diag-build`).

Lane for the code this note leads to: **SAFE**. DG-2 touches every engine, the signing engine and the safety-rule checks included. Its one safety property is that **an explanation never changes a decision** (DG-R1); section 6.4's test proves it.

---

## Contents

0. Summary
1. What DG-2 must give
2. The rule registry
3. What an explanation holds
4. How it leaves the core
5. Engine by engine
6. Catching a rule that fires without an entry
7. Cost
8. The order to build it in
9. The entry types the build left out
10. DG-4: the timed choice across a restart
11. Spec changes this design makes, when built
12. Decisions
13. Open points

---

## 0. Summary

- **One registry of rules**, `spec/rules.md`: one row per normative requirement that an engine decides (a MUST or MUST NOT, or a labelled rule such as `safety-rule.md` C8 or `channel.md` CN-15), each with a permanent name (`tree.c1_duplicate_key`) and a permanent number. A generated header gives the core the numbers and one typed helper per rule. Names and numbers are never reused, renamed or deleted; a CI check compares the registry with `main`'s.
- **Every decision names its rule.** Each engine reports, for every step, the rule behind every action it lists, every input it refuses, drops or ignores, every wait, every gate it passes and every state change. The reports are plain numbers in a side list next to the action list. With diagnostic mode off the side list is absent and nothing is recorded.
- **Never a secret.** An explanation holds a rule number, a verdict, an engine area, a scope (mapped by the program to a local id, never written), at most one txid or outpoint, and at most four numbers whose kinds the registry declares. There is no byte-string field.
- **The wire reason never depends on the mode.** A rule's helper always returns its constant wire reason; only the record is skipped while off. The core's tests and one regtest scenario run with explanations off as well as on, and must behave identically (6.4).
- **A missing label never fails a step** in a release build: it is recorded as `rule: none`; test builds treat it as a bug (6.1).
- **Caught when missing**, five ways: the build (every action needs a rule; every existing decision code maps to one; `-Wswitch-enum`); a source check (no wire reason or drop outside a rule helper); test-build invariants counted per **decision point**, not per step (every scope or item an engine evaluates explained; every state change explained; every gate ran all its checks; every release behind its gate); a regtest test (every registered rule fired somewhere); and a spec check over every file of `spec/` (every MUST, must, never or refuse in normative text carries a rule tag or a stated reason for none).
- **Cheap**: about 120 bytes per record, a fixed side list of 512 records per step, one pointer test per decision when off.
- **Built smallest first**: the five missing entry types and DG-4, then the registry skeleton, then the tree checks (their codes exist), funding, the node, the lobby, signing and the safety gate, exit; channel, payment and tower bring their rows with their engines.

---

## 1. What DG-2 must give

| # | Need | Where it comes from |
|---|---|---|
| N1 | For every step: which rule produced each action, and which refused, dropped or ignored each input | `diagnostics.md` 5.3 (`engine.action.rule`, `engine.refused`); `superscalar.win` "log loudly, refuse the bad message" (`diagnostics.md` 14 D1) |
| N2 | State before and after, per engine and scope | `diagnostics.md` 5.3 `engine.state` |
| N3 | Rule ids stable across versions, one per spec requirement, shared by the trace and the documents | `diagnostics.md` 18 item 3; this job's brief |
| N4 | No I/O in the core; no change to `check-core-isolation.sh` | `diagnostics.md` 15 (DG-2); C1 |
| N5 | Nothing written, made or buffered with the mode off | DG-R2 |
| N6 | Never a secret, never a byte string, never free text | DG-R3, DG-R4 |
| N7 | Never an input; never blocks or fails a step | DG-R1, DG-R7 |
| N8 | A rule that fires without an entry is caught, by the build and by tests on real runs | C4, C5; the owner's "catch everything" |

---

## 2. The rule registry

### 2.1 What counts as a rule

A **rule** is one decision an engine makes for a reason a specification states: a check that refuses, a condition that lets an action out, a deadline that ends something, a limit that drops something. Each gets one row.

The brief says "one per spec MUST". The specs do not use MUST evenly: `exit.md` has 182, `watchtower.md` 76, `local-api.md` 60 (and 50 lower-case "must"), `channel.md` 38, `payment.md` 19, but `safety-rule.md` only 15 (and 29 "must"), because its rules are the labelled checks C1 to C13 and H1 to H22 with many sub-conditions each, and `signing-round.md` (3 MUST, 15 must) and `journal.md` (1 MUST, 16 must) mostly write "must" in lower case. So the unit is the **normative sentence, whatever its case** (6.7):

- **every normative sentence of every file in `spec/`** that says MUST, MUST NOT, must, must not, never, or refuse(s) (`safety-rule.md`, `signing-round.md`, `messages.md`, `exit.md`, `channel.md`, `payment.md`, `watchtower.md`, `terms.md`, `discovery.md`; `local-api.md`, whose command outcomes `core/node/api.c` decides; `journal.md`, whose "saved before" ordering is an engine decision, SAVE before SEND), and
- **every labelled rule or check** in them (C8's rows, H11, CN-15, BD4, WT-n …), split where one label has several independent refusals (C8 has 24 today, `GZ_CHK_C8_*`),

has either at least one rule row, or a tag saying why it has none (`norule: host duty, not ours to check`; `norule: the program's, not an engine's` with the port or program check that covers it). The specs wholly about the program and its ports (`transport.md`, `storage-encryption.md`, `PROTOCOL.md`) carry **one whole-file `norule`** with its reason and the checks that cover them (`diagnostics.md` 6.3's boundary checks, `check-tags.py`), so no file is out of scope silently. [UNCLEAR U1]

Decisions the engines make that no spec sentence states (the composite's counted drops, a stale chain report ignored) still get rows, with `Spec` naming the design note (`composite-node.md` 7.2) or the header (`engine.h`, "THE ENGINE RULE"). A row never lacks a source.

### 2.2 The row

`spec/rules.md` is one table per engine. Columns:

| Column | Meaning |
|---|---|
| `No.` | A permanent `u16`, from the engine's range (2.4). Never reused |
| `Name` | A permanent name, `<engine>.<name>` in lower case and `_`: `tree.c1_duplicate_key`, `safety.c10_busy`, `lobby.member_unready_watch_budget`, `funding.deadline_abandon`. It may begin with a spec label (`c8_`, `h11_`, `cn15_`), since labels are permanent by the specs' own practice; never a section number. Never renamed |
| `Engine`, `Side` | The engine; `member`, `host` or `both` |
| `Spec` | Where the requirement is written: `safety-rule.md C8 "Tree fee rate"`. Updated freely when a spec moves text |
| `Verdicts` | Which of 3.2's verdicts it may give (`acted`, `refused`, …) |
| `Wire` | The reason code it puts on the wire, if any: `round_abort 9`, `unready 4`, `leave 1`, `lobby_status 130`. One source: the generated helper returns it (6.2) |
| `Args` | Up to four named numbers and their kinds (3.3), and whether it carries a subject (`txid` or `outpoint`) |
| `Gate` | For a check that belongs to a gate (`tree.checks`, `safety.gate_nonce`, `safety.gate_partial`): the gate's name. A gate's `registered` count is the number of rows naming it, and nothing else (6.3 item 4) |
| `Reach` | How it is proved to fire (6.5): `regtest <scenario>`, `hostile <case>`, or `unit <test>` with a reason |
| `Since`, `Retired` | The release that added it; the release that retired it and the row that replaced it |

Example rows (illustrative, not the registry):

| No. | Name | Side | Spec | Verdicts | Wire | Args | Reach |
|---|---|---|---|---|---|---|---|
| 104 | `tree.c1_duplicate_key` | member | `safety-rule.md` C1 | refused | `round_abort 9` | — | hostile `dup-key` |
| 131 | `tree.c8_fee_floor` | member | `safety-rule.md` C8 "Tree fee rate" | refused | `round_abort 9` | `seen` fee, `floor` fee | regtest `slice1 refusing member` |
| 199 | `tree.checks` | member | `safety-rule.md` 3 | passed | — | `ran` count | regtest `slice1` |
| 157 | `tree.c10_busy` | member | `safety-rule.md` C10 | refused | `round_abort 6` | subject outpoint | hostile `c10-second-round` |
| 905 | `funding.live` | both | `exit.md` C11, `journal.md` `funding_status` 4 | state, acted | — | `height`, `depth` count; subject txid | regtest `slice1` |

### 2.3 Where it lives, and what is generated

The table in `spec/rules.md` is the one source. `tools/gen-rules.py` (standard library only) writes:

- `core/gazpacho/include/gazpacho/rules.h`: `enum gz_rule { GZ_RULE_NONE = 0, GZ_RULE_TREE_C1_DUPLICATE_KEY = 104, … }`; per rule, one `static inline` helper whose parameters are exactly its declared arguments (6.2); `gz_rule_wire_reason()`; `gz_rule_area()`. The core keeps no names (no strings it does not need).
- `program/diag_rules.c`: the name table for the writer and the reader (the `rule` field is an enumeration under `diagnostics.md` 4.1, written as its name), and each rule's argument names and kinds for the schema (appendix A, 5.10).

Both files are checked in, so a reviewer sees the diff. `tools/check-rules.py` regenerates them in CI and fails on any difference. [OPTIONS O2]

### 2.4 Numbers

| Range | Engine |
|---|---|
| 0 | `GZ_RULE_NONE`: never valid in a record; its presence is a failure (6.3) |
| 1–99 | `node`: the composite, routing, counted drops, timers, commands, discovery |
| 100–299 | `tree`: the tree checks (`core/tree/checks.c`) |
| 300–499 | `safety`: the safe-to-sign gate, member C-rules and host H-rules not inside the tree checks |
| 500–699 | `lobby` |
| 700–899 | `signing` |
| 900–1099 | `funding` |
| 1100–1399 | `exit` |
| 1400–1699 | `channel` (Slice 2) |
| 1700–1899 | `payment` (Slice 2) |
| 1900–2099 | `tower` (the first milestone) |
| 60000–65535 | test engines only (`core/node/test_engine.c`); refused by the writer outside a test build |

### 2.5 Stable across versions

1. A number or a name, once on `main`, is never reused for anything else, and never renamed.
2. A row is never deleted. A rule that ends gets `Retired <release>` and, when one replaces it, the replacement's name; readers of old traces still find it.
3. A rule's meaning may be narrowed or reworded with its spec; a change that would make an old trace mislead (a rule split in two, a check moved to the other side) makes new rows and retires the old.
4. `check-rules.py` compares the registry with `origin/main`'s and fails on a deleted row, a changed number or name, or a reused number. The comparison runs on every PR and in the merge queue.

---

## 3. What an explanation holds

### 3.1 The record

```c
/* One explanation (rules.h). Plain numbers; no pointer, no byte string. */
typedef struct {
    uint16_t rule;          /* gz_rule; never GZ_RULE_NONE */
    uint8_t  verdict;       /* gz_verdict (3.2) */
    uint8_t  n_args;        /* as the rule declares, 0..4 */
    uint16_t area;          /* the engine's journal area (engine.h) */
    uint16_t action;        /* 1 + the action's index in the list, or 0 */
    uint8_t  scope_kind;    /* 0 none, 1 lobby, 2 factory or round, 3 channel */
    uint8_t  subject_kind;  /* 0 none, 1 txid, 2 outpoint */
    uint8_t  scope[32];     /* the engine's scope: mapped to a local id, never written */
    gz_outpoint_t subject;  /* txid in hashing order; vout unused for a txid */
    uint32_t item;          /* the item within the scope the decision was about (an exit
                               step, an output, a watch, a seat), as visited (6.3); 0 none */
    uint64_t args[4];
} gz_explain_t;             /* 120 bytes on LP64 */
```

The program turns it into a trace entry (3.4). The `scope` bytes are a lobby or factory fingerprint the core already keys its slots by; the program maps them to `local-api.md` 7.3's local id and writes only that, or `null` (`diagnostics.md` 4.2: "never a fingerprint").

### 3.2 Verdicts

| Verdict | Means | Written as |
|---|---|---|
| `acted` | This rule is why action `action` is in the list | `engine.action.rule`, `.why` |
| `refused` | An input (message, command, chain report) was turned away; a refusal message or command outcome may follow as an action | `engine.refused` |
| `dropped` | An input was counted and dropped (the composite's `DROP_*`, a limit) | `engine.refused` with `what` as today and `dropped: true` |
| `ignored` | An input changes nothing by design (a stale report, a duplicate) | `engine.refused` with `ignored: true` |
| `waited` | The engine decided not yet (no synced tip, a deadline not reached, a batch unconfirmed) | `engine.wait` (new) |
| `passed` | A gate ran its checks and all passed; `args[0]` = how many ran | `engine.check` (new) |
| `state` | A scope's state moved; `args[0]` before, `args[1]` after, from the engine's declared state list | `engine.state` |

`ignored` and `waited` matter for "catch everything": without them a step that does nothing is indistinguishable from a step whose decision was lost (6.3).

### 3.3 Argument kinds

Each rule declares its arguments by name, from this closed list, all already kinds of `diagnostics.md` 8.2 (`program/diag_types.h`):

| Kind | For |
|---|---|
| `count` (`GZD_K_U64`) | Counts, indexes (seat, item, attempt, round number), limits |
| `sat`, `msat` | Amounts |
| `height` | Block heights and depths |
| `fee` (`GZD_K_FEE`) | Fees and fee rates (dropped from redacted exports) |
| `ms` | Durations and monotonic times |
| `wall_ms` | Deadlines on the wall clock |
| `enum` | A code from a list the registry names: a peer's declared reason, a GZ_DISCONNECT_* value, a funding state |

The subject is a txid or an outpoint, kinds the trace already has. **There is no argument kind for bytes, a script, a key, a nonce, a signature, a digest (a `round_id` or a tree digest included), a payment hash or text.** A rule needing to name a round uses its round number and attempt, as `diagnostics.md` 5.6.1 does for messages.

A `u64` could in principle carry eight bytes of a secret. Three things stop it: each row's arguments are reviewed with the spec change that adds it; the generated helpers take each argument as a named parameter, so a call site that passes a key's bytes is visible in review; and DG-T2's secret scan (8-byte windows of every secret) runs over every trace of every scenario.

### 3.4 Trace entries

`diagnostics.md` 5.3 already names `engine.action` (with `rule`, `why`), `engine.refused` and `engine.state`. DG-2 adds two types, both with `cause` = the step's `engine.step_end`, like the others:

| Type | Fields |
|---|---|
| `engine.check` | ids; `area`; `rule` (the gate); `ran` (checks run); `registered` (checks the registry lists for the gate) |
| `engine.wait` | ids; `area`; `rule`; the rule's declared arguments |

Every type of 5.3 gains `args` as the rule declares them (named fields, never a generic array), and `engine.step_end` gains `explained` (records), `explain_dropped` (6.6) and `unexplained` (actions with no `acted` record).

**Validated per rule, not per type** (DG-R3, DG-R11). Because the argument fields depend on the rule, the writer and the reader check each `engine.*` entry against the pair (type, `rule`): the rule's own argument names and kinds from `program/diag_rules.c`, and no others. A field another rule declares, but this one does not, makes the entry invalid. A type's allow-list is therefore never the union of every rule's fields. DG-T10 compares `diag_rules.c` with `spec/rules.md` both ways, and DG-T17 plants an entry carrying another rule's field and expects it dropped and counted.

---

## 4. How it leaves the core

### 4.1 A side list beside the action list [OPTIONS O1]

`gz_action_list_t` gains one pointer, `explain`, to a caller-provided `gz_explain_list_t` (records, capacity, count, `dropped`). The program sets it for every step while the mode is on, and leaves it `NULL` while off.

**Only the record is guarded; the reason never is** (revdg2 M1). Every generated helper of 6.2 has one shape:

```c
static inline uint16_t gz_x_tree_c8_fee_floor(gz_action_list_t *out, const uint8_t scope[32],
                                              uint64_t seen, uint64_t floor)
{
    if (out->explain) gz_x_put(out, GZ_RULE_TREE_C8_FEE_FLOOR, GZ_V_REFUSED, scope, seen, floor);
    return 9;   /* the row's Wire column: a constant, the same whatever the mode */
}
```

- The return value is the rule's **constant** wire reason (0 for a rule with none), written into the helper by the generator. It is computed before and apart from the record, so with `explain` `NULL` a peer gets exactly the reason it gets with the mode on.
- **A helper never returns a verdict.** The engine's own check decides whether to refuse; the helper is called after that decision, only to label it and to give the reason to send. `check-explain.py` (6.2 item 5) fails on a helper's return value used in a condition (`if`, `?:`, `while`, `&&`, `||`, `!`) or returned as an engine's result.
- `gen-rules.py`'s self-test calls every helper with `explain` `NULL` and set, and requires the same return value from both.

- **No I/O, no state.** The core writes into memory the caller gave, as it already does for actions; `check-core-isolation.sh` is unchanged.
- **Never fails a step** (DG-R7). A full side list counts `dropped` and returns. It is separate from the action arena, so an explanation can never take the room an action needs and turn a step into `GZ_ERR_NO_SPACE`.
- **Sized from the worst step.** `gz_engine_ops_t` gains `max_step_explain`, beside `max_step_actions`; the composite's static assertion (`composite.c`, `LIST_ACTIONS_NEEDED`) gains an explain twin, and `GZ_NODE_LIST_EXPLAIN` (proposed 512) must cover the sum.
- **Indexes kept true.** `gz_action_list_merge_saves` and the composite's `drop_action` (`handoff.c`) move actions; both renumber the `action` field of the records that name them, and a dropped action's `acted` record becomes `dropped` with the composite's rule. Unit tests cover both.
- **Reset with the list.** `gz_action_list_reset` empties it too. Held actions are handed out after the reset (`diagnostics.md` 4.3, the FIFO): the executor reads the side list at `submit()`, before the reset, and stores the rule with the held action's `engine.action` seq in the same FIFO.

### 4.2 The program

At `submit()` the executor (B1, B2) walks the side list once and writes, per record, the entry of 3.2, after `engine.step_end` and with the same `cause`. An action with no `acted` record is written with `rule: none`, which fails DG-T25 (6.3). The writer validates each record against the registry (number known, verdict allowed for the rule, argument count right, test range only in a test build) and writes a record that fails as `engine.explain_bad` with the rule number only; DG-T25 fails on any.

### 4.3 Mode off

With `explain` `NULL` the engines skip every record, so nothing is made or buffered (DG-R2). This is the production configuration once the build default is off (DG-O2, at launch), so it is tested as such: DG-T24 runs the core's tests both ways and DG-T26 runs a multi-process regtest scenario with the side list `NULL` (6.4).

---

## 5. Engine by engine

For each engine: the decisions it makes today, the vocabulary it already has, where the explanation goes, and its state list. Counts are from `main` at `bb12096`.

### 5.1 Tree checks (`core/tree/checks.c`)

- **Today:** `gz_chk_t`, `GZ_CHK_OK` and 57 rules (`GZ_CHK_C8A_*`, `GZ_CHK_C1_*`, `GZ_CHK_C7_*`, `GZ_CHK_C10_BUSY`, `GZ_CHK_C8_*`, …), the first rule that failed; `gz_tree_reason()` maps each to a wire reason; `gz_chk_name()` names it. The checks stop at the first failure. Several C8 rows (`SHAPE`, `FIXED_LEVELS`, `UNDERFUNDED`, `DUST`, `IMPORT_MINIMUM`) are decided inside `gz_tree_build` (`checks.c` 427-438), not by a check of their own.
- **DG-2:** one row per rule value. Rows 101 to 157 were numbered 100 upward in the enum's order and keep those numbers; later checks take the next free numbers (158 onward), whatever their enum value (register row 474, coordinator ruling (a), tentative). **C7's `NOT_MY_KEY` and `OTHER_TREE` and C10's `BUSY` are rows of this range only** (`tree.c7_not_my_key`, `tree.c7_other_tree`, `tree.c10_busy`): one requirement, one row, whichever path decides it (revdg2 L3). `gz_tree_reason()` becomes the generated `gz_rule_wire_reason()` (one source). The verdict `gz_tree_verdict_t.check` already reaches the signing engine; the engine that receives it writes `refused` with the rule, or `passed` with `tree.checks` and `ran` = the checks run.
- **The gate's count** (revdg2 L2). `tree.checks`' `registered` is the number of rows whose `Gate` is `tree.checks`; `GZ_CHK_CRYPTO` and `GZ_CHK_ARGUMENT` are failures, not checks, and have no `Gate`. `ran` is counted by the same helper that runs each check in `checks.c`, and `gz_tree_build` adds one for each row it decides when it returns success. **Per rule and per profile** (row 474, ruling (a)): the verdict records each rule run in a bitset of the tree range sized from the registry (`ran_rules`), so any number of checks fits; the gate has one profile per kind of tree a member signs (INTERIM, D2), each check row names the profiles that run it, `registered` is counted per profile, and `ran` is how many of that profile's registered checks are in the bitset. The gate's `passed` record carries the profile as its second argument. Because the checks stop at the first failure, `passed` (and so the comparison of `ran` with `registered`) is made only when every check passed; a check skipped by a later edit then shows as `ran < registered` (6.3).
- **State:** none of its own.

### 5.2 The safe-to-sign gate (`safety-rule.md`; `core/node/signslot.c`, `core/signing/signing.c`)

- **Today:** the checks outside the tree module are C7's record-before-release and watch budget (`gz_sg_may_take`, reason 129, `watch_dropped`, `watch_budget_full`), C11 (funding live), C12 (restore epoch, reason 12), H11's member check (reason 6), BD4 (reason 12), the abandonment rule (reason 129, `unready` 4). C10 and C7's key and tree checks are the tree module's (5.1).
- **DG-2:** a row per check; two gates, `safety.gate_nonce` (before the member's nonces leave) and `safety.gate_partial` (before its partial signatures leave), each a `passed` record with `ran`. The **release** itself is an `acted` record on the SEND of `round_nonces` and of the partial signatures, rule `signing.release_nonces` and `signing.release_partials`. These are the most important positive decisions the wallet makes and today leave no reason anywhere. The host's H-rules (H1, H2, H8, H11, H12, H13, H21) are host-side rows in the same range.
- **State:** the creation round's states of `safety-rule.md` 2 (Active, Unfinished, Complete, Awaiting funding, Abandoned, Dead, Live, Aborted).

### 5.3 Lobby (`core/lobby/member.c`, `host.c`, `act.c`; `core/node/lobbyslot.c`)

- **Today:** `unready` reasons (1 to 4), `leave` reasons, `lobby_status` reasons (130 among them), `slot_closed` reasons (`GZ_LS_CLOSED_STALE`), the host's start rule and seat choice, the member's fit check (its conditions against the terms), the joins it refuses (`lobby_limit_reached`, `own_lobby`).
- **DG-2:** one row per reason value per message (`lobby.member_unready_watch_budget`, wire `unready 4`), one per fit-check condition (so "a member whose conditions are not met is seen to refuse" names which condition, the Slice 1 demonstration), and `acted` rows for the host's start, choice of seats and `lobby_status` changes. `send_reason()` in `member.c` takes a rule instead of a number; the wire reason comes from the rule (6.2).
- **State:** `messages.md` lobby states 0 to 7 and seat states 0 to 7 (already in `view.h`: `GZ_VLB_STAGE`, `GZ_VSEAT_*`).

### 5.4 Signing (`core/signing/`, `core/node/signslot.c`)

- **Today:** the `round_id` table of `messages.md` 7.2 (reasons 2, 3, 6, 11, 12), the nonce and partial-signature checks (reason 5), the host's abort and new attempt (reason 4), the step deadlines, the restart rule (never contribute again to a saved `round_id`).
- **DG-2:** a row per table row and per abort reason on each side; `waited` for a tier's nonces or partial signatures still missing at a step; `acted` for each message the round sends.
- **State:** `signing-round.md` 7's round states.

### 5.5 Funding (`core/funding/`)

- **Today:** `gz_fund_report_kind_t` (live, dead, abandoned, funded late), `gz_fund_scope_t`, `gz_fund_funds_t` (`funds_short`, unknown), the speed-up choice, the funding deadline, the decision to broadcast and to spend back (H21).
- **DG-2:** a row per report kind and per refusal; `waited` while a watch is unsynced or the tip is not synced (`action.h` WATCHES: an engine deciding on the absence of a fact waits); `acted` for each broadcast, spend-back and watch.
- **State:** `funding_status` 1 to 8 (`journal.md` 9), already a closed list.

### 5.6 Exit (`core/exit/exit_engine.c`)

- **Today:** `gz_xe_plan_err_t` (7 values) and `gz_xe_pv_err_t` (6), the spend classes of `exit.md` 8 (S1 to S6) when a spend is seen, the choice of each step to publish, the fee child, `chain_in_doubt`.
- **DG-2:** a row per error value (mapped by exhaustive switch, 6.2), per spend class, per publish and fee decision; `waited` for `chain_in_doubt`. `exit.md`'s 182 MUSTs are the largest tagging job (6.7); most are rows of the exit engine, some are the host's or the tower's.
- **State:** the exit plan's states (`exit.md` 3.4 records `exit_plan` to `exit_ended`).

### 5.7 The node and the composite (`core/node/`)

- **Today:** 12 counted drops (`DROP_LINK`, `DROP_REBIND`, `DROP_UNCONNECTED`, …), routing (`route.c`, `RT_REFUSE`), timers, the command outcomes of `api.c` (`command.h` ranges for lobby, funding, node), discovery, the bracket checks (`GZ_ERR_BUG`, already `engine.error`).
- **DG-2:** a row per drop and per command outcome; `ignored` for the reports the engines no longer need (`action.h`: "an engine must ignore reports it no longer needs"). The composite also carries the two test-build invariants of 6.3.
- **State:** the pause (`GZ_PAUSE_*`), the gates (`GZ_GATE_*`).

### 5.8 Channel and payment (Slice 2), tower (the first milestone)

Not on `main` yet; their specs are (`channel.md`; `payment.md`; `watchtower.md`). **Registry first:** each engine's first PR brings its rows, tags its spec's MUSTs (6.7) and is explained from its first commit; no engine is ever added unexplained and fixed later. For the channel, the obvious rows are CN-2 (rebuild the script), CN-3a (never sign another outpoint under the key), CN-15 (the fee floor), the per-commitment secret check (CH-23) and every refusal of an update; for the tower, each blob accepted or refused and each penalty published (with `watcher.check` and `watcher.publish` of `diagnostics.md` 5.9).

---

## 6. Catching a rule that fires without an entry

Five layers. Each catches what the one before cannot.

### 6.1 The build: no action without a rule

`gz_action_list_add(list, action)` becomes `gz_action_list_add(list, action, rule)`, with `rule` of the generated type `gz_rule_t`. Every one of the 56 call sites in `core/` (test engines included) must be edited to compile. The rule goes into the side list only when it is present, so this costs nothing with the mode off.

**A missing label never fails a step in a release build** (revdg2 M2). A label is diagnostics; refusing the action for want of one would let a mapping slip stop a BROADCAST of the exit engine or, later, a penalty of the tower: a diagnostic changing a money decision (DG-R1, DG-R7). So:

- **At compile time**, `check-explain.py` (6.2 item 6) fails on `GZ_RULE_NONE` or a literal `0` as the rule at any call site, and on a rule held in a variable unless it comes from one of the generated mapping functions of the next paragraph. No correct call site can pass `NONE`.
- **At run time, in a release build**, `gz_action_list_add` accepts the action whatever its rule, and the record says `rule: none` (4.2), which fails DG-T25 and DG-T23 wherever a test sees it.
- **At run time, in a test build**, `GZ_RULE_NONE` is a bug: the composite returns `GZ_ERR_BUG` at the end of the step (6.3 item 2), as it does today for a broken worst-step bound.

The action is added to the list before the rule is looked at, so the add's result never depends on the rule.

Every existing decision code (`gz_chk_t`, the `DROP_*` values, `gz_xe_plan_err_t`, `gz_xe_pv_err_t`, `gz_fund_report_kind_t`, `gz_fund_funds_t`, and every reason value of `messages.md`) is mapped to a rule by one `switch` with every value and no `default`, under `-Wswitch-enum` and `GZ_WERROR`: a new code without a rule fails the build, the same device as `diagnostics.md` 6.4. These switches are the generated mapping functions (`gz_rule_of_chk()`, `gz_rule_of_drop()`, …).

### 6.2 A source check: no reason or drop outside a rule helper

Each rule has one generated helper, of the shape in 4.1: it records when `explain` is set and **always** returns the rule's constant wire reason. The wire reason comes only from the helper, so the reason a peer sees and the rule the trace names cannot differ. `tools/check-explain.py` (CI, required) fails on:

1. a literal wire reason in engine code outside `rules.h` (a `send_reason(m, KIND, 7, out)` with a number);
2. a counted drop, a refusal outcome or a state assignment for a declared state field (`m->lobby_state =`, `->state =` on the listed structures) outside a helper or a function the check's allow-list names;
3. a helper called with a rule of another engine's range;
4. a rule in `rules.h` that no code calls (dead row: retire it or reach it); rows marked `Retired` are exempt;
5. a helper's return value used in a condition or returned as an engine's result (4.1: a helper gives a reason, never a verdict);
6. `GZ_RULE_NONE` or a literal `0` passed as a rule, or a rule in a variable that does not come from a generated mapping function (6.1);
7. a function the registry lists as a **decision function** of an explained engine (6.3 item 1) whose first statement is not `gz_x_visit`.

A self-test plants each and expects failure.

### 6.3 Test-build invariants: every step explained (DG-T25)

The composite checks, in test builds only (as it checks worst steps and bracket adjacency today, `engine.h`), and returns `GZ_ERR_BUG` on any failure:

1. **Every decision point says something** (revdg2 M4). A step can decide many things: a chain report or a timer reaching several factories, the exit engine choosing among several steps or outputs, the funding engine going over several watches. Counting per step would let one of those decisions vanish while another is recorded. So the unit is the **decision point**: each engine calls `gz_x_visit(out, area, scope, item)` wherever it evaluates one scope or one item (the registry lists, per explained engine, the decision functions that must begin with it, 6.2 item 7; loops over scopes and items call it per pass). In test builds it appends (area, scope, item) to a visit list beside the side list; in release builds it compiles to nothing. At the end of the step, **every visited (area, scope, item) must have at least one record with that area, scope and item**: an action's `acted`, a `refused`, `dropped`, `ignored`, `waited`, `passed` or `state`. An early `return` or `continue` that decides "not now" or "not this one" without a record fails. This applies to engines whose area is marked explained (per area, so engines can be converted one at a time, 8). A step with no visit and no record fails as well.
2. **Every action has its rule.** `acted` records equal actions, index for index, and none is `GZ_RULE_NONE` (6.1).
3. **Every state change is explained.** The composite builds the engine's view object (`view.h`) before and after the step, in test builds; a stage, seat or funding state that changed without a `state` record with those values fails.
4. **Every gate ran every check.** A `passed` record's `ran` equals the gate's `registered` count, the rows whose `Gate` names it (2.2, 5.1); for a gate with profiles, the rows naming the profile the record carries, and a record with no known profile never passes.
5. **No dropped explanation.** `dropped` is 0.
6. **Every release is behind its gate** (revdg2 L1). Every SEND of `round_nonces` has, in the same step and scope, a `safety.gate_nonce` `passed` record with `ran` equal to `registered`, and every SEND of partial signatures the same with `safety.gate_partial`. The wallet's most important positive decision cannot leave without the record that it was checked.

**Test builds set the side list by default, but not always** (revdg2 M1). A test-build switch (`explain_off` in the core's test harness; `--test-explain=off` for `gazpacho-test`) leaves it `NULL`, as a release build with the mode off does, and turns these six invariants off for that run, since they need the records. DG-T24 and DG-T26 use it.

### 6.4 Never an input

**DG-T24.** Every unit test of `tests/core`, `tests/lobby`, `tests/signing`, `tests/funding`, `tests/exit`, `tests/node` and `tests/tree`, and the fuzzers' corpora, run twice: once with the side list set, once with `explain` **`NULL`** (the switch of 6.3, invariants off). The action lists (kinds, payload bytes, order: so every wire reason inside a SEND), the journals and the return codes are equal byte for byte. Its mutants: a helper that changes `out` beyond the side list, and a helper that returns before its reason when `explain` is `NULL` (revdg2 M1's failure), must each fail it.

**DG-T26. The production configuration on a real run** (revdg2 M1). One multi-process regtest scenario, `tests/program/slice1.py` including its refusing member, runs twice with `gazpacho-test`: once explained, once with `--test-explain=off` on every process. Where the test build's fixed random source and clock make the run deterministic, the journals and every message frame of the transport's frame log (`diagnostics.md` 6.5) are equal byte for byte, apart from the trace. Where they cannot be made deterministic, the comparison is per link of the sequence of message kinds with every declared reason field exactly, per journal of the record types in order, and of the outcome (factory live, amounts paid, txids of the funding inputs chosen by the test). Either way, the refusing member's `round_abort` or `unready` carries the same reason in both runs. [UNCLEAR U6]

### 6.5 Proved on real runs: every rule fires

**DG-T23.** Over the traces of every multi-process regtest scenario (`tests/program/slice1.py`, `slice15.py`, `two_process.py`, `fund_late.py`, `host_funds.py`, …) and every hostile case (`tests/hostile`), with the mode on:

- every rule whose `Reach` is `regtest` or `hostile` appears at least once, in that scenario;
- every rule whose `Reach` is `unit <test>` fires in that unit test (run with the side list on), and its row says why no real run reaches it (a bug check, a damaged journal);
- **no rule has no reach**: a row the tests cannot make fire is a failure, not an exception (fail closed);
- every trace has `unexplained` 0 and `explain_dropped` 0 at every `step_end`.

The regtest runs are long, so the union is taken in the nightly deep checks (`deep-checks.yml`), from the traces each scenario keeps as an artefact; per PR, `check-rules.py` checks only that every `Reach` names a scenario or test that exists. DG-T23 is **required nightly**: it cannot gate the merge queue, so a failure opens a blocking issue that stops the next SAFE merge of the engine it names until fixed.

**DG-T28** plants, per engine, a removed helper call (a refusal with no record) and expects DG-T23 or 6.3 to fail. It also plants, in a step with several decision points, a removed `waited` and a removed `ignored` record: a chain report reaching two factories of which only one is recorded; an exit step over several outputs with one passed over silently; a funding tip over several watches with one waiting unrecorded. Each must fail 6.3 item 1. The mutants of the changed lines (the SAFE gates) include every `return` and `continue` in an explained engine's decision functions.

**DG-T27** is the self-test of the registry checks: `check-rules.py` fails on a deleted row, a renumbered or renamed row, a reused number, an untagged normative sentence of each kind (6.7) and a tag naming no row; `check-explain.py` on each planted case of 6.2.

### 6.6 What is not caught, said

- A decision made inside a third-party library (`core/superscalar`, libsecp256k1) is explained by the engine that called it, by the outcome it acted on (`diagnostics.md` 7).
- A wrong rule named for a right decision passes 6.1 to 6.5. Review of the call site, and the scenario tests that assert which rule a refusal names (`slice1`'s refusing member must name `tree.c8_*` or the fit-check row), are the defence.
- A side list too small for a pathological step drops records, counted (`explain_dropped`), and fails the test invariants; in production it is a gap, said in the trace.
- A decision point the registry does not list as a decision function, and that no mutant reaches, can still decide silently; 6.2 item 7 and DG-T28 shrink this, review closes it.

### 6.7 Every spec requirement has a rule: the spec tags

`tools/check-rules.py` reads **every file in `spec/`** (revdg2 M3). In each, every normative sentence must carry a tag, `[rule: tree.c8_fee_floor]` (several allowed) or `[norule: <reason>]`. A sentence is normative if it contains, in either case, MUST, MUST NOT, must, must not, never, or refuse, refuses or refused, and it is not in a section the check skips: the change logs (headings beginning "Changes"), quotations of other documents (lines in `>` or text in double quotes attributed to a source), and the rationale paragraphs a spec marks as such. Every labelled rule (C8's rows, H11, CN-15, WT-n …) must carry a tag as well. A file wholly about the program carries one `[norule-file: <reason>]` at its top (2.1), which stands for its sentences. The check fails on an untagged normative sentence, a tag naming no row, and a row whose `Spec` names no tagged text. The handbook build shows the tags as small links to `spec/rules.md`. [OPTIONS O5]

Words like "never" and "refuse" also appear in descriptive text; such a sentence is tagged `[norule: descriptive]`, which a reviewer can see and challenge. That is cheaper and safer than a checker that guesses.

Tagging is the largest one-off job (about 450 MUSTs and 270 lower-case "must"s across `spec/`, plus the "never" and "refuse" sentences and the labelled rules). It is done engine by engine with each build piece (8), and the check runs in `--report` mode until the last piece, as `check-tags.py` did. [OPTIONS O11]

---

## 7. Cost

| What | Cost |
|---|---|
| Memory | One side list per node: 512 × 120 bytes = 60 KiB (and, in test builds only, a visit list of the same count), fixed, made at start, beside the action list's arena. Phones (later) can halve it with the worst-step bound |
| Time, mode off | One pointer test per decision; the rule argument to `gz_action_list_add` is a register. Not measurable against a step |
| Time, mode on | One 120-byte write per decision, then the program's walk at `submit()`. A proposal's tree check is one `passed` record, not 57. OFF costs nothing (DG-T6a, required); on, measured on end-to-end work nightly (DG-T6b; `spec/diagnostics.md` 10.4) |
| Trace volume | About 1 to 5 more entries per step; a signing round's few hundred entries grow by about a third. Within the 500 MiB cap |
| Code | Core: `rules.h` generated (about 2,000 lines for 300 rows), about 60 lines of side-list code, and one edited line per decision site (several hundred). Program: about 300 lines (the walk, validation, `engine.check`, `engine.wait`). Tools: `gen-rules.py`, `check-rules.py`, `check-explain.py`, about 700 lines with self-tests |
| Registry | About 300 rows for the engines on `main`; channel, payment and tower add perhaps 250 |
| Review | Each piece is SAFE lane, because it touches every engine; the safety argument is narrow (DG-T24: identical behaviour), so a review checks the rows and the call sites, not the decisions |
| CI | `check-rules.py` and `check-explain.py` run in seconds. DG-T23 adds no chain run: it reads traces the scenarios already make, nightly. DG-T26 adds one second run of `slice1.py` (explanations off), nightly; DG-T24 doubles the core's unit tests, which take seconds |

---

## 8. The order to build it in

Smallest first; each piece is one commit of one PR, with its tests asserting outcomes. The first six do not need the registry and can be built at once.

| # | Piece | Size | Needs | Tests |
|---|---|---|---|---|
| 1 | `clock.jump` (9.4) | S | — | a wall jump of +1 h makes one entry with `wall_delta_ms` ≈ 3,600,000; a 1 s step makes none |
| 2 | `program.kdf` (9.2) | S | — | each outcome planted (helper killed, refused memory, timed out) gives that `outcome` |
| 3 | `signer.request`, `signer.answer` (9.5) | S | — | a sweep's calls appear once each, with `outcome` and `why` |
| 4 | `journal.failure` (9.1) | S | — | each stage failed by the test faults gives one entry with that `stage`, then `runner.drop storage_broken` caused by it |
| 5 | `program.recovery` (9.3) | S | — | each planted finding gives one entry with that `found` |
| 6 | DG-4: the timed choice kept (10) | M | a node command and record | a timed on survives a restart until its `until`; an off clears it; the clock-back case ends it |
| 7 | X0: the skeleton | M | — | `rules.md` with the `node` rows only, the generators, `check-rules.py` (report mode), the side list, `gz_x_visit` and the visit list, the test-build switch for `explain` off, the new `gz_action_list_add` with M2's release and test split, every call site on `node.unexplained_legacy` (a rule that 6.3 does not yet enforce), `engine.check`, `engine.wait`, DG-T24, DG-T27 |
| 8 | X1: tree checks | S | X0 | the 58 rows and `tree.checks`; every `GZ_CHK_*` planted in `tests/tree` names its rule; area explained |
| 9 | X2: funding | M | X0 | rows, states, waits; area explained; `fund_late.py` names `funding.funded_late` |
| 10 | X3: node and composite | M | X0 | drops, commands, ignores; invariants 6.3 on for `node` |
| 11 | X4: lobby | M | X0 | the refusing member names its condition; area explained |
| 12 | X5: signing and the safe-to-sign gate | L | X1 | the release rules, the gates' `ran`, every abort reason; area explained |
| 13 | X6: exit | L | X0 | plan and preview errors, spend classes, publish decisions; its decision functions listed and visited (6.3 item 1); area explained |
| 14 | X7: DG-T23 required nightly, DG-T26, tags complete for every file of `spec/` | M | X1–X6 | `node.unexplained_legacy` retired; `check-rules.py` out of report mode; DG-T28's plants |
| — | channel, payment, tower | with each engine | X7 | registry first (5.8) |

Pieces 1 to 6 are independent of DG-2 and of each other; 7 to 14 form one dependent stack and go as one PR, one commit per piece.

---

## 9. The entry types the build left out

PR #188 lists them as not built (`diag_check_schema` fails when one is built until it is removed from its list). Each design below keeps `diagnostics.md` 5's field list; what is new is where the hook goes and how it is tested.

### 9.1 `journal.failure`

- **Fields** (5.4): `stage` (`append`, `sync`, `mark`, `guard`, `bundle`, `penalty`, `cut`); `why` (the journal library's error name, from the generated list, and `errno_name` where the OS gave one); `poisoned` (the store refuses every later save).
- **Where:** one place, `do_save()`'s failure branch (B14), which already decides the store is broken; the store keeps the failing stage in its last-error state (set by `store_journal.c` at each stage), so the entry knows it without new calls. The guard, bundle and penalty writes go through their own callers in the program: each failure path calls the same function. `cause` = the `journal.batch` (or the `program.*` or `api.request` for a guard written outside a batch).
- **Test:** the test build's fault points (`faults.c`, `store_powercut.c`) fail each stage in turn: exactly one `journal.failure` with that `stage`, `poisoned` as the store says, followed by `runner.drop` with `why: storage_broken` whose chain leads back to it; the journal file has no batch beyond the failure.

### 9.2 `program.kdf`

- **Fields** (5.9): `outcome` (`ok`, `crashed`, `no_memory`, `no_answer`); `ms`.
- **Where** [OPTIONS O7]: in the program, around the one call that runs the helper (the unlock and the fresh sign-in, `store_unlock.c`; set-up and passphrase change), not inside `ports/storage/crypto/sc_kdf.c`, which stays free of diagnostics like every port library. The library's result must tell the four outcomes apart (the helper killed by a signal, its own out-of-memory exit code, the wait timing out in `waitpid`); where it does not today, it gains result codes, in the same piece. `cause` = `program.unlock` or the `api.request`.
- **Never** the passphrase, the salt or the key, by kind: the type has no field that could hold them.
- **Test:** a test-build switch makes the helper crash, exit with the memory code, or sleep past the limit: each gives its `outcome`; a normal unlock gives `ok` with `ms` > 0.

### 9.3 `program.recovery`

- **Fields** (5.9): `found` (`torn_tail`, `restore_marker`, `bundle_newer`, `penalty_file_short`, `setup_marker`, `node_rebuilt`); `why`.
- **Where:** at each place the start finds one: the journal scan's cut of a torn tail (`journal.start` already counts `torn_tail_cut_bytes`; this says the start acted on it), the restore marker and the set-up marker in `store_journal.c` and `store_unlock.c`, the node rebuilt from the journal (`main.c`). `bundle_newer` and `penalty_file_short` belong to the exit bundle and the tower's penalty file (the first milestone) and are written when those exist. One entry per finding per start, `cause` = `program.start`.
- **Test:** a journal cut mid-batch, a restore marker left, a set-up marker left: one entry each, with the `found` value, and none on a clean start.

### 9.4 `clock.jump`

- **Fields** (5.9): `wall_delta_ms` (signed: how far the wall clock moved beyond the monotonic clock between two reads).
- **Every wall-clock read through one function first** (revdg2 L5). Today several program reads bypass `gzp_wall_ms`: on `diag-build`, `main.c` 252, `store_journal.c` 507, `store_unlock.c` 613, 622 and 1017 (the unlock path, where 10.3's check runs), `api_calls.c` 380 (`time(NULL)`) and `diag.c` 34. The piece moves each onto `gzp_wall_ms`, except the trace writer's own timestamp read, which stays direct so that recording a jump cannot recurse. `check-diag-io.sh` gains the symbol rule: `time`, `gettimeofday` and `clock_gettime` appear only in `options.c` (the clock helpers) and the writer's object, each named in `diag-io-allowed.txt`; DG-T15 plants a `time(NULL)` elsewhere and expects failure.
- **Where** [OPTIONS O8]: in `gzp_wall_ms` (`options.c`), which every program wall-clock read then goes through: it keeps the last pair (wall, monotonic) under a small mutex (it is called from several threads; it is not hot), and when the two differ by more than 2 s it makes one entry. At most one entry per 60 s, with a `suppressed` count, so a clock that keeps jumping cannot fill the trace.
- **Why it matters here:** DG-4's time limit (10) and every wall-clock deadline in the API depend on the wall clock; this entry tells a reader why a timed on ended early or a deadline moved.
- **Test:** the test build's clock override moves the wall clock +1 h and −1 h: one entry each with the delta; a 1 s step and ordinary drift make none; 100 jumps within a minute make one entry and `suppressed` 99.

### 9.5 `signer.request` and `signer.answer`

- **Fields** (5.9): the `gz_sg_*` call (`op`, from the generated prototype list), `key_role`, `kind`, `tag` (a registered tag name, `PROTOCOL.md` 8.2), `round`, `item`; `outcome`, `why` (`gz_sg_err_t` name), `duration_us`. Never a signature, nonce, digest or key.
- **Where:** today only `program/sweep.c` calls the signer library. A single program file `program/diag_signer.c` gives one traced wrapper per `gz_sg_*` prototype, generated from the signer header; `check-diag-hooks.sh` fails on a `gz_sg_*` call in `program/` outside it, and `check-diag-coverage.py` on a prototype with no wrapper (C4). When the signer migration replaces the key port with `gz_sg_*` (`docs/notes/signer.md`), the core's calls arrive through the same wrappers. `cause` = the step or the sweep's own root.
- **Test:** a sweep on regtest: one request and one answer per call, equal in number to a test-build counter inside the signer library; a refused call (wrong tag) gives its `why`.

### 9.6 Not in the brief, for completeness

`watcher.check` and `watcher.publish` (the first milestone, the locked watcher) come with the watcher. The missing **fields** PR #188 lists (`journal.batch` `sync_us` and others) are each a line or two where the value already exists, except `chain.broadcast`'s fee, which needs the builder to pass it with the request; they are blanks to fill, not designs.

---

## 10. DG-4: the timed choice across a restart

### 10.1 The gap

`diagnostics.md` 3.1, rule 2: a timed choice (1 h, 24 h) whose `until` has not passed decides at start, "from the journal (once unlocked)". PR #188 keeps it in memory only, so a restart ends it (`[DEVIATION] Timed choice not kept across a restart`). That fails toward off, which is safe, but loses traces exactly when a person turned the mode on to catch a problem that spans a restart.

### 10.2 Where it is kept [OPTIONS O6]

A new record in the Local API area, `diag_mode`, written by the node's API part (`core/node/api.c`) on a new command, as every other `local-api.md` 7.5 row is:

| Field | Kind |
|---|---|
| 2 | `state` (`u8`): 0 cleared, 1 timed on |
| 4 | `set_at_ms` (`u64`, wall clock when chosen) |
| 6 | `until_ms` (`u64`, wall clock) |
| 8 | `duration_ms` (`u64`, 3,600,000 or 86,400,000) |
| 10 | `incarnation` (`u64`): the incarnation that wrote it (revdg2 L4) |

- **Type `0x000d0027`, odd** [DEVIATION D1]: an older program that does not know it skips it and uses its build default, which is the fail-toward-off the rule wants. Every other record of the area is even, because misreading any of them changes what the node signs or shows; misreading this one changes only whether a record is kept on the device.
- **The command** `GZ_CMD_DIAG_MODE` (node range) carries the five values; the program computes them, since the clock is the program's. `PATCH /api/v1/settings/diagnostics` answers after the batch is confirmed, as 7.5 requires.
- **Turning off, or on until restart,** writes `state` 0, so an older timed choice cannot return at the next start. A timed choice that simply ends writes nothing: the check below ends it at the next start.
- **Refreshed at every start while it stands** (revdg2 L4). After the check of 10.3 keeps a timed choice, the program sends the command again with the same `set_at_ms`, `until_ms` and `duration_ms` and the new incarnation, so the latest record always names the last start by a program that knows it. One small batch per start, only while a timed choice stands.
- **At start**, after the load, the node's API part sends the last `diag_mode` record to the program as a view object (`NOTIFY`), before the node connects to anyone; the program applies 3.1. The engines never read it for any decision (DG-R1 is about the trace; this is a setting, and still no engine uses it).

### 10.3 The check at start (fail toward off)

At unlock, with `now` the wall clock:

1. `state` 0, or `now` ≥ `until_ms`: no timed choice; the build default decides (rule 3).
2. The record's `incarnation` is not exactly one below this start's: **ignored**, the build default decides. Some start in between was made by a program that does not know the record (an older version after a downgrade, which skips the odd type, may have been told "off" only in memory), or crashed before its refresh, or the journal was restored. Ignoring it fails toward off: a person who turned diagnostics off on an older program and upgrades again is not recorded against that choice (revdg2 L4).
3. `now` < `set_at_ms` (the clock is behind the moment of choosing): **off**, `diag.mode` with `why: time_limit`. The record cannot be trusted to bound the time left.
4. Otherwise on, source `person`, until the earlier of `until_ms` on the wall clock and `min(until_ms − now, duration_ms)` of monotonic time from now, checked every 60 s as today.

So a wall clock moved back after the choice can extend the time on by at most how far it moved back within the window, and never past `duration_ms` per start; a clock moved forward ends it early. `clock.jump` (9.4) records either. [UNCLEAR U3]

**The bound actually given, stated** (revdg2 L6). The limit holds per start, not in total: someone who sets the device's wall clock back to just after `set_at_ms` before each start gets up to `duration_ms` again at every start, without end. That someone controls the device and could turn the mode on anyway, so it is accepted; but DG-T5's wording ("a timed on ends at 60 min whatever the wall clock does") holds only within one run, and the spec must say so. Section 11 changes DG-T5 to "within one run, a timed on ends at its duration whatever the wall clock does; across restarts it ends at `until` on the wall clock, and at most `duration` after each start", and adds the case to `diagnostics.md` 7.

Before unlock nothing can be read from the journal; until `diag.gzk` (the first milestone, KB) exists, the build default decides until unlock, and the timed choice from then. With the build default on (development), nothing is lost; with it off (at launch), a locked period after a restart is not recorded, which fails toward off and is said in `diagnostics.md` 7.

A timed choice made by the **command line** (`--diagnostics=1h`) is for its run only and is not saved. [UNCLEAR U4]

### 10.4 The rest of DG-4 PR #188 lists

`cap_bytes` and `keep_days` kept (they belong to the first-milestone `settings` record; until then the defaults, said in the `GET`); `settings_changed` activity entries (one per `PATCH` that changes the mode, `params.scope = "diagnostics"`, saved in the same batch as `diag_mode`); `/about` `diagnostics_default` (with the first-milestone route); `oldest_at` (the oldest segment's first `t_ms`, from the reader's index); `based_on_version` (the version of the last `diag_mode` record, checked as every other scope does).

### 10.5 Tests (DG-T5, extended)

A timed 1 h on, a restart 10 minutes later: on after unlock, ending 50 minutes later within 60 s; a restart after `until`: off (build default off in that test); an off and a restart: the timed choice does not return; the wall clock set back an hour before the restart: off with `time_limit`; a journal with `diag_mode` read by a program built without it: starts, mode from its build default; a timed on, a start by a program without `diag_mode` (simulated by a start that skips the refresh), then a start by one with it before `until`: the record is ignored and the build default decides; a restore from a backup holding a timed on: ignored.

---

## 11. Spec changes this design makes, when built

None is made by this note. With the pieces of 8:

- `spec/rules.md`: new (X0), its rows with each piece.
- `spec/diagnostics.md`: 5.3 gains `engine.check`, `engine.wait`, `engine.explain_bad` (4.2), the `args` of each type validated per rule (3.4), and `step_end`'s `explained`, `explain_dropped`, `unexplained`; 15's DG-2 row points here; 16 gains DG-T23 to DG-T28, and DG-T5's wording changes as 10.3 says; 7 gains the per-start bound of the time limit (10.3) and the downgrade case (10.3 step 2); 6.4's stability check extends to every generated `why` list (12, U2); 18 item 3 closes.
- Every file of `spec/`: the tags of 6.7, engine by engine; the whole-file `norule` of the three program specs.
- `spec/journal.md` 9.1 and `spec/local-api.md` 7.5: the `diag_mode` record (10.2).
- `spec/local-api.md` 20.5: the `PATCH` answers after the save.

---

## 12. Decisions

- `[OPTIONS O1] How explanations leave the core — diagnostics.md 15: "as data in the action list's arena; no I/O" — options: (a) a new action kind EXPLAIN in the list; (b) a side list beside the action list, set only while the mode is on; (c) a synchronous explain port the program wraps — choice (b): the spec's "data, no I/O" without (a)'s cost of every runner, executor and check learning a non-action kind and of explanations taking the action arena's room (a full arena would then fail a step: a diagnostic changing a decision); (c) is a call out per decision and gives the unit tests nothing to compare — revisit if the composite's worst-step bound makes the side list too large for phones.`
- `[OPTIONS O2] The registry's one source — options: the spec table, with the C header generated; the C header, with the table generated; both by hand, compared — choice: the spec table, because a rule is a spec requirement and is reviewed as one; the generated files are checked in and compared in CI — revisit if engine builders find editing the spec first slows them (the check gives the exact row to add).`
- `[OPTIONS O3] The form of an id — options: a number only (compact, opaque); a name only (readable, strings in the core); both — choice: both, permanent; the core carries the u16, the trace and the documents the name — revisit never; the stability rules of 2.5 hold either way.`
- `[OPTIONS O4] What is recorded — options: only the deciding rule; every check run, pass or fail; the deciding rule plus one passed record per gate with the count run — choice: the last: it shows that C1 to C13 ran without 57 entries per proposal, and the count catches a check silently skipped — revisit if a diagnosis needs which checks passed one by one (then a bitmap per gate, 8 bytes).`
- `[OPTIONS O5] How specs carry the tags — options: visible tags in the text; HTML comments; a column in the registry only — choice: visible tags, linked in the handbook, so a reader of the spec sees the rule a trace will name — revisit if reviewers find the specs harder to read (then comments, the check unchanged).`
- `[OPTIONS O6] Where DG-4 keeps the timed choice — options: (a) a node record in the Local API area through a command; (b) the 1.0.0 settings record brought forward; (c) a program file in diag/ — choice (a): local-api.md 7.5 puts API state in the journal; (b) would fix a format for every scope at once; (c) is a second store outside the journal's rules — revisit when the settings record is built (then diag_mode may become its diagnostics scope, with the odd type retired).`
- `[OPTIONS O7] Where program.kdf is recorded — options: inside sc_kdf.c; in the program around the call — choice: the program, so port libraries stay free of diagnostics; the library gains result codes if it cannot tell the outcomes apart — revisit if the KDF helper moves into the signer process.`
- `[OPTIONS O8] Where clock.jump is checked — options: in gzp_wall_ms on every read (the spec), under a mutex; once per main-loop turn — choice: every read, rate-limited to one entry a minute, so a jump seen by a deadline on any thread is recorded — revisit if gzp_wall_ms becomes hot.`
- `[OPTIONS O9] Which runs prove every rule fires — options: regtest only (the brief); regtest and hostile cases, with unit-test reach for rules no correct run can reach — choice: the latter, with every unit-only row giving its reason and no row allowed without reach (fail closed) — revisit if the hostile suite can reach a unit-only rule.`
- `[DEVIATION D1] diag_mode is an odd record type — journal.md 9.1: every record of the Local API area is even (must be understood) — options: even, so an older program refuses to start; odd, so it skips the record — choice: odd: skipping it fails toward off, the rule diagnostics.md 3.1 wants; nothing it holds changes what the node signs, publishes or shows — revisit if the record ever carries anything an engine decides by.`
- `[UNCLEAR U1] "One rule per spec MUST" — brief; specs use MUST unevenly and safety-rule.md's rules are labelled checks — choice: a row per MUST sentence and per labelled rule or independent refusal within one, or a norule tag with its reason — revisit if the owner meant MUST sentences only.`
- `[UNCLEAR U2] Rules outside the engines — the brief names eight engines; the program and ports also decide (chain-server agreement, transport limits, API refusals) — choice: they keep their why codes in their own entry types; the registry covers the core; but every generated why list (diagnostics.md 6.4) gets 2.5's stability rules, checked against main by check-diag-coverage.py (never renamed, never reused, never deleted, only retired), since chain agreement and API refusals shape money-relevant views (revdg2 L8) — revisit if a port decision needs a spec rule name in the trace.`
- `[UNCLEAR U3] A wall clock moved back within the timed window extends it — options: trust the wall clock with the set_at bound; keep a monotonic budget across restarts (not possible without a trusted clock) — choice: the bound of 10.3 and clock.jump to show it; the cost is a longer record on the person's own device — revisit if the mode ever records more than this spec allows.`
- `[UNCLEAR U4] A command-line timed choice is not saved — diagnostics.md 3.1 says "as person" — choice: for its run only, failing toward off — revisit if people expect --diagnostics=24h to survive a restart.`
- `[UNCLEAR U5] Channel, payment and tower are not built — choice: registry first, each engine explained from its first commit — revisit never.`
- `[UNCLEAR U6] DG-T26 byte-for-byte on a real run — revdg2 M1 asks for journals and frames equal byte for byte between an explained run and one with explanations off; a multi-process regtest run draws keys and nonces and reads clocks — options: make slice1 deterministic under the test build's fixed random source and clock; compare normalised streams (message kinds with every reason field exact, record types in order, outcome) — choice: byte for byte where X0 can make the run deterministic, else the normalised comparison, in which the wire reasons M1 is about are still compared exactly — revisit when the test build has a fixed random source for every process.`
- `[OPTIONS O10] Ignoring a stale timed choice after a downgrade (revdg2 L4) — options: state the case as a limit; ignore the record unless written by the start just before this one, refreshed at each start — choice: the refresh and the incarnation check, failing toward off — revisit if refreshing costs a visible batch on slow disks.`
- `[OPTIONS O11] Lower-case normative words (revdg2 M3) — options: upper-case the normative "must" in signing-round, safety-rule and journal first; a checker that matches both cases plus never and refuse, with descriptive sentences tagged norule: descriptive — choice: the checker, because rewriting the safety specs' wording is a spec change of its own and would need their review; the visible norule tags let a reviewer challenge each exemption — revisit if the descriptive tags become noise (then the upper-casing, spec by spec).`

---

## 13. Open points

1. A re-check of draft 2 against revdg2, then the owner's answer on U1 and O9 (they set how much tagging and testing 6.5 and 6.7 need).
2. `GZ_NODE_LIST_EXPLAIN` (512 proposed) is checked against the engines' declared worst steps in X0; the true figure comes from the composite's sums.
3. The state lists per engine (5) are named in X0's schema; the channel's and the tower's come with their engines.
4. Whether `round_abort`'s reason codes should become finer on the wire now that every refusal has a rule: **no** by default (the host learns no more than today, DG-R10); listed for the protocol track.

---

## 14. Changes after review

Review revdg2 of draft 1 (head `963753c`): CHANGES, four Mediums, no High, eight Lows, four Nits. Every finding is taken.

| Finding | Change | Sections |
|---|---|---|
| **M1** The helpers returned early with explanations off and were the only source of the wire reason; test builds always set the side list, so nothing ran the production path | Every helper computes and returns its **constant** wire reason unconditionally; only the record write is guarded; a helper never returns a verdict, and `check-explain.py` fails on its result used as a condition. A test-build switch leaves the side list `NULL` (invariants off for that run). DG-T24 runs the core's tests with the side list set and `NULL`, with a mutant of the early return; the new **DG-T26** runs `slice1.py` (with its refusing member) with explanations off on every process and compares it with the explained run | 0, 4.1, 4.3, 6.2, 6.3, 6.4, 12 (U6) |
| **M2** A missing label (`GZ_RULE_NONE`) failed the step in every build, so a mapping slip could stop an exit or penalty broadcast | Compile time: `check-explain.py` rejects `NONE`, a literal 0 and a rule not from a generated mapping. Release: the action is always added, the record says `rule: none`. Test builds only: `GZ_ERR_BUG` at the step's end. Built in X0 | 0, 6.1, 6.2, 8 |
| **M3** The spec-tag check left out `payment.md`, `local-api.md`, `journal.md`, and lower-case "must" | Every file of `spec/` is read; the program-only specs carry a whole-file `norule` with its reason; a normative sentence is one with MUST, must, never or refuse in either case, outside change logs, quotations and rationale; descriptive ones are tagged `norule: descriptive`. Counts corrected (`exit.md` 182; 450 MUST and 270 must across `spec/`) | 2.1, 6.7, 11, 12 (O11) |
| **M4** Invariant 1 counted per step, so one silent decision among several in a step passed every layer | The unit is the **decision point**: `gz_x_visit(out, area, scope, item)` at every evaluation of a scope or item (decision functions listed in the registry and checked to begin with it); every visited point needs a record with that scope and item; `gz_explain_t` gains `item` (120 bytes). DG-T28 plants removed `waited` and `ignored` records in multi-scope steps; the exit engine's piece lists and visits its decision functions | 0, 3.1, 6.2, 6.3, 6.5, 7, 8 |
| L1 No tie between a release and its gate | Invariant 6: every SEND of `round_nonces` or partial signatures has its gate's `passed` with `ran == registered` in the same step and scope | 6.3 |
| L2 `ran == registered` did not fit first-failure checks and `gz_tree_build` | A `Gate` column defines each gate's set; `gz_tree_build` counts the rows it decides; `CRYPTO` and `ARGUMENT` are failures, not checks; the count is compared only when every check passed | 2.2, 5.1, 6.3 |
| L3 C10 and C7 counted twice | Tree range only (`tree.c10_busy`, `tree.c7_*`); example row and 5.2 corrected; 57 rules plus `GZ_CHK_OK` | 2.2, 5.1, 5.2 |
| L4 A downgrade could bring back a timed on the person turned off | `diag_mode` carries its incarnation and is refreshed at each start while it stands; a record not from the start just before is ignored (fail toward off) | 10.2, 10.3, 10.5, 12 (O10) |
| L5 Wall-clock reads bypass `gzp_wall_ms` | Every program read moves onto it, the writer's own excepted; `check-diag-io.sh` restricts `time`, `gettimeofday` and `clock_gettime` to the clock helpers and the writer; DG-T15 plants one | 9.4 |
| L6 The time limit across restarts is weaker than DG-T5 says | The per-start bound stated; DG-T5's wording and `diagnostics.md` 7 to change accordingly | 10.3, 11 |
| L7 Per-rule arguments widened the per-type allow-list | Writer and reader validate per (type, rule) against `diag_rules.c`; DG-T10 and DG-T17 cover it | 3.4 |
| L8 Program and port `why` codes lacked stability rules | Every generated `why` list gets 2.5's rules, checked against `main` | 11, 12 (U2) |
| N1 | Retired rows exempt from the dead-row check | 6.2 |
| N2 | DG-T23 required nightly; a failure opens a blocking issue | 6.5 |
| N3 | DG-T26 (the production run) and DG-T27 (the registry checks' self-test) named | 6.4, 6.5 |
| N4 | 12 counted drops, not 13 | 5.7 |

