# The rule registry

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.

Status: draft, built with DG-2's first stage (`docs/notes/diag-explain.md` draft 2, sections 2 and 8). This file is the **one source** of the rule numbers and names the core puts in its step explanations and the trace writes. `tools/gen-rules.py` generates `core/gazpacho/include/gazpacho/rules.h` and `program/diag_rules.c` from it; both are checked in, and `tools/check-rules.py` regenerates them in CI and fails on any difference.

## 1. What a row is

A **rule** is one decision an engine makes for a reason a specification states: a check that refuses, a condition that lets an action out, a deadline that ends something, a limit that drops something. Each has one row. A decision no spec sentence states (a counted drop, a stale report ignored) still has a row, with `Spec` naming the design note or header that states it. A row never lacks a source.

| Column | Meaning |
|---|---|
| `No.` | A permanent number from the engine's range (section 3). Never reused |
| `Name` | A permanent name, `<engine>.<name>`, lower case and `_`. It may begin with a spec label (`c8_`, `h11_`), never a section number. Never renamed |
| `Side` | `member`, `host` or `both` |
| `Spec` | Where the requirement is written. Updated freely when a spec moves text |
| `Verdicts` | Which verdicts it may give: `acted`, `refused`, `dropped`, `ignored`, `waited`, `passed`, `state` (`explain.h`) |
| `Wire` | The reason it puts on the wire, as `<message> <number>`, or `—`. The generated helper returns it, whatever the diagnostic mode |
| `Args` | Up to four `name:kind` (kinds: `count`, `sat`, `msat`, `height`, `fee`, `ms`, `wall_ms`, `enum`), and `subject:txid` or `subject:outpoint`. There is no kind for bytes, a script, a key, a nonce, a signature, a digest or text. A `passed` row's first argument is `ran:count`; a `state` row's are `before`, `after` |
| `Gate` | For a check: the gate (a `passed` row) it belongs to, and for a gate with profiles (a gate-profiles table) the profiles it runs under, `gate (p1, p2)`; the gate's `registered` count is the number of check rows naming it, per profile for a gate with profiles, whose `passed` record then carries `profile:enum` as its second argument. For an `acted` row: the gate that must have passed in the same step and scope before the action may leave (`diag-explain.md` 6.3 item 6) |
| `Code` | The existing decision codes the row stands for, `map:ENUMERATOR` (several allowed). Each map becomes a generated list that the engine expands into a switch with no default, so a new code without a row fails the build |
| `Reach` | How it is proved to fire: `regtest <scenario>`, `hostile <case>`, or `unit <ctest name>` with a reason. A row without reach is a failure |
| `Since`, `Retired` | The release that added it; the release that retired it and the row that replaced it |

## 2. Stable across versions

1. A number or a name, once on `main`, is never reused for anything else, and never renamed.
2. A row is never deleted. A rule that ends gets `Retired <release>` and, when one replaces it, the replacement's name.
3. A change that would make an old trace mislead (a rule split in two, a check moved to the other side) makes new rows and retires the old.
4. `tools/check-rules.py` compares this file with `origin/main`'s and fails on a deleted row, a changed number or name, or a reused number.

## 3. Engines and ranges

`Explained` marks the engines whose areas the composite checks in test builds (`diag-explain.md` 6.3): every decision point visited has a record, every action its rule. An engine is marked when its piece is complete.

| Engine | Area | Scope | From | To | Explained |
|---|---|---|---|---|---|
| node | 0x0004 | none | 1 | 99 | no |
| tree | 0x0002 | factory | 100 | 299 | no |
| safety | 0x0002 | factory | 300 | 499 | no |
| lobby | 0x0001 | lobby | 500 | 699 | no |
| signing | 0x0002 | factory | 700 | 899 | no |
| funding | 0x0003 | factory | 900 | 1099 | no |
| exit | 0x0007 | factory | 1100 | 1399 | no |
| test | 0x7e5c | factory | 60000 | 65535 | yes |

Reserved and not yet listed: `channel` 1400–1699, `payment` 1700–1899, `tower` 1900–2099. Each engine's first piece brings its rows (`diag-explain.md` 5.8). Rule 0 is `GZ_RULE_NONE`: never valid in a record of an explained area. The `test` range is the core's test engines' only (`tests/core/test_explain.c`); the writer refuses it outside a test build.

## 4. node

| No. | Name | Side | Spec | Verdicts | Wire | Args | Gate | Code | Reach | Since | Retired |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 1 | `node.unexplained_legacy` | both | `docs/notes/diag-explain.md` 8, X0: the label of every action added by a call site not yet converted | acted | — | — | — | — | unit `explain`: every unconverted call site; retired by X7 | 0.1 | — |

## 5. tree

The creation checks of `core/tree/checks.c`, one row per `gz_chk_t` value (X1). Rows 101 to 157 were numbered 100 + the value when the range was made; the numbers are permanent and no longer follow the enum, which has grown since: the code-to-rule list (`chk:` in `Code`) is the only link, and a later check takes the next free number (158 onward; `tree.crypto` 156 and `tree.argument` 157 kept). C7's `NOT_MY_KEY` and `OTHER_TREE` and C10's `BUSY` are rows of this range only: one requirement, one row, whichever path decides it.

