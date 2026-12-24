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

`tree.checks` is the gate, with one profile per kind of tree a member signs (the table below, the values of `GZ_TREE_PROFILE_*`). A check row names the profiles under which `gz_tree_member_check` runs it, `tree.checks (interim, d2)`; `registered` is counted per profile, the rows naming it (INTERIM 59, D2 73; `tree.crypto` and `tree.argument` are failures, not checks). `gz_tree_member_check` records which rules ran, one bit per number of the range (`ran_rules`, sized from the registry: any number of checks and profiles fits), and on success `ran` is how many of the profile's registered checks are among them, so a check skipped by a later edit shows as `ran` below `registered`. The gate's record carries `ran` and the profile. `tree.c8_solo_amount` names no gate: the solo tree's checks are not reached by the member check before solo-6, which adds its profile. The wire reasons are `messages.md` 7.9's, the same `gz_tree_reason()` gave before (it is now `gz_rule_wire_reason(gz_rule_of_chk())`).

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
| 199 | `tree.checks` | member | `safety-rule.md` 3 (every check before signing); `signing-round.md` 4.1 | passed | — | `ran:count`, `profile:enum` | — | — | unit `tree_checks`: the honest proposal under each profile; regtest `slice1` | 0.1 | — |

## 6. test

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
