# Contributing

Gazpacho is at the design and early-code stage. The most useful contributions right now are review and criticism of the design.

## Where to start

Read `docs/KNOWLEDGE-BASE.md`. It maps the documents, defines the terms, lists the decisions in force, and says how sure we are of each claim.

## Ways to help

- **Review the design.** Open an issue saying what is wrong or missing in `docs/DESIGN.md`, `docs/LOBBY.md` or the specifications as they appear.
- **Propose a rule or feature.** Use the process in `docs/sips/`.
- **Report a security problem** privately. See `SECURITY.md`.

## Specifications and design documents

- **Mark what exists only for the first milestone.** A rule, limit or choice in `spec/` or `docs/` that holds only because of today's build (the advanceless tree, one member per leaf, no sales, INTERIM trees, and the rest of `docs/MILESTONE-TEMPORARY.md`) gets a line or table cell beginning `[MILESTONE-ONLY]`, in the form of `spec/PROTOCOL.md` 14: its number, what replaces it in the real 1.0, and where that is designed (a file and section, usually under `docs/full-scope/`, or "not yet designed"). Add its row to `docs/MILESTONE-TEMPORARY.md` in the same pull request. `tools/check-milestone-marks.py` checks both.
- **Never copy a marked measure into a design for the real 1.0** without its marker; a permanent rule is left unmarked.

## Code

- C11, no compiler warnings, and every change builds and passes under the memory-error checkers used in CI.
- Files under `core/superscalar/` are imported unchanged from SuperScalar. Do not edit them here; propose the change upstream.
- The core never touches the network, storage, the clock or randomness directly. Those are handed to it.
- Every safety rule comes with a test, and a run with the rule removed that must fail.
- Changes go through pull requests.

## Reporting decisions

Report every deviation, ambiguity, choice between options or critical piece you meet in one line, **ID first**:

`D-<pr>-<n> [DEVIATION|UNCLEAR|OPTIONS|CRITICAL] title — designer/spec position — options — choice and reasoning — what would make us revisit it`

- `<pr>` is the pull request's number and `<n>` counts from 1 within it, for example `D-215-1`. Written before the pull request exists (a job's report, a branch's notes), use the job or branch name in letters and digits, for example `D-payfix-2`, and keep that ID when the line moves into the pull request.
- An ID is never reused or renumbered. A later line about the same decision cites its ID.
- A check on every pull request (`.github/workflows/decision-ids.yml`) names each tagged line in the body without an ID. It warns until 2026-12-17 and fails from then on.

## Conduct

Be direct about problems and respectful of people.