`tree.checks` is the gate, with one profile per kind of tree a member signs (the table below, the values of `GZ_TREE_PROFILE_*`). A check row names the profiles under which `gz_tree_member_check` runs it, `tree.checks (interim, d2)`; `registered` is counted per profile, the rows naming it (INTERIM 59, D2 74; `tree.crypto` and `tree.argument` are failures, not checks). `gz_tree_member_check` records which rules ran, one bit per number of the range (`ran_rules`, sized from the registry: any number of checks and profiles fits), and on success `ran` is how many of the profile's registered checks are among them, so a check skipped by a later edit shows as `ran` below `registered`. The gate's record carries `ran` and the profile. `tree.c8_solo_amount` names no gate: the solo tree's checks are not reached by the member check before solo-6, which adds its profile. The wire reasons are `messages.md` 7.9's, the same `gz_tree_reason()` gave before (it is now `gz_rule_wire_reason(gz_rule_of_chk())`).

| Gate | Profile | Value | Spec |
|---|---|---|---|
| `tree.checks` | `interim` | 1 | `core/tree/include/gazpacho/tree.h` `GZ_TREE_PROFILE_INTERIM` |
| `tree.checks` | `d2` | 2 | `core/tree/include/gazpacho/tree.h` `GZ_TREE_PROFILE_D2`; `docs/design-2026-12/DESIGN-2-BUILD.md` 4.1 |

