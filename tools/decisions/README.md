# Decision tracking tools

Every `[DEVIATION]`, `[UNCLEAR]`, `[OPTIONS]` or `[CRITICAL]` line in a pull request body starts with a decision ID, `D-<pr or job>-<n>` (CONTRIBUTING.md, "Reporting decisions"; docs/ENGINEERING-CHECKLIST.md item 25). The coordinator keeps a register of them: a markdown table, one row per decision. These tools keep the register in step with the pull requests.

The register is **private and never committed** (`.gitignore` names it; `regdoc --write` refuses a path inside a git work tree). The tests use small made-up fixtures in `tests/tools/data/decisions/`.

| Tool | Usage | What it does |
|---|---|---|
| decgate | `python3 -I tools/decisions/decgate.py PR [REGISTER] [--body-file FILE]` | Lists the PR body's decision labels and tags; names those no register row holds. Exit 1 if any are missing, 2 on bad input. |
| regdoc | `python3 -I tools/decisions/regdoc.py PR REGISTER [--write] [--body-file FILE] [--today YYYY-MM-DD]` | Builds register rows for the missing labels in the register's own column format and prints them; appends them to the end only with `--write`. |
| dectrack | `python3 -I tools/decisions/dectrack.py REGISTER [--strict]` | Counts rows by tag and IDs by prefix; names rows with the wrong column count and row numbers used twice; lists split rows. `--strict` exits 1 on any. |

Rules they keep:

- **ID:** `D-<source>-<n>`; the source is letters and digits, words joined by hyphens (`D-221-5`, `D-s1a1b-10`, `D-api-check-flake-1`); the last hyphen-and-digits group is the count. (PR #219's check allows no hyphen in the source.)
- **Label:** a tagged line *defines* a decision when it opens with the ID: after an optional list marker, quote or table pipe, an optional short lead-in ending in a colon (`New:`), backticks, bold and tags. The first defining line gives the label's line and text. A tagged line whose first ID sits mid-sentence only *cites* it: its tags are added, but it never supplies the text. A label that is only ever cited is still checked by decgate (marked `cited only`), and regdoc builds no row for it. HTML comments and fenced code are skipped, as in the pull request check.
- **In the register:** any row naming the ID, or a range `D-x-3..7` covering it (at most 200 numbers).
- **Row format (regdoc):** the column count and the columns holding the label, `PR #N` and the date are the commonest among the last 20 labelled rows (the header's names `#`, `Decision`, `Written in`, `Date` when there are none); the row number is the largest plus one; other cells say `see text`.
- **Writing (regdoc --write):** the register's bytes are kept exactly; new rows use the file's own line ending (CRLF or LF, from its first line). The write is refused if the file changed since it was read.
- **Row numbers (dectrack):** split rows such as `2a`-`2d` are listed for information; a number used twice, `2b` included, is a finding.
- **Read only toward GitHub:** the one call is `gh pr view N --repo gazpacho-wallet/gazpacho --json body` (`GZ_GH` names a stand-in for tests). Output never echoes the body's text except in regdoc's rows, and anything that looks like a token, password or private key is redacted.
- Python 3 standard library only; run with `python3 -I`.

Test: `python3 -I tests/tools/test_decisions.py` (ctest `decision_tools`).
