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

### Mutant lists

- **New mutants go in a new file under the list's `.d/` folder,** not at the end of the list: for `tests/exit/exit_mutants.txt`, a file such as `tests/exit/exit_mutants.d/my-feature.txt`; for `tests/node/mutants.txt`, `tests/node/mutants.d/my-feature.txt`. The file has the list's own format (and, in `tests/lock/lock_program_mutants.d/`, its own `# tests:` line). The tools read the list, then the folder's `*.txt` files in sorted order (`tools/mutant_lists.py`). Do not move existing entries. A mutant name must be unique across the list and its folder; the folder may hold only `*.txt` files.
- **Every new mutant names its killing test, or is triaged.** Put its name beside the assertion that kills it, in a test its runner runs (`/* Kills NAME. */`), or triage it with a note its runner reads (`# equivalent NAME: why`, `# untested NAME: why`, or `# survivor: NAME why`, as the list's runner takes). A note for a mutant deliberately not listed is written `# not listed NAME: why`. CI's `mutant lists apply` checks this, and that every entry still applies, in seconds: `python3 -I tools/check-mutant-lists.py . --base origin/main` (`docs/notes/ci.md`).
- **A survivor in signing or key-handling code is triaged only with a reviewed row** (signing rules, signer, keys, s5s6: `tools/mutant_lists.py`, `GUARDED`). Its triage line gives a written reason (a bare `equivalent` is refused), and the guarded allow list `tools/mutant-triage-allowed.txt` holds a row with the mutant's present hash (`check-mutant-lists.py` prints it) and who reviewed it. The list and the triage files are CI-change files: the coordinator sets `ci-change-reviewed` only after both reviewers have checked each new reason. Without its row a triage is `REFUSED` and the survivor fails the run; a killed mutant still triaged fails it too (`STALE`). Prefer a test that kills it. The signing tool's own mutants of the engine have no fixed name, so their proofs are `# proven KEY: why` lines in `tools/signing-mutants.d/proven.txt` (`python3 -I tools/signing-mutants.py keys . --names FILE` prints the keys): a line that only moves keeps its proof, one whose code changes loses it and fails `mutant lists apply` until the proof is argued again or dropped.

### CI changes

- **A change to CI or to the hostile suite's guards needs its exact head commit approved:** anything under `.github/`, any `CTestCustom*` file, `tests/hostile/ctest-manifest.json`, `tests/hostile/expected-red.txt`, `tests/hostile/hh_claim.py`, `tools/check-hostile-cases.py`, the tools that decide which checks run, how CI shards its tests and mutants, and with what limits (the full list, and the test that keeps it whole: `docs/TESTING.md`, "CI changes"), or the check itself. The required job `no addresses or local paths` fails unless the pull request's current head commit carries the commit status `ci-change-reviewed` = `success` (`docs/TESTING.md`, "CI changes"). The label of that name is not the gate.
- **Only the coordinator sets it, and only after both reviewers have checked the CI change itself for tampering at that same commit** (no step, environment, filter or ignore list that drops or fakes a test or a check): `gh api repos/:owner/:repo/statuses/<sha> -f state=success -f context=ci-change-reviewed`. Never the author. A status belongs to one commit, so after any push (a plain push, a fast-forward, a force-push) the new head needs its own read and its own status. `-f state=failure` on the same commit withdraws it.

### Documents

- **Do not commit `docs/handbook.html`** in a pull request, and never edit it by hand: it is generated from the documents (`python tools/build-handbook.py --inputs` lists them), and every docs pull request that rebuilt it conflicted with the next. CI's `handbook up to date` builds it on every pull request and merge group and fails only if it cannot be built (a chapter missing, untitled or empty, an open code fence, a link that leads nowhere); a page behind its documents is a notice. The `Handbook refresh` workflow commits the page, nightly, in a pull request of its own, and a pull request that changes the page together with anything else, or by hand, fails (`docs/notes/ci.md`, "The handbook").

## Conduct

Be direct about problems and respectful of people.