| No. | Name | Side | Spec | Verdicts | Wire | Args | Gate | Code | Reach | Since | Retired |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 101 | `tree.c8a_purpose` | member | `safety-rule.md` C8a; `signing-round.md` 4.1 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8A_PURPOSE` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 102 | `tree.c8a_version` | member | `safety-rule.md` C8a; `signing-round.md` 4.1 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8A_VERSION` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 103 | `tree.c8a_digest` | member | `safety-rule.md` C8a; `signing-round.md` 4.1 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8A_DIGEST` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 104 | `tree.c8a_ready_outer` | member | `safety-rule.md` C8a; `signing-round.md` 4.1 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8A_READY_OUTER` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 105 | `tree.c8a_terms_bounds` | member | `safety-rule.md` C8a; `signing-round.md` 4.1 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8A_TERMS_BOUNDS` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 106 | `tree.c8a_frozen_values` | member | `safety-rule.md` C8a; `signing-round.md` 4.1 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8A_FROZEN_VALUES` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 107 | `tree.c8a_terms_record` | member | `safety-rule.md` C8a; `signing-round.md` 4.1 | refused | `round_abort 1` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8A_TERMS_RECORD` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 108 | `tree.c8a_terms_differ` | member | `safety-rule.md` C8a; `signing-round.md` 4.1 | refused | `round_abort 1` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8A_TERMS_DIFFER` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 109 | `tree.c1_participants` | member | `safety-rule.md` C1 | refused | `round_abort 1` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C1_PARTICIPANTS` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 110 | `tree.c1_duplicate_key` | member | `safety-rule.md` C1 | refused | `round_abort 1` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C1_DUPLICATE_KEY` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 111 | `tree.c1_bad_key` | member | `safety-rule.md` C1 | refused | `round_abort 1` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C1_BAD_KEY` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 112 | `tree.c1_host_key` | member | `safety-rule.md` C1 | refused | `round_abort 1` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C1_HOST_KEY` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 113 | `tree.c1_funding_tx` | member | `safety-rule.md` C1 | refused | `round_abort 1` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C1_FUNDING_TX` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 114 | `tree.c1_funding_txid` | member | `safety-rule.md` C1 | refused | `round_abort 1` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C1_FUNDING_TXID` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 115 | `tree.c1_funding_vout` | member | `safety-rule.md` C1 | refused | `round_abort 1` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C1_FUNDING_VOUT` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 116 | `tree.c1_funding_amount` | member | `safety-rule.md` C1 | refused | `round_abort 1` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C1_FUNDING_AMOUNT` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 117 | `tree.c1_funding_script_len` | member | `safety-rule.md` C1 | refused | `round_abort 1` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C1_FUNDING_SCRIPT_LEN` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 118 | `tree.c1_funding_script` | member | `safety-rule.md` C1 | refused | `round_abort 1` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C1_FUNDING_SCRIPT` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 119 | `tree.c1_not_aggregate` | member | `safety-rule.md` C1 | refused | `round_abort 1` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C1_NOT_AGGREGATE` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 120 | `tree.c1_import_differs` | member | `safety-rule.md` C1 | refused | `round_abort 1` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C1_IMPORT_DIFFERS` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 121 | `tree.c1_import_failed` | member | `safety-rule.md` C1 | refused | `round_abort 1` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C1_IMPORT_FAILED` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 122 | `tree.binding` | member | `signing-round.md` 4.1 (binding signatures); `messages.md` 7.9 reason 5 | refused | `round_abort 5` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_BINDING` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 123 | `tree.c7_not_my_key` | member | `safety-rule.md` C7 | refused | `round_abort 12` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C7_NOT_MY_KEY` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 124 | `tree.c10_busy` | member | `safety-rule.md` C10 | refused | `round_abort 6` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C10_BUSY` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 125 | `tree.c7_other_tree` | member | `safety-rule.md` C7 | refused | `round_abort 11` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C7_OTHER_TREE` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 126 | `tree.c8_placement` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_PLACEMENT` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 127 | `tree.c8_anchors` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_ANCHORS` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 128 | `tree.c8_k` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_K` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 129 | `tree.c8_layer_step` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_LAYER_STEP` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 130 | `tree.c8_layer_states` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_LAYER_STATES` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 131 | `tree.c8_hashes` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_HASHES` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 132 | `tree.c8_distribution` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim) | `chk:GZ_CHK_C8_DISTRIBUTION` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 133 | `tree.c8_deadlines` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_DEADLINES` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 134 | `tree.c8_members_terms` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_MEMBERS_TERMS` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 135 | `tree.c8_members_own` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_MEMBERS_OWN` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 136 | `tree.c8_no_shape` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_NO_SHAPE` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 137 | `tree.c8_shape` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_SHAPE` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 138 | `tree.c8_fixed_levels` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_FIXED_LEVELS` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 139 | `tree.c8_fee_rule` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_FEE_RULE` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 140 | `tree.c8_fee_ceiling` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_FEE_CEILING` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 141 | `tree.c8_funding_rule` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_FUNDING_RULE` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 142 | `tree.c8_lstock_delay` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_LSTOCK_DELAY` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 143 | `tree.c8_end_zero` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_END_ZERO` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 144 | `tree.c8_end_window` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim) | `chk:GZ_CHK_C8_END_WINDOW` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 145 | `tree.c8_end_locktime` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_END_LOCKTIME` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 146 | `tree.c8_exit_time` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim) | `chk:GZ_CHK_C8_EXIT_TIME` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 147 | `tree.c8_underfunded` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_UNDERFUNDED` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 148 | `tree.c8_dust` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_DUST` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 149 | `tree.c8_import_minimum` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_IMPORT_MINIMUM` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 150 | `tree.c8_leaf_kind` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_LEAF_KIND` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 151 | `tree.c8_own_leaf` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_OWN_LEAF` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 152 | `tree.c8_channel_terms` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_CHANNEL_TERMS` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 153 | `tree.c8_channel_own` | member | `safety-rule.md` C8 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_CHANNEL_OWN` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 154 | `tree.c6_tiers` | member | `safety-rule.md` C6 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C6_TIERS` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 155 | `tree.c5_unknown_path` | member | `safety-rule.md` C5 | refused | `round_abort 1` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C5_UNKNOWN_PATH` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 156 | `tree.crypto` | member | `core/tree/include/gazpacho/tree.h` (the provider failed) | refused | `round_abort 1` | — | — | `chk:GZ_CHK_CRYPTO` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 157 | `tree.argument` | member | `core/tree/include/gazpacho/tree.h` (a NULL input) | refused | `round_abort 1` | — | — | `chk:GZ_CHK_ARGUMENT` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 158 | `tree.c8_fee_floor` | member | `safety-rule.md` C8; `terms.md` 4.4 (row 193) | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_FEE_FLOOR` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 159 | `tree.c8_payout_members` | member | `safety-rule.md` C8; `exit.md` 3.4 (at most 230 under one payout) | refused | `round_abort 9` | — | `tree.checks` (d2) | `chk:GZ_CHK_C8_PAYOUT_MEMBERS` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 160 | `tree.c8_end_low` | member | `safety-rule.md` C8; `messages.md` 7.2 record 24 (design 2) | refused | `round_abort 9` | — | `tree.checks` (d2) | `chk:GZ_CHK_C8_END_LOW` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 161 | `tree.c8_end_high` | member | `safety-rule.md` C8; `messages.md` 7.2 record 24 (design 2) | refused | `round_abort 9` | — | `tree.checks` (d2) | `chk:GZ_CHK_C8_END_HIGH` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 162 | `tree.c8_channel_reserve` | member | `safety-rule.md` C8; `terms.md` 4.4 | refused | `round_abort 9` | — | `tree.checks` (d2) | `chk:GZ_CHK_C8_CHANNEL_RESERVE` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 163 | `tree.c8_spare_dust` | member | `safety-rule.md` C8; `terms.md` 4.4 | refused | `round_abort 9` | — | `tree.checks` (d2) | `chk:GZ_CHK_C8_SPARE_DUST` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 164 | `tree.c8_script_path` | member | `safety-rule.md` C8; `exit.md` 3.3 (D2-13R) | refused | `round_abort 9` | — | `tree.checks` (d2) | `chk:GZ_CHK_C8_SCRIPT_PATH` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 165 | `tree.c8_close_answer` | member | `safety-rule.md` C8; `exit.md` 4.3 | refused | `round_abort 9` | — | `tree.checks` (d2) | `chk:GZ_CHK_C8_CLOSE_ANSWER` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 166 | `tree.c2_payouts_missing` | member | `safety-rule.md` C2; `messages.md` 7.2 record 64 | refused | `round_abort 1` | — | `tree.checks` (d2) | `chk:GZ_CHK_C2_PAYOUTS_MISSING` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 167 | `tree.c2_payout_script` | member | `safety-rule.md` C2; `messages.md` 7.2 record 64 | refused | `round_abort 128` | — | `tree.checks` (d2) | `chk:GZ_CHK_C2_PAYOUT_SCRIPT` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 168 | `tree.c2_own_script` | member | `safety-rule.md` C2; `messages.md` 7.2 record 64 | refused | `round_abort 128` | — | `tree.checks` (d2) | `chk:GZ_CHK_C2_OWN_SCRIPT` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 169 | `tree.c2_duplicate_script` | member | `safety-rule.md` C2; `messages.md` 7.9 reason 130 | refused | `round_abort 130` | — | `tree.checks` (d2) | `chk:GZ_CHK_C2_DUPLICATE_SCRIPT` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 170 | `tree.c2_payout_path` | member | `safety-rule.md` C2; `exit.md` 3.4 | refused | `round_abort 1` | — | `tree.checks` (d2) | `chk:GZ_CHK_C2_PAYOUT_PATH` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 171 | `tree.c2_payout_differs` | member | `safety-rule.md` C2; `exit.md` 3.4; `messages.md` 7.2 record 44 | refused | `round_abort 1` | — | `tree.checks` (d2) | `chk:GZ_CHK_C2_PAYOUT_DIFFERS` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 172 | `tree.c2_host_output` | member | `safety-rule.md` C2; `exit.md` 3.4 | refused | `round_abort 1` | — | `tree.checks` (d2) | `chk:GZ_CHK_C2_HOST_OUTPUT` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 173 | `tree.c2_capacity` | member | `safety-rule.md` C2; `exit.md` 3.4 | refused | `round_abort 1` | — | `tree.checks` (d2) | `chk:GZ_CHK_C2_CAPACITY` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 174 | `tree.c8_spare_rule` | member | `safety-rule.md` C8; `terms.md` 4.2a; `messages.md` 7.2 record 52 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_SPARE_RULE` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 175 | `tree.c8_rule1_amount` | member | `safety-rule.md` C8; `terms.md` 4.2a steps 4 and 5 | refused | `round_abort 9` | — | `tree.checks` (d2) | `chk:GZ_CHK_C8_RULE1_AMOUNT` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 176 | `tree.c2_spare_payout` | member | `safety-rule.md` C2; `terms.md` 4.2a step 5 | refused | `round_abort 1` | — | `tree.checks` (d2) | `chk:GZ_CHK_C2_SPARE_PAYOUT` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 177 | `tree.zb_balance` | member | `safety-rule.md` 12 (the zero-balance gate) | refused | `round_abort 1` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_ZB_BALANCE` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 178 | `tree.c8_tree_form` | member | `safety-rule.md` C8; `messages.md` 7.2 records 54 and 56 | refused | `round_abort 9` | — | `tree.checks` (interim, d2) | `chk:GZ_CHK_C8_TREE_FORM` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c` | 0.1 | — |
| 179 | `tree.c8_solo_amount` | member | `safety-rule.md` 3a; `terms.md` 4.2b step 4 | refused | `round_abort 9` | — | — | `chk:GZ_CHK_C8_SOLO_AMOUNT` | unit `tree_solo`: planted in `tests/tree/test_tree_solo.c` (no member check reaches it before solo-6) | 0.1 | — |
| 180 | `tree.c2_payout_cross_check` | member | `safety-rule.md` C2; `exit.md` 3.3 (G43: the end-date payouts to sign are not the ones the member's wallet works out by itself from the signed terms) | refused | `round_abort 1` | — | `tree.checks` (d2) | `chk:GZ_CHK_C2_PAYOUT_CROSS_CHECK` | unit `tree_checks`: planted in `tests/tree/test_tree_checks.c`; every difference in `tests/tree/test_tree_crosscheck.c` | 0.1 | — |
| 199 | `tree.checks` | member | `safety-rule.md` 3 (every check before signing); `signing-round.md` 4.1 | passed | — | `ran:count`, `profile:enum` | — | — | unit `tree_checks`: the honest proposal under each profile; regtest `slice1` | 0.1 | — |

## 6. signing

The signing engine's refusals and failures, one row per `GZ_SIGN_WHY_*` value (X5): 701 to 729 were 700 + the value when the range was made and keep those numbers; a later value takes the next free number (`signing.d2_order` 730, `signing.d2_not_held` 731; register row 474; `signing.signer` 732, main's signer port), and the code-to-rule list (`why:`) is the only link. The wire reasons are `messages.md` 7.9's, as `gz_sign_reason()` gave them before (now read from here), except `signing.build`, whose reason is the builder's own (the tree row names the check; 1 when it gives none). The member's two releases are labelled and must follow their gate's `passed` in the same step and scope (6.3 item 6); a saved message sent again is `signing.resend_saved`, never a release.

