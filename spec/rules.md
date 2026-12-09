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
| `Gate` | For a check: the gate (a `passed` row) it belongs to; the gate's `registered` count is the number of check rows naming it. For an `acted` row: the gate that must have passed in the same step and scope before the action may leave (`diag-explain.md` 6.3 item 6) |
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

## 5. test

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
