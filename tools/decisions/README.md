# Decision tracking tools

Every `[DEVIATION]`, `[UNCLEAR]`, `[OPTIONS]` or `[CRITICAL]` line in a pull request body starts with a decision ID, `D-<pr or job>-<n>` (CONTRIBUTING.md, "Reporting decisions"; docs/ENGINEERING-CHECKLIST.md item 25). The coordinator keeps a register of them: a markdown table, one row per decision. These tools keep the register in step with the pull requests.

The register is **private and never committed** (`.gitignore` names it; `regdoc --write` refuses a path inside a git work tree). The tests use small made-up fixtures in `tests/tools/data/decisions/`.

| Tool | Usage | What it does |
|---|---|---|
| decgate | `python3 -I tools/decisions/decgate.py PR [REGISTER] [--body-file FILE]` | Lists the PR body's decision labels and tags; names those no register row holds. Exit 1 if any are missing, 2 on bad input. |
| regdoc | `python3 -I tools/decisions/regdoc.py PR REGISTER [--write] [--body-file FILE] [--today YYYY-MM-DD]` | Builds register rows for the missing labels in the register's own column format and prints them; appends them to the end only with `--write`. |
| dectrack | `python3 -I tools/decisions/dectrack.py REGISTER [--strict]` | Counts rows by tag and IDs by prefix; names rows with the wrong column count and row numbers used twice. `--strict` exits 1 on any. |

Rules they keep:

- **Label:** the first decision ID on a tagged line; later IDs on it are citations. A later line whose first ID is the same label adds its tags. HTML comments and fenced code are skipped, as in the pull request check.
- **In the register:** any row naming the ID, or a range `D-x-3..7` covering it (at most 200 numbers).
- **Row format (regdoc):** the column count and the columns holding the label, `PR #N` and the date are the commonest among the last 20 labelled rows (the header's names `#`, `Decision`, `Written in`, `Date` when there are none); the row number is the largest plus one; other cells say `see text`.
- **Read only toward GitHub:** the one call is `gh pr view N --repo gazpacho-wallet/gazpacho --json body` (`GZ_GH` names a stand-in for tests). Output never echoes the body's text except in regdoc's rows, and anything that looks like a token, password or private key is redacted.
- Python 3 standard library only; run with `python3 -I`.

Test: `python3 -I tests/tools/test_decisions.py` (ctest `decision_tools`).