| No. | Name | Side | Spec | Verdicts | Wire | Args | Gate | Code | Reach | Since | Retired |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 701 | `signing.build` | both | `signing-round.md` 4.1 (the builder: the safe-to-sign checks; the tree row names the check) | refused | `round_abort 1` | — | — | `why:GZ_SIGN_WHY_BUILD` | unit `signing_errors_1_explained` | 0.1 | — |
| 702 | `signing.invalid_round` | both | `messages.md` 7.9; `signing-round.md` 6 | refused | `round_abort 1` | — | — | `why:GZ_SIGN_WHY_INVALID_ROUND` | unit `signing_errors_1_explained` | 0.1 | — |
| 703 | `signing.id_mismatch` | both | `messages.md` 7.2 | refused | `round_abort 2` | — | — | `why:GZ_SIGN_WHY_ID_MISMATCH` | unit `signing_errors_1_explained` | 0.1 | — |
| 704 | `signing.bad_host_sig` | both | `messages.md` 7.9; `signing-round.md` 6 | refused | `round_abort 5` | — | — | `why:GZ_SIGN_WHY_BAD_HOST_SIG` | unit `signing_errors_1_explained` | 0.1 | — |
| 705 | `signing.known_round` | both | `messages.md` 7.2 (the round_id table) | refused | `round_abort 3` | — | — | `why:GZ_SIGN_WHY_KNOWN_ROUND` | unit `signing_errors_1_explained` | 0.1 | — |
| 706 | `signing.busy` | both | `messages.md` 7.2; `safety-rule.md` C10 (one round per output) | refused | `round_abort 6` | — | — | `why:GZ_SIGN_WHY_BUSY` | unit `signing_errors_1_explained` | 0.1 | — |
| 707 | `signing.bad_nonce` | both | `messages.md` 7.9; `signing-round.md` 6 | refused | `round_abort 5` | — | — | `why:GZ_SIGN_WHY_BAD_NONCE` | unit `signing_errors_1_explained` | 0.1 | — |
| 708 | `signing.own_nonce_changed` | both | `messages.md` 7.9; `signing-round.md` 6 | refused | `round_abort 5` | — | — | `why:GZ_SIGN_WHY_OWN_NONCE_CHANGED` | unit `signing_errors_1_explained` | 0.1 | — |
| 709 | `signing.restarted` | both | `messages.md` 7.2 (never contribute again to a saved round_id) | refused | `round_abort 3` | — | — | `why:GZ_SIGN_WHY_RESTARTED` | unit `signing_errors_1_explained` | 0.1 | — |
| 710 | `signing.deadline` | both | `messages.md` 7.9; `signing-round.md` 6 | refused | `round_abort 4` | — | — | `why:GZ_SIGN_WHY_DEADLINE` | unit `signing_errors_1_explained` | 0.1 | — |
| 711 | `signing.host_abort` | both | `messages.md` 7.9; `signing-round.md` 6 | refused | `round_abort 4` | — | — | `why:GZ_SIGN_WHY_HOST_ABORT` | unit `signing_errors_1_explained` | 0.1 | — |
| 712 | `signing.bad_partial` | both | `messages.md` 7.9; `signing-round.md` 6 | refused | `round_abort 5` | — | — | `why:GZ_SIGN_WHY_BAD_PARTIAL` | unit `signing_errors_1_explained` | 0.1 | — |
| 713 | `signing.equivocation` | both | `messages.md` 7.9; `signing-round.md` 6 | refused | `round_abort 5` | — | — | `why:GZ_SIGN_WHY_EQUIVOCATION` | unit `signing_errors_1_explained` | 0.1 | — |
| 714 | `signing.bad_result` | both | `messages.md` 7.9; `signing-round.md` 6 | refused | `round_abort 5` | — | — | `why:GZ_SIGN_WHY_BAD_RESULT` | unit `signing_errors_1_explained` | 0.1 | — |
| 715 | `signing.host_restart` | both | `messages.md` 7.9; `signing-round.md` 6 | refused | `round_abort 4` | — | — | `why:GZ_SIGN_WHY_HOST_RESTART` | unit `signing_errors_1_explained` | 0.1 | — |
| 716 | `signing.member_abort` | both | `messages.md` 7.9; `signing-round.md` 6 | refused | `round_abort 4` | — | — | `why:GZ_SIGN_WHY_MEMBER_ABORT` | unit `signing_errors_1_explained` | 0.1 | — |
| 717 | `signing.bad_message` | both | `messages.md` 7.9; `signing-round.md` 6 | refused | `round_abort 5` | — | — | `why:GZ_SIGN_WHY_BAD_MESSAGE` | unit `signing_errors_1_explained` | 0.1 | — |
| 718 | `signing.superseded` | both | `signing-round.md` 6 (a newer attempt of the check) | refused | `round_abort 6` | — | — | `why:GZ_SIGN_WHY_SUPERSEDED` | unit `signing_errors_1_explained` | 0.1 | — |
| 719 | `signing.not_my_key` | both | `safety-rule.md` C7; `messages.md` 7.9 reason 12 | refused | `round_abort 12` | — | — | `why:GZ_SIGN_WHY_NOT_MY_KEY` | unit `signing_errors_1_explained` | 0.1 | — |
| 720 | `signing.capacity` | both | `messages.md` 7.9; `signing-round.md` 6 | refused | `round_abort 9` | — | — | `why:GZ_SIGN_WHY_CAPACITY` | unit `signing_errors_1_explained` | 0.1 | — |
| 721 | `signing.other_tree` | both | `safety-rule.md` C7 | refused | `round_abort 11` | — | — | `why:GZ_SIGN_WHY_OTHER_TREE` | unit `signing_errors_1_explained` | 0.1 | — |
| 722 | `signing.ack_refused` | both | `messages.md` 7.9; `signing-round.md` 6 | refused | — | — | — | `why:GZ_SIGN_WHY_ACK_REFUSED` | unit `signing_errors_1_explained` | 0.1 | — |
| 723 | `signing.ignore` | member | `signing-round.md` 13 (only what the lobby accepted) | ignored | — | — | — | `why:GZ_SIGN_WHY_IGNORE` | unit `signing_errors_1_explained` | 0.1 | — |
| 724 | `signing.budget` | host | `messages.md` 7.9; `signing-round.md` 6 | refused | `round_abort 4` | — | — | `why:GZ_SIGN_WHY_BUDGET` | unit `signing_errors_1_explained` | 0.1 | — |
| 725 | `signing.cancelled` | host | `messages.md` 7.9; `signing-round.md` 6 | refused | `round_abort 4` | — | — | `why:GZ_SIGN_WHY_CANCELLED` | unit `signing_errors_1_explained` | 0.1 | — |
| 726 | `signing.member_left` | host | `messages.md` 7.9; `signing-round.md` 6 | refused | `round_abort 4` | — | — | `why:GZ_SIGN_WHY_MEMBER_LEFT` | unit `signing_errors_1_explained` | 0.1 | — |
| 727 | `signing.h11` | member | `safety-rule.md` H11 | refused | `round_abort 6` | — | — | `why:GZ_SIGN_WHY_H11` | unit `signing_errors_1_explained` | 0.1 | — |
| 728 | `signing.watch_budget` | member | `safety-rule.md` C7 (the watch budget) | refused | `round_abort 129` | — | — | `why:GZ_SIGN_WHY_WATCH_BUDGET` | unit `signing_errors_1_explained` | 0.1 | — |
| 729 | `signing.stale_epoch` | member | `safety-rule.md` BD2 | refused | `round_abort 12` | — | — | `why:GZ_SIGN_WHY_STALE_EPOCH` | unit `signing_errors_1_explained` | 0.1 | — |
| 730 | `signing.d2_order` | member | `exit.md` 3.3; `docs/design-2026-12/DESIGN-2-BUILD.md` 4.1 G2 (final signatures before the member's commitment 0 was stored) | refused | `round_abort 5` | — | — | `why:GZ_SIGN_WHY_D2_ORDER` | unit `signing_g2` | 0.1 | — |
| 731 | `signing.d2_not_held` | member | `exit.md` 3.3; `docs/design-2026-12/DESIGN-2-BUILD.md` 4.1 G2 (not every payout of its path, its distribution and its leaf transaction held) | refused | `round_abort 5` | — | — | `why:GZ_SIGN_WHY_D2_NOT_HELD` | unit `signing_g2` | 0.1 | — |
| 732 | `signing.signer` | member | `docs/notes/signer-process.md` 5.10 P-1 (the signer port checks the round itself before any nonce, and may refuse it, its nonce or its partial; main's #329) | refused | `round_abort 1` | — | — | `why:GZ_SIGN_WHY_SIGNER` | unit `signing_port_port` | 0.1 | — |
| 733 | `signing.opening` | both | `docs/notes/d2-open.md` 6 OF-1, OF-2, OF-5 (the opening of a design-2 round's first channel failed: the host fails the attempt for every member; a member never acks) | refused | `round_abort 131` | — | — | `why:GZ_SIGN_WHY_OPENING` | unit `signing_g2` | 0.1 | — |
| 780 | `signing.release_nonces` | member | `signing-round.md` 6 step 2; `safety-rule.md` 3 | acted | — | — | `safety.gate_nonce` | — | unit `signing_honest_explained`; regtest `slice1` | 0.1 | — |
| 781 | `signing.release_partials` | member | `signing-round.md` 6 step 5; `safety-rule.md` 3 and C7 | acted | — | — | `safety.gate_partial` | — | unit `signing_honest_explained`; regtest `slice1` | 0.1 | — |
| 782 | `signing.resend_saved` | member | `messages.md` 7.2 (S3: the saved bytes again, never new ones) | acted | — | — | — | — | unit `signing_errors_1_explained` | 0.1 | — |

## 7. safety

The member's safe-to-sign gates (`diag-explain.md` 5.2; X5). A gate's `passed` record carries `ran`, the checks it considered in that step; its `registered` count is the rows naming it. A refusal inside a gate is recorded with the signing row of its `why`; these rows count the checks. The host's H-rules and BD4 come with the composite's slot (stage 2).

| No. | Name | Side | Spec | Verdicts | Wire | Args | Gate | Code | Reach | Since | Retired |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 300 | `safety.gate_nonce` | member | the gate before the member's nonces leave (`signing-round.md` 6 step 2) | passed | — | `ran:count` | — | — | unit `signing_honest_explained` | 0.1 | — |
| 301 | `safety.gn_round_accepted` | member | the round is Active: its proposal passed the safe-to-sign checks when it came (`safety-rule.md` 3) | refused | — | — | `safety.gate_nonce` | — | unit `signing_honest_explained` | 0.1 | — |
| 302 | `safety.gn_key_held` | member | `safety-rule.md` C7: the factory key under the scope is held | refused | — | — | `safety.gate_nonce` | — | unit `signing_honest_explained` | 0.1 | — |
| 310 | `safety.gate_partial` | member | the gate before the member's partial signatures leave (`signing-round.md` 6 step 5) | passed | — | `ran:count` | — | — | unit `signing_honest_explained` | 0.1 | — |
| 311 | `safety.gp_message_shape` | member | `messages.md` 7.4: every item of the tier once, with every signer | refused | — | — | `safety.gate_partial` | — | unit `signing_honest_explained` | 0.1 | — |
| 312 | `safety.gp_nonce_sigs` | member | `signing-round.md` 6: every nonce signed by its owner | refused | — | — | `safety.gate_partial` | — | unit `signing_honest_explained` | 0.1 | — |
| 313 | `safety.gp_own_nonce` | member | `signing-round.md` 6: the member's own nonces unchanged | refused | — | — | `safety.gate_partial` | — | unit `signing_honest_explained` | 0.1 | — |
| 314 | `safety.gp_exposure_room` | member | `safety-rule.md` C7: room for the exposure record first | refused | — | — | `safety.gate_partial` | — | unit `signing_honest_explained` | 0.1 | — |
| 315 | `safety.gp_c7_other_tree` | member | `safety-rule.md` C7: no exposure on the outpoint for another tree | refused | — | — | `safety.gate_partial` | — | unit `signing_honest_explained` | 0.1 | — |
| 316 | `safety.gp_h11` | member | `safety-rule.md` H11, at signing | refused | — | — | `safety.gate_partial` | — | unit `signing_honest_explained` | 0.1 | — |
| 317 | `safety.gp_watch_budget` | member | `safety-rule.md` C7, the watch budget, before the first partial signature | refused | — | — | `safety.gate_partial` | — | unit `signing_honest_explained` | 0.1 | — |
| 318 | `safety.gp_key_held` | member | `safety-rule.md` C7: the factory key under the scope is held | refused | — | — | `safety.gate_partial` | — | unit `signing_honest_explained` | 0.1 | — |
| 319 | `safety.gp_close_checks` | member | `close.md` 5, 6.4 step 4: a close's checks C40 again, before its exposure record and partial signature | refused | — | — | `safety.gate_partial` | — | unit `signing_honest_explained` | 0.1 | — |
| 320 | `safety.gp_d2_reserve` | member | `docs/notes/d2-open.md` 3.2 R3, 4.1: design 2's channel index reserved before the first partial signatures | refused | — | — | `safety.gate_partial` | — | unit `signing_honest_explained` | 0.1 | — |

## 8. lobby

The member's withdrawals from a lobby (X4): one row per `unready` and `leave` reason of `messages.md` 6.5 and 6.6. The reason sent is the row's Wire, read from the registry by the lobby's `send_reason`; a reason restored from an older record that no row names goes out as before, with the legacy label. The host's lobby rules and the member's refusals of a proposal follow in a later piece.

| No. | Name | Side | Spec | Verdicts | Wire | Args | Gate | Code | Reach | Since | Retired |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 501 | `lobby.unready_conditions` | member | `messages.md` 6.5 reason 1: the latest values no longer meet the member's conditions (`terms.md` 9) | acted | `unready 1` | — | — | — | unit `lobby_explained` | 0.1 | — |
| 502 | `lobby.unready_user` | member | `messages.md` 6.5 reason 2: the person's choice (`local-api.md`) | acted | `unready 2` | — | — | — | unit `lobby_explained` | 0.1 | — |
| 503 | `lobby.unready_locked` | member | `messages.md` 6.5 reason 3: the signing gate is closed (`composite-node.md` 12.2) | acted | `unready 3` | — | — | — | unit `lobby_v2_explained` | 0.1 | — |
| 504 | `lobby.unready_watch_budget` | member | `messages.md` 6.5 reason 4: `safety-rule.md` C7's watch budget | acted | `unready 4` | — | — | — | unit `lobby_v2_explained` | 0.1 | — |
| 511 | `lobby.leave_conditions` | member | `messages.md` 6.6 reason 1: the conditions, or C7's watch budget (the member stops following the lobby) | acted | `leave 1` | — | — | — | unit `lobby_explained` | 0.1 | — |
| 512 | `lobby.leave_user` | member | `messages.md` 6.6 reason 2: the person's choice (the person may always leave, `local-api.md`) | acted | `leave 2` | — | — | — | unit `lobby_explained` | 0.1 | — |
| 513 | `lobby.leave_host_fault` | member | `messages.md` 6.6 reason 3: a host fault seen (two values, a change after the freeze), its evidence saved first | acted | `leave 3` | — | — | — | unit `lobby_explained` | 0.1 | — |

## 9. exit

The exit engine's plan and preview errors (X6, first part): one row per `gz_xe_plan_err_t` and `gz_xe_pv_err_t` value, mapped by the exhaustive switches of `core/exit/exit_rules.c` (a new value without a row fails the build). No wire reason: they are the local API's error states. The spend classes, the publish and fee decisions and the engine's decision functions follow in the exit engine's next piece.

| No. | Name | Side | Spec | Verdicts | Wire | Args | Gate | Code | Reach | Since | Retired |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 1101 | `exit.plan_argument` | both | `exit.md` 6.8 (the plan): a NULL input or a tree over the bounds; the owed snapshot required, never read as nobody owed (D2) | refused | — | — | — | `plan:GZ_XE_PLAN_ARGUMENT` | unit `exit_rules` | 0.1 | — |
| 1102 | `exit.plan_not_ours` | member | `exit.md` 6.8: not the member's own key, or not its own one-member leaf (`not_ours`) | refused | — | — | — | `plan:GZ_XE_PLAN_NOT_OURS` | unit `exit_rules` | 0.1 | — |
| 1103 | `exit.plan_bad_tree` | both | `exit.md` 6.8; `local-api.md` `host_recovery_unplanned` `bad_tree`: the transactions do not chain, or are not TRUC with a P2A last | refused | — | — | — | `plan:GZ_XE_PLAN_BAD_TREE` | unit `exit_rules` | 0.1 | — |
| 1104 | `exit.plan_bad_signature` | both | `exit.md` 6.8; `local-api.md` `host_recovery_unplanned` `bad_signature`: the verifier refused a step | refused | — | — | — | `plan:GZ_XE_PLAN_BAD_SIGNATURE` | unit `exit_rules` | 0.1 | — |
| 1105 | `exit.plan_not_tree_half` | member | `exit.md` 6.8: the tree half only; the member holds a channel or a balance | refused | — | — | — | `plan:GZ_XE_PLAN_NOT_TREE_HALF` | unit `exit_rules` | 0.1 | — |
| 1106 | `exit.plan_payout_tree` | host | `exit.md` 6.8; `safety-rule.md` 12: the derived profile is not INTERIM (`payout_tree`) | refused | — | — | — | `plan:GZ_XE_PLAN_PAYOUT_TREE` | unit `exit_rules` | 0.1 | — |
| 1111 | `exit.pv_argument` | host | `local-api.md` the recovery preview: NULL, or not a host engine | refused | — | — | — | `pv:GZ_XE_PV_ARGUMENT` | unit `exit_rules` | 0.1 | — |
| 1112 | `exit.pv_no_plan` | host | `local-api.md` the recovery preview, `no_recovery_plan` | refused | — | — | — | `pv:GZ_XE_PV_NO_PLAN` | unit `exit_rules` | 0.1 | — |
| 1113 | `exit.pv_payout` | host | `local-api.md` the recovery preview, `payout_tree` | refused | — | — | — | `pv:GZ_XE_PV_PAYOUT` | unit `exit_rules` | 0.1 | — |
| 1114 | `exit.pv_in_doubt` | host | `local-api.md` the recovery preview, `chain_in_doubt`; `exit.md` 6.8 (when the engine decides) | waited | — | — | — | `pv:GZ_XE_PV_IN_DOUBT` | unit `exit_rules` | 0.1 | — |
| 1115 | `exit.pv_ended` | host | `local-api.md` the recovery preview, `nothing_to_recover` | refused | — | — | — | `pv:GZ_XE_PV_ENDED` | unit `exit_rules` | 0.1 | — |

## 10. test

The core's own tests of the side list, the helpers and the invariants. Never in a real trace.

| No. | Name | Side | Spec | Verdicts | Wire | Args | Gate | Code | Reach | Since | Retired |
|---|---|---|---|---|---|---|---|---|---|---|---|
| 60001 | `test.acted` | both | `docs/notes/diag-explain.md` 6.1 | acted | — | — | — | — | unit `explain` | 0.1 | — |
| 60002 | `test.refused_limit` | both | `docs/notes/diag-explain.md` 3.2 | refused | `round_abort 9` | `seen:fee`, `limit:fee` | `test.gate` | — | unit `explain` | 0.1 | — |
| 60003 | `test.refused_other` | both | `docs/notes/diag-explain.md` 3.2 | refused | `unready 4` | `subject:outpoint` | `test.gate` | — | unit `explain` | 0.1 | — |
| 60004 | `test.gate` | both | `docs/notes/diag-explain.md` 6.3 item 4 | passed | — | `ran:count` | — | — | unit `explain` | 0.1 | — |
| 60005 | `test.release` | both | `docs/notes/diag-explain.md` 6.3 item 6 | acted | — | — | `test.gate` | — | unit `explain` | 0.1 | — |
| 60006 | `test.wait` | both | `docs/notes/diag-explain.md` 3.2 | waited, ignored | — | `height:height` | — | — | unit `explain` | 0.1 | — |
| 60007 | `test.state` | both | `docs/notes/diag-explain.md` 3.2 | state | — | `before:enum`, `after:enum` | — | — | unit `explain` | 0.1 | — |
