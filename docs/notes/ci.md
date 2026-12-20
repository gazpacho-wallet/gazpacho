# Continuous integration

What `.github/workflows/ci.yml` runs, what each job guards, and how to run the same check on your own machine. Written 2026-11-12 with the CI hardening branch (PR 16); brought up to date the same day, after the transport, chain view and wallet transactions merged.

CI runs in two tiers (below): the fast tier on every push to a pull request that is ready for review (drafts run nothing), and the heavy tier as well in the merge queue (unless the group changes only documents), nightly, by hand, and on pull requests labelled `full-ci`. All jobs run in parallel on GitHub's `ubuntu-24.04` runners. Every job has a time limit, so that a real slowdown shows. The wallet break-checks run in a workflow of their own (`wallet-break-checks.yml`, below). Tests on demand, for agents and builders, run in `agent-run.yml` (below), not on a server.

## Tiers

Nothing that guards `main` is dropped: every required check still runs, for real, on the merge queue's merge commit before anything reaches `main`. What changed is when the slowest jobs run on a pull request.

- **Fast tier, every run:** `build (OFF)` and `build (ON)` with their shards and the shard-list check, `clang (plain)`, `clang (ASan+UBSan)`, `specification vectors`, `handbook up to date`, `imported SuperScalar files unchanged`, `no addresses or local paths`, `signer boundary`, `interface in a browser`, and the wallet break-checks (their own workflow, unchanged).
- **Heavy tier:** `clang MemorySanitizer`, the four `valgrind` shards and the job `valgrind`, `libFuzzer, 60 s per target`, `constant time (Debug build)`, the twelve node mutant shards and the job `node mutants`, the three signer mutant shards and the job `signer mutants`. Each has the same job-level `if:`; it is true when any of these holds:
  - the event is `merge_group` (the merge queue);
  - a push (`ci.yml` has no `push` trigger since 2026-12-08, see "Docs-only pull requests and no push run" below; the clause stays harmless);
  - `schedule`: nightly at 02:23 UTC;
  - `workflow_dispatch` with `tier` = `full` (the default; `fast` runs the fast tier only);
  - a pull request carrying the label `full-ci`;

  and, since 2026-12-18, only when the run is not a draft pull request's and not a merge group of plain documents (both below). The heavy jobs now `need` the job `which checks?`; each starts with `!cancelled()` (the aggregators `always()`), so they run when that job failed.

**Which jobs run, in each case (2026-12-18).**

| Run | Jobs that run | Skipped (a skip counts as a pass) |
|---|---|---|
| Draft pull request (any push) | none | every job of every workflow; the required checks of the matrix jobs (`build (OFF)`, `build (ON)`, the two `clang`) are not reported at all |
| Ready pull request (opened ready, pushed, reopened, or marked ready) | as before: `which checks?`, then the docs, targeted or full set below, the script checks, `signer boundary`, `wallet break-checks`, and the regtest and deep-checks smoke runs when their paths change | the heavy tier (unless `full-ci`) |
| Merge group of plain documents | `which checks?`, both gcc builds with their shards and the shard-list check, both `clang`, `interface in a browser`, `specification vectors`, `handbook up to date`, `imported SuperScalar files unchanged`, `no addresses or local paths`, `zero-balance gate kept and tested`, `signer boundary`, `wallet break-checks` (which does its work only if the group touches the wallet) | the heavy tier: `clang MemorySanitizer`, the four `valgrind` shards and `valgrind`, `libFuzzer, 60 s per target`, `constant time (Debug build)`, the twelve node mutant shards and `node mutants`, the three signer mutant shards and `signer mutants` |
| Merge group with anything else | every job, heavy tier included, as before | nothing |

**Draft pull requests run no CI (owner's approval, 2026-12-18).** GitHub's 20 concurrent runners were the bottleneck: a merge group runs 42 jobs (about 40 minutes of work, about two hours of waiting for runners), and every push to a draft pull request ran about 15 more that competed with the queue. Now every workflow that a `pull_request` starts (`ci.yml`, `wallet-break-checks.yml`, `regtest-helpers.yml`, `regtest-mass-exit.yml`, `deep-checks.yml`) lists the types `opened, synchronize, reopened, ready_for_review`, and every job tests `github.event.pull_request.draft != true` (in `ci.yml` each job itself; in the others the first job, which every later job needs). A push to a draft starts a run whose jobs are all skipped at once: no runner is used. Marking the draft ready for review (`ready_for_review`) starts the full `pull_request` run, exactly as a push to a ready pull request does, so the required checks are reported on the ready pull request as before. `ci-label.yml` does nothing on a draft either: `full-ci` and `signer-boundary-growth` take effect in the run that marking it ready starts (`full-ci` is in that event's labels; `signer boundary` reads its label through the API). A pull request opened ready runs as before; converting one back to a draft starts nothing. To test a draft's branch on GitHub's runners, dispatch `agent-run.yml` (below) with `suite=full` or `focused`; that is never a required check and gates nothing.

*What GitHub does with required checks on a draft.* A draft can be neither merged nor added to the merge queue, whatever its checks say. A job skipped by its own `if:` reports its check as skipped, which counts as a pass; a matrix job skipped that way reports one check with its name unexpanded (for example `clang (${{ matrix.name }})`), so no check of the required name exists. Marking the pull request ready runs on the same head commit, and for each check name GitHub uses the newest check run, so the ready run's results replace the draft run's skips. But a job that `needs` others gets its check run only when it starts: until then the draft run's skipped `build (OFF)` would have read as a pass while the ready run's shards were still building. So `build (OFF)` and `build (ON)` take their names from a one-entry matrix (`build: ["OFF"]`): on a draft they report no check of that name, and after the pull request is marked ready the required check stays expected until this run's result comes in. The `clang` jobs were matrix jobs already. The checks with no `needs` (the script checks, `signer boundary`, `wallet break-checks`) are queued the moment the ready run starts. The heavy-tier aggregators are skipped on ready pull requests without `full-ci` just as on drafts, so their result is the same. With `full-ci`, the draft run's skipped heavy checks read as a pass until the ready run reports them: `valgrind`, `node mutants` and `signer mutants` until their shards finish, and `clang MemorySanitizer`, `libFuzzer, 60 s per target` and `constant time (Debug build)` (which now need `which checks?`) for the minute or so before they start; nothing reaches `main` that way, because the merge queue runs all three on the merge commit.

**Docs-only merge groups skip the heavy tier (owner's approval, 2026-12-18).** In a `merge_group` run, `which checks?` (`tools/ci-changes.py`) fetches the group's `base_sha`, checks that the checkout is the group's `head_sha`, and lists `git diff --no-renames --name-only base_sha head_sha`. If every changed file is a *plain document*, the output `heavy` is `false` and the heavy jobs and their aggregators are skipped, which counts as a pass for the required `clang MemorySanitizer`, `valgrind`, `libFuzzer, 60 s per target`, `constant time (Debug build)`, `node mutants` and `signer mutants`. Every other job runs as in any merge group (the mode stays `full`): the builds, `clang`, the browser job and every cheap check. A plain document is a path that matches the pull requests' docs pattern (`docs/`, `spec/`, `specs/`, or `*.md`), is Markdown or HTML, and is not:
  - under `.github/` or `tools/`, a `CMakeLists.txt` or `*.cmake`, under an `include/` or `third_party/` folder or `core/superscalar/`, `core/gazpacho/` or `core/tree/` (the `full` paths of the pull requests' table);
  - in any `tests/` or `test/` folder, or under `fuzz/`;
  - a document a ctest reads: `spec/journal.md` (`journal_record_codes`, `journal_codes_unique`), `spec/watchtower.md` (`tower_wire_spec`), `spec/messages.md` (`signer_vectors`). The ctest `ci_changes` scans the CMake files and the scripts in the tree and fails when a test reads a document that is not on this list.

  So a script, C file, patch or JavaScript file under `docs/` runs the heavy tier, and so does any vector. The documents the cheap checks read (`specification vectors`: none, its vectors are in the script; `handbook up to date`: the Markdown files it renders; `no addresses or local paths` with the milestone-marker check: every file and `docs/MILESTONE-TEMPORARY.md`; `signer boundary` with check-tags and the signer vectors: `spec/PROTOCOL.md`, `docs/notes/signer.md`, `spec/messages.md`; the import check: `core/superscalar/IMPORT.md`) are checked in every merge group, documents only or not. Fails closed: a missing or malformed `base_sha` or `head_sha`, a base that cannot be fetched, a checkout that is not the group's head, a failed or empty diff, or a failed `which checks?` job all run the heavy tier. A group with any other file runs everything. The classes and every error case are tested by `tests/tools/test_ci_changes.py` (ctest `ci_changes`), which also checks that each job of `ci.yml` skips on a draft and that exactly the heavy jobs read `heavy`.

**Heavy checks at checkpoints (owner's decision, 2026-11-26).** Pull requests into the long-lived feature branches (`integration-slice1`, `composite-p6a`) run the fast tier only, like any other pull request. The heavy tier ran on those branches every night (`nightly.yml`, removed 2026-12-18 once both were fully merged into `main`); it runs when a long-lived branch goes to `main` through the merge queue, and on demand (`full-ci`, or `agent-run.yml` with `suite=heavy`). A heavy failure found nightly is traced to the pull requests merged into that branch since the night before; one found in the queue belongs to the queued branch. This replaced the earlier rule (review of #96, M-4) that ran the heavy tier on every pull request into those branches, which held more jobs than GitHub runs at once and queued every pull request behind the others. Coordinators: run the heavy tier on a feature branch before it is queued to `main` at a slice or release checkpoint.

**Why the required checks still work.** GitHub reports a job skipped by its own `if:` as a pass, and such a job does not block a merge even when its check is required ("Status checks" and "Troubleshooting required status checks" in GitHub's documentation). So on an ordinary pull request `clang MemorySanitizer`, `valgrind` and `libFuzzer, 60 s per target` show as skipped and passing, and the merge queue then runs them for real on the merge commit: a failure there takes the pull request out of the queue. Branch protection and the ruleset are unchanged, and no required job was renamed. The required `valgrind` keeps `always()` in its `if:` beside the tier condition: in the heavy tier it runs, and fails, when a shard failed or was cancelled; outside it, it is skipped with its shards. (A skipped matrix job shows as one check with its name unexpanded, such as `valgrind (shard ${{ matrix.shard }} of 4)`; none of those is required.) A dependent job that is skipped because a job it needs failed would also read as passing, which is why the required aggregators (`build (OFF)`, `build (ON)`, `valgrind`, `node mutants`, `signer mutants`) use `always()` and test the results themselves.

**The labels, when added (`ci-label.yml`).** `full-ci` runs `ci.yml` again (as a called workflow), heavy tier included, with the label in the event. Its checks are named `label / <job>`, so they neither satisfy nor hide the required checks of the pull request's own run, and they cancel nothing of that run; each label has its own concurrency group, so a second label's run never cancels the first. While `full-ci` stays on, every later push runs the heavy tier in the pull request's own run, under the required names. `signer-boundary-growth` re-runs the job `signer boundary` of the pull request's own CI run (the newest `ci.yml` run of its head commit that GitHub lists for that pull request's number), after that run has finished, unless the job already passed; the job reads the label through the API, so the required check itself changes with the label. A fork's pull request gets a read-only token there, so a maintainer re-runs the job by hand. Any other label starts nothing but skipped jobs. The coordinator's rule for a branch other than `main`: wait for the fast tier on a pull request into a feature branch and list every red job's failing tests; the heavy tier is checked on the branch at checkpoints (above).

**Aggregators.** `valgrind`, `node mutants` and `signer mutants` each `need` their jobs and have `always()` beside the tier condition: in the heavy tier they run, and fail, when any of their jobs failed or was cancelled; outside it they are skipped with them. `constant time (Debug build)` is one job with one fixed name. All four are required checks on `main` (`valgrind`, and since the owner's decision after #96, `node mutants`, `signer mutants` and `constant time (Debug build)`); outside the heavy tier they are skipped, which counts as a pass.

**Branches without a merge queue run the pull request's own workflow files.** A `pull_request` run uses the workflows of the pull request's merge commit, so a pull request can change the checks that judge it: edit `ci.yml`, the build action or `ci-label.yml`, and its own run runs the edited version. Into `main` the merge queue runs the queue's merge commit, but that commit holds the same edited files, so review of every change under `.github/` is what guards it there too. Into `integration-slice1` and `composite-p6a`, which have no queue, the pull request's own run is the only gate. So a change under `.github/` needs a reviewer who checks the workflows themselves, whatever the base. (A `CODEOWNERS` entry for `.github/` would make GitHub ask for that review; that is the owner's decision.)

**`signer boundary` in each case.** On a pull request (labelled `full-ci` or not) it compares the allow list with the merge base and reads `signer-boundary-growth` through the API when the job runs (so a re-run sees a label added since); if that lookup fails, it fails closed: the list may not grow. In the queue it compares with the queue's `base_sha` and reads the label through the API, failing closed. In the nightly run or a dispatch it runs `--no-growth` without a base, as a push to `main` did while there was a push trigger.

**Docs-only pull requests and no push run (2026-12-08).** GitHub's runners were the bottleneck: about 21 jobs per `ci.yml` run against about 20 concurrent jobs for a public repository. Two changes cut the queue without changing what is tested on code before it reaches `main`:

- *No push run.* `ci.yml` and `wallet-break-checks.yml` no longer run on a push to `main`. Every change reaches `main` through the merge queue, which has already run every required check on that exact merge commit, and the nightly run covers `main` again. The ccache entries are now saved by the nightly run only, so a pull request may restore a cache up to a day old.
- *Docs-only pull requests.* The first job, `which checks?` (`tools/ci-changes.py` since 2026-12-18), lists the files the pull request's merge commit changes against its base (`git diff --no-renames HEAD^1 HEAD`). If every one is under `docs/`, `spec/` or `specs/`, or ends in `.md`, the mode is `docs`: the build shards, the shard-list check, the targeted build and `interface in a browser` are skipped, and the steps of the two `clang` jobs are skipped (a matrix job skipped by its own `if:` would report its name unexpanded, and the required `clang (plain)` would never report). The document checks still run: `no addresses or local paths`, `specification vectors`, `handbook up to date`, `imported SuperScalar files unchanged`, and `signer boundary` (which carries check-tags); so does `wallet break-checks`, which scopes itself.

**Targeted pull requests (owner's decision, 2026-12-08).** The full suite runs in the merge queue; a pull request runs only what its change can reach. `which checks?` maps each changed file that is not a document to an area of the table in `ci.yml` (one place); the mode is `targeted` when every file is in an area, `full` otherwise.

| Area | Paths | ctest families (a test named `F` or `F_*`) |
|---|---|---|
| exit | `core/exit/`, `tests/exit/` | exit |
| core | `core/funding/`, `core/node/`, `core/lobby/`, `core/signing/`, `sim/`, `tests/{funding,node,lobby,signing,sim}/` | funding, node, lobby, sim, rng, signing, round, journal, program, signer |
| signer | `signer/` | signer, program |
| wallet | `wallet/` | wallet, signer, program |
| chain | `ports/chain/` | chain, wallet, signer, program |
| net | `ports/net/`, `tests/net/` | net, api, funding, fuzz_tree, node, signer, signing, round, program |
| storage | `ports/storage/`, `tests/journal/` | journal, storage, signer, program |
| api | `ports/api/`, `web/`, `tests/api/`, `tests/web/` | api, web, node, signer, program |
| program | `program/`, `tests/program/` | program, node, signer |
| tree tests | `tests/tree/` | tree, fuzz_tree, exit, signer |

Always `full`: any `CMakeLists.txt` or `*.cmake`, `.github/`, `tools/`, any `include/` directory (shared headers), any `third_party/`, `core/superscalar/` (imported), `core/gazpacho/` and `core/tree/` (every area uses them), and any path in no row (for example `fuzz/corpus/`, `tests/check.h`, `tests/core/`, `tests/tools/`). The families were derived from CMake's target graph (the File API's per-target sources and dependencies, every `#include` resolved through each target's include directories, and each test's command): a family is listed for an area when any of its tests builds or runs a file of that area. Checked on 2026-12-08: over every (test, file) pair, 14,463 of them, no test that reaches an area's file falls outside that area's families. Rows are deliberately whole families, so a new test of a family is picked up without editing the table. A new directory falls into `full` until it gets a row.

In `targeted` mode the job `targeted build` runs twice, `gcc-off` (Release, `GZ_WERROR=ON`) and `gcc-on` (Release, `GZ_WERROR=ON`, ASan+UBSan). Each builds every target and runs `ctest -LE slow -R <families> -E '^valgrind_' --no-tests=error`. The `gcc-off` job also runs the two ThreadSanitizer checks when `ports/chain/` or `program/` is touched. The build shards, the shard-list check and the clang jobs' steps are skipped. `interface in a browser` runs only when the families include `program` or `api`. `build (OFF)` and `build (ON)` pass in this mode only if the targeted build passed. The heavy tier was already skipped on pull requests; `wallet break-checks`, `Regtest mass exit` and `Regtest helpers` already run their work only when their own paths change.

**Never skipped.** The merge queue, the nightly run and a dispatch are always `full`: the classifier says so, and every skip condition also tests `github.event_name == 'pull_request'`. The one exception is the heavy tier in a merge group of plain documents (above); the nightly run and a dispatch always run it. A pull request labelled `full-ci` is always `full` (and runs the heavy tier too). The classifier fails closed: no merge commit, a failed or empty diff, an unmapped path, or a failed `which checks?` job all mean `full`, and the build jobs run even when that job failed.

**Nightly.** A schedule runs on the default branch only. The nightly run of `ci.yml` is the full run of `main`. `nightly.yml`, which also started `ci.yml` with `tier=full` on `integration-slice1` and `composite-p6a`, was removed on 2026-12-18: both branches are fully merged into `main` (nothing ahead, 1,100 to 1,600 commits behind), and its daily runs held up to 60 jobs of GitHub's runners while the merge queue waited. A future long-lived branch gets its nightly heavy run back by restoring that workflow with the branch in its list.

**By hand:** `gh workflow run ci.yml -R gazpacho-wallet/gazpacho -r <branch> -f tier=full` (or `tier=fast`).

## Agent runs (`.github/workflows/agent-run.yml`)

Tests on demand on GitHub's runners, for agents and builders, instead of a server: no SSH, no waits, up to 20 jobs at once. Started only by `workflow_dispatch`, so only by someone who can write to the repository; never a required check. Inputs:

- `ref`: a branch of this repository, or a full commit SHA reachable from one. The plan fetches this repository's branches only (no pull request refs, no tags, no lazy fetching) and refuses anything else, so a fork's commit is never built here;
- `suite`: `focused` (one build, `ctest -R <regex>`), `full` (the fast tier: both gcc builds unsharded with the ThreadSanitizer steps and the scale check, both clang builds, the browser job, the script checks, the wallet break-checks), `heavy` (the heavy tier, sharded as in CI), `mutants` (the named mutants only) or `playwright` (the browser job);
- `regex`: the `ctest -R` pattern (required for `focused`; it narrows `full` and `heavy`, and is a spec-file filter for `playwright`); `exclude`: `ctest -E`;
- `mutants`: names from `tests/node/mutants.txt` or `signer/tests/mutants.txt`, space-separated; each is looked up and run by its own runner, and an unknown name fails the plan;
- `sanitizer` (`focused` only): `none` (the gcc build), `asan` (gcc with ASan+UBSan) or `msan` (clang MemorySanitizer);
- `build_type`: a choice, `default` (the build's own) or a `CMAKE_BUILD_TYPE`.

Every build goes through the action `.github/actions/gz-build`, the same one `ci.yml` uses, taken from the branch the workflow runs from (`-r`, normally `main`), so an agent's build is CI's build applied to `ref`. The valgrind shards use `tools/ci-valgrind.py` (CI's list of shorter cases) from `ref` when it has one; otherwise main's copy with `--known-only`, which leaves out the arguments of tests `ref`'s build does not register (main may have added tests a feature branch does not have yet), while every test `ref` registers still runs under memcheck. Each job writes a step summary with the passed and failed test names and the tail of each failure's output (`tools/ci-summary.py`, from ctest's and Playwright's JUnit output, or from the valgrind and mutant runners' result lines), and keeps its log, JUnit files, `build/Testing` and the program tests' logs as the artifact `agent-run-<job>` for 7 days. Token: `contents: read`. It restores main's caches and never saves any. One run at a time per exact set of inputs and workflow branch: a newer identical dispatch cancels the stale one; runs that differ in any input never cancel each other.

    gh workflow run agent-run.yml -R gazpacho-wallet/gazpacho -r main -f ref=<sha> -f suite=focused -f regex='^program_'
    gh run list -R gazpacho-wallet/gazpacho --workflow agent-run.yml -L 1
    gh run view <id> -R gazpacho-wallet/gazpacho --log-failed
    gh run download <id> -R gazpacho-wallet/gazpacho -n agent-run-focused

Agents iterate on `focused` runs and do one `full` run before asking for review; push work in progress to a branch (`wip/<name>`) to test it.

## Caches

Caches only save time; none changes what is tested.

- **ccache.** Every C job of `ci.yml` (not the mutant runners, which build their own trees) builds with `-DCMAKE_C_COMPILER_LAUNCHER=ccache`, except in the merge queue. The cache is kept with `actions/cache`, keyed by the runner image, the compiler, the build type, the sanitizer and the build configuration, plus the run; a job restores the newest entry of its key. ccache hashes the compiler, every flag and every preprocessed input of a compilation, and failed compilations are never cached. Entries are saved only by the nightly run (and by a push to `main`, which no longer starts `ci.yml`) (one job per configuration: shard 1 of the gcc builds, shard 0 of valgrind); pull requests, dispatched runs and agent runs restore but never save.
- **Two pinned tarballs.** libsodium and utf8proc, the release tarballs `ports/storage/crypto/CMakeLists.txt` pins by SHA-256, are cached under a key made of those hashes: two regular files, never extracted by the action, with no git metadata. On every use the action checks that the folder holds exactly those two files, each with its pinned SHA-256, and only then passes `-DGZ_DEPS_DIR`; CMake checks each SHA-256 again before extracting. secp256k1-zkp is not cached: CMake fetches it at its pinned commit, as before (review of #96, M-3). If anything does not match, or a fetch fails, CMake fetches the tarballs itself.
- **OpenSSL for MSan**, as before: built from its hash-checked source and cached under its version, except in the merge queue, which builds it every time.
- **The merge queue uses no cache at all.** It neither restores nor saves ccache, the tarballs or OpenSSL, and builds without the ccache launcher: the result that gates `main` depends on no cache entry (review of #96, M-2). Neither do pull requests into `integration-slice1` or `composite-p6a`, which have no queue: their own run is their gate.
- **Who can write a cache main reads.** A pull request's run, from a fork or not, can only write its own scope (`refs/pull/N/merge`), which `main` and the queue never read, and with these rules it saves nothing at all. `main`'s scope is written only by the nightly run (pushes to `main` no longer run `ci.yml`), which build reviewed code. An agent run executes under the scope of the branch it is dispatched from, so `agent-run.yml` builds only this repository's branches, never a fork's commit, and never saves; even so, the queue reads no cache, so nothing in any cache can change the result of a required check in the queue.

## Rules for the workflow file

- **Read-only token.** `permissions: contents: read` at the top. No job needs to write to the repository; a job that ever does must ask for exactly that permission itself, in that job.
- **Actions pinned by commit.** Every third-party action is named by its full 40-character commit SHA with the release in a comment, for example `actions/checkout@3d3c42e5... # v7.0.1`. A tag can be moved by whoever controls the action's repository; a commit cannot. To update, look up the new tag's commit with `gh api repos/<owner>/<action>/git/ref/tags/<tag>` (if `object.type` is `tag`, follow `object.url` to the commit) and change the SHA and the comment together.
- **No stored credentials.** Every checkout uses `persist-credentials: false`, so the token is not left in `.git/config` for later steps.
- **Downloads are pinned by hash.** The OpenSSL source for the MSan job is checked against its SHA-256; the handbook's Markdown renderer is installed with `pip --require-hashes` from `tools/handbook-requirements.txt`.
- **Tests run in parallel.** The gcc, clang and MSan jobs run `ctest -j "$(nproc)"` (4 on GitHub's runners), so they stay inside their limits on a slow runner without raising them. A test that cannot share the machine says so in CMake: the program tests that pick their port with `free_port()` (bind port 0, close, listen on that number later) hold the lock `gzp_free_port` and run one after another (with `program_two_process`, whose later hosts listen again on the number its first host was given); `program_chain_watch` is `RUN_SERIAL` (its wait for the worker's BUSY answer flaked under load); and the wallet break-checks are `RUN_SERIAL` (they build and test with `-j4` themselves). `valgrind_signing` (the build without sanitizers) is `RUN_SERIAL` too: alone it takes about 450 s of its 600 s limit, and beside three other tests it ran out. PR 51's `program_api` and `program_api_limits` pick ports with their own `free_port()` and must join `gzp_free_port` when PR 51 merges. Every other test makes its own folder (`mkdtemp`, or a folder of its own in the build directory) and listens on port 0 with the socket the kernel gave it. A new test that uses a fixed port, a shared folder or the whole machine must get a `RESOURCE_LOCK` or `RUN_SERIAL` too.
- **Program logs on failure.** When a test fails in the gcc, clang or MSan job, the logs that the program tests' processes write under `build/program` (`*.log`, one per process) are kept as the artifact `program-logs-<job>` for 7 days: `gh run download <run-id> -p 'program-logs-*'`.
- **The merge queue.** Every workflow that gives a required check also runs on `merge_group`, so the queue gets its results on the merge commit it builds. A step that reads a pull request's context uses the queue's own there: the wallet break-checks compare with `github.event.merge_group.base_sha` instead of the pull request's base. A queue run is never cancelled by a newer push.
- **Stale runs are cancelled.** A new push to a pull request cancels that pull request's run in progress, in `ci.yml`, `wallet-break-checks.yml`, `regtest-mass-exit.yml` and `regtest-helpers.yml` alike; a label never does (each label's run has a group of its own). Runs on `main`, merge queue runs and nightly runs are never cancelled. The event is part of the concurrency group, so a nightly or dispatched run never waits behind a push's run of the same branch.
- **Builds through one action.** Every C job installs, configures and builds through `.github/actions/gz-build`; `configs.sh` there holds each build's packages and options. A change there changes what CI checks and is reviewed as such.

## The jobs

### build (OFF) and build (ON): gcc, the original job

Sharded so that each runner stays well inside the 30-minute limit: `build (OFF)` runs as three shards (`build (OFF, shard 1)`, `shard 2`, `shard serial`) and `build (ON)` as two. `tools/ctest-shard.py` makes each shard's `ctest -R` list: the tests by name, round robin, with the tests joined by a fixture kept in one shard (ctest adds a fixture's setup test to any run that needs it, so a split fixture ran `program_lobby` twice), and `valgrind_signing` alone in the shard `serial` (it is `RUN_SERIAL`, about 7.5 minutes). Each shard prints and uploads the list it runs, and the job `build shards cover every test once` fails if the union of a build's lists has a test twice or misses one of `ctest -N -LE slow`. The ThreadSanitizer steps and the scale check run in shard 1. The jobs named `build (OFF)` and `build (ON)`, the required checks, pass only if every shard of theirs passed and that check did.

Guards: the whole tree builds with gcc 13 and every CTest test passes, once without sanitizers and once with AddressSanitizer and UndefinedBehaviorSanitizer (`-DGZ_SANITIZE=ON`), except the wallet break-checks (label `slow`, `-LE slow`). The build without sanitizers runs the core and simulator tests a second time under valgrind. Both builds also run the transport's interop test (`-DGZ_INTEROP_PY=ON`, with Ubuntu's `python3-cryptography`): `gz-net` against the independent Python peer in `tests/net/interop/`, over BOLT 8 and over BOLT 1's `init`, ping and pong with factory messages, in both roles. Then the scale check: one small tree and the two upstream defect reproductions.

The lobby connections' keep-alive runs here as `net_keepalive`: two processes hold one connection for 4 seconds with a ping every 100 ms. The same test at the real values (a ping every 15 s, a 30 s pong timeout, six minutes) is registered only with `-DGZ_LONG_TESTS=ON` and is not run in CI.

### interface in a browser

Guards: the local web interface (`web/`, stream S10) works in a real browser against `gz-api-fake`, the API server with the fake backend and the interface compiled in. Playwright drives Chromium through every Slice 1 flow (`tests/web/`: first run and the 24 words, sign-in and lock, conditions, lobbies, the signing moment and its refusals, hosting, the factory, node busy, the chain view in doubt, the event stream dropping), checks that no page makes a request to any host but the local API and that the words leave the page, and then runs the API server's own browser checks (`tests/api/browser/`), which no job ran before. The job builds only the `gz-api-fake` target. Playwright is installed with `npm ci` from `tests/web/package-lock.json`, which pins every package by hash; the Chromium build is the one that Playwright version names (downloaded by Playwright, not pinned by a hash of ours). The static rules for the interface's files run in every build as the CTest test `web_static_check`.

End to end: the job builds `gazpacho-test` too and sets `GZ_PROGRAM`, so `tests/web/multiprocess.spec.mjs` drives real program processes, a host and its members, through their own interfaces to the ready check, with a refusal seen by the host. In CI the spec may not be skipped for want of the program (it throws without `GZ_PROGRAM`). On `main` it is still marked `fixme` until P6a (the core's lobby view objects) merges; on `composite-p6a` it runs, with three members. The job is not required.

Locally: `tests/web/README.md`. Run it on a server or in CI, never on a workstation holding a wallet.

### wallet break-checks (`.github/workflows/wallet-break-checks.yml`)

Guards: `wallet/tests/break-checks.sh` damages one wallet protection at a time (about 110 faults) and requires a wallet test to fail. For each fault it rebuilds only the wallet's directory (`make -C build/wallet`, which builds the wallet tools as well) and runs only the wallet's tests (`ctest -R '^wallet_'`, less `wallet_tx_tool_chain`, which waits on the chain port's retry pauses and runs once in the baseline): nothing else in the tree links the wallet, so no other test could notice a wallet fault. A run takes a few minutes, under a 30-minute limit.

When: nightly at 03:17 UTC, in the merge queue, by hand (`workflow_dispatch`), and on every pull request. On a pull request the job always runs and always reports, but does the work only if the request changes `wallet/`, `tools/gz-wallet-*`, the root `CMakeLists.txt` or this workflow; otherwise it passes at once. That is what lets it be a required check without making every other request wait. Whether it is required is set in branch protection, not here.

Locally:

    cmake -B build -DCMAKE_BUILD_TYPE=Release -DGZ_SANITIZE=OFF -DGZ_INTEROP_PY=ON   # or ON
    cmake --build build -j
    ctest --test-dir build --output-on-failure --timeout 600
    ./build/tree_shapes 64 8,ps 0 && ./build/tree_shapes defects

### imported SuperScalar files unchanged

Guards: `core/superscalar/` stays byte for byte what `core/superscalar/IMPORT.md` records. `tools/check-import.sh` recomputes the SHA-256 of every file in the table and fails if one differs or is missing, or if a file is present that the table does not list. Imported files are never edited (CONTRIBUTING.md, checklist item 19); before this job nothing noticed an edit. A deliberate re-import goes through `tools/update-import.sh`, which rewrites the table, so the two always change together.

Locally: `sh tools/check-import.sh`

### no addresses or local paths

Guards: no tracked file names a real machine or someone's computer. `tools/check-no-addresses.py` reads every file `git ls-files` lists, except `core/superscalar/` and binary files, and fails on:

- an IPv4 address other than `127.0.0.1`, the unspecified address, and the three documentation ranges of RFC 5737;
- a Windows user path (a drive letter followed by the Users folder) or the Windows per-user application data folder.

Version numbers with four parts are not addresses: a match that is part of a longer dotted run, touches letters, or follows "v", "version", "release", "since" and similar words is skipped. A line that must hold an address on purpose, such as a test input the code is meant to refuse, carries the marker `address-check: allow` in a comment; use a documentation address instead wherever one will do. A file that is not an address and is not covered by these rules goes in the script's `ALLOWED` set with a reason.

Locally: `python -I tools/check-no-addresses.py` (or name files, relative to the repository root).

### specification vectors

Guards: `tools/spec-vectors.py` runs to the end and its own self-checks pass (the BIP 340 test vector, the split and funding rules, and its other asserts). The job runs `python3 -I tools/spec-vectors.py` and fails on a non-zero exit.

**What it does not guard:** the script reads no specification. It prints the vectors; it does not compare them with the hex printed in the specifications. A vector edited by hand in a specification, or a change to the script whose output was never pasted back, passes this job. That comparison is still done by hand, in review. A check that compares the two is not scheduled (`TESTING.md`, Part 2).

The script has been on `main` since PR 13 (the Slice 1 specifications). On a branch without it the job prints a notice and passes. The script uses the standard library only; its elliptic-curve arithmetic is pure Python, so it takes about five minutes (`specs-slice1`, checked by hand on 2026-11-12: exit 0).

Locally: `python -I tools/spec-vectors.py`

### handbook up to date

Guards: `tools/build-handbook.py` builds the page from the documents on every pull request and in the merge queue, and `docs/handbook.html` on `main` is caught when it falls behind them. The job installs the pinned Markdown renderer, runs the generator (a failure fails the check on every event) and compares the page with `git diff`. The two lines that carry the build date (the "Built on" sentence and the `"built"` field) are ignored with `git diff -I`, so a page built yesterday from the same Markdown matches.

Since 2026-12-15 (pull request ci-flow) the comparison is strict only on the nightly run on `main` and on a dispatch; on a pull request and in the merge queue a page behind its documents is reported as a notice and passes. Pull requests no longer commit the page: 23 of the merges of `main` into branches from 2026-12-08 to 12-15 had to resolve `docs/handbook.html` by hand, because every docs pull request rebuilt the same file. The check keeps its name, which branch protection requires.

### The handbook

The coordinator regenerates `docs/handbook.html` when the nightly run says it is behind (or before a release), in a pull request of its own that changes nothing else:

    python -m pip install --require-hashes -r tools/handbook-requirements.txt && python tools/build-handbook.py && git add docs/handbook.html

Revert to the strict check on pull requests: in `ci.yml`, job `handbook`, set `STRICT` to `true`.

### clang (plain) and clang (ASan+UBSan)

Guards: a second compiler. clang 18 builds the tree with the same `-Wall -Wextra -Werror` on new code, then runs the tests, once without sanitizers and once with AddressSanitizer and UndefinedBehaviorSanitizer. clang's warnings and its sanitizer instrumentation differ from gcc's, and the known-trace digest is checked on a second compiler. The wallet break-checks are left out (`-DGZW_BREAK_CHECKS=OFF`, `-LE slow`); they run in the gcc build.

Locally (Linux, clang 18 and its runtime libraries installed):

    CC=clang-18 cmake -B build-clang -DCMAKE_BUILD_TYPE=Release -DGZ_SANITIZE=ON -DGZW_BREAK_CHECKS=OFF
    cmake --build build-clang -j
    ctest --test-dir build-clang --output-on-failure -LE slow

### clang MemorySanitizer

Heavy tier. Guards: reads of uninitialised memory, which neither ASan nor valgrind reports precisely (checklist item 23). MSan needs every library the tests call to be built with it, or it reports the bytes that library returns as uninitialised. So:

- secp256k1-zkp is built from source by our CMake anyway; the job passes the MSan flags through `CMAKE_C_FLAGS`, which reach it, and turns off its x86-64 assembly (`-DSECP256K1_ASM=OFF`), whose writes MSan cannot see.
- OpenSSL is built from the 3.0.22 release source (libcrypto only, static, `enable-msan no-asm`), checked against its SHA-256, and cached between runs (`actions/cache`), so only the first run after a change of version pays the few minutes it takes.
- The C library is handled by MSan's own interceptors. Not all of it: the fortified `__*_chk` forms are not intercepted, so libsodium is built without `_FORTIFY_SOURCE` here (see "libsodium and utf8proc in every job" below).

All tests run except the slow wallet break-checks, including the symbol checks (core isolation, wallet no-I/O), which already know the sanitizers' own symbols.

Locally (Linux, clang 18):

    curl -fsSLO https://github.com/openssl/openssl/releases/download/openssl-3.0.22/openssl-3.0.22.tar.gz
    echo "67ebca7e50d17383028045486653492195b83db95f8558709701bb47b5c1ef81  openssl-3.0.22.tar.gz" | sha256sum -c
    tar xzf openssl-3.0.22.tar.gz && cd openssl-3.0.22
    ./Configure linux-x86_64-clang enable-msan no-asm no-shared no-tests no-module \
      --prefix="$HOME/openssl-msan" --libdir=lib CC=clang-18 \
      CFLAGS="-fsanitize-memory-track-origins -fno-omit-frame-pointer -g -O1"
    make -j"$(nproc)" build_libs && make install_dev && cd -
    CC=clang-18 cmake -B build-msan -DCMAKE_BUILD_TYPE=RelWithDebInfo -DGZW_BREAK_CHECKS=OFF \
      -DCMAKE_C_FLAGS="-fsanitize=memory -fsanitize-memory-track-origins -fno-omit-frame-pointer" \
      -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=memory" -DSECP256K1_ASM=OFF \
      -DOPENSSL_ROOT_DIR="$HOME/openssl-msan" -DOPENSSL_USE_STATIC_LIBS=TRUE
    cmake --build build-msan -j
    ctest --test-dir build-msan --output-on-failure -LE slow

### valgrind

Guards: memory errors and definite leaks in the compiled tests, on a build with no sanitizer (so it sees the code as shipped, at `-O2`). `tools/valgrind-tests.py` asks CTest for the registered tests and runs each one whose command is a program built in the build directory under `valgrind --error-exitcode=99 --leak-check=full --errors-for-leak-kinds=definite --track-origins=yes`, with the same arguments. Tests run through `sh` or Python are listed and skipped: valgrind would check the shell, not our code. Tests run one per processor in parallel. The job runs as four shards side by side (`valgrind (shard I of 4)`, `--shard I/4`), each under the same 60-minute limit, so every test still runs under memcheck exactly once. The shards are split by measured time, not by name: `tools/valgrind-weights.json` holds each test's seconds under memcheck in CI (the largest seen; a test it does not list counts as its `default_s`, 180 s, about the 90th percentile), and the tests are dealt longest first, each to the shard with the least time so far; within a shard the longest start first. Every shard computes the same split and checks, before running, that the shards hold each selected test exactly once. Each shard also writes a manifest (the selection, its tests, the tests that ran), and the job named `valgrind`, the required check, passes only if all four shards passed and `tools/valgrind-tests.py --check-manifests` finds one selection, shards 0 to 3 once each, and every selected test run exactly once between them. To refresh the weights after tests are added or grow, from a green merge-queue or `main` run: `python3 -I tools/valgrind-weights.py --run RUN_ID` (one `gh run view --log`), and commit the file. Why four (2026-12-17): name-order thirds had drifted to 13 to 60 minutes (run 50007742131 was cancelled at 60), because `signing_wide_items` alone took 46 minutes; it is now four CTest entries, one per case (`signing_wide_items_e64_8`, `_e64_binary`, `_slots`, `_ceiling`, read from the test's own `ITEMS_CASES` list), which run exactly the cases it ran. The tests take about 354 minutes under memcheck in all, four at a time on a 4-core runner: three shards would be about 29.5 minutes of tests each plus about 3.5 of build, too close to 35; four are about 22, and the longest single test (`program_wport`, 17 to 27 minutes) bounds a shard anyway, so a fifth runner would buy little. The constant-time step runs in shard 0. The 1,000-seed simulator run took eight minutes under valgrind, so this job runs it with 200 seeds of the same length (`--args "sim_seeds=200 400 1 0"`); every other build runs all 1,000. Before this job, valgrind ran only in `m1a-followup`'s copy of the workflow.

Heavy tier. The list of shorter cases is in `tools/ci-valgrind.py`, which `agent-run.yml` uses too; with `--include` or `--exclude` it passes only the `--args` of the tests selected.

Locally (Linux, valgrind installed):

    cmake -B build-vg -DCMAKE_BUILD_TYPE=RelWithDebInfo -DGZW_BREAK_CHECKS=OFF
    cmake --build build-vg -j
    python -I tools/ci-valgrind.py build-vg [--include REGEX] [--exclude REGEX] [--shard I/N]

The storage layer's E2r test (Argon2id at 256 MiB, `storage_vector_e2r`) is excluded here: it is E2's code at more memory and takes minutes under memcheck. A second step runs `storage_ctime`, the constant-time check: `sc_test_ctime` marks the passphrase key, MSK, the seed and the words' entropy undefined and runs every storage operation that holds them under memcheck, so a branch or index on a secret is an error (libsecp256k1's method). Its CTest command is `ports/storage/crypto/tests/ctime-check.py`, so `valgrind-tests.py` lists it as skipped; the step runs it, and fails if it was not registered (valgrind, its headers or Python missing). The checker runs memcheck with no suppression file and its errors written as XML, and allows exactly one source line: libsodium 1.0.22's `if (ret != 0)` after the constant-time tag comparison (`aead_xchacha20poly1305.c` line 111, reached from `sc_unseal`), whose outcome is public. Any other error, or that branch at another line, fails. A suppression file could name only the function, which after a libsodium upgrade would hide any new secret-dependent branch in it (review A, L5); a libsodium upgrade has to re-check the line. libsodium is built with `-g` in every job for this.

### libsodium and utf8proc in every job

The storage layer (`ports/storage/crypto`, from PR S6) links libsodium 1.0.22 and utf8proc 2.12.0. CMake downloads both while building and checks each against the SHA-256 pinned in `ports/storage/crypto/CMakeLists.txt`; nothing is taken from the distribution, so every job builds the same code with no extra install step. libsodium is configured with the job's compiler and `CMAKE_C_FLAGS` (so the MSan and fuzz jobs instrument it) and `--disable-asm`. `GZ_SANITIZE` adds its flags with `add_compile_options`, which does not reach libsodium's own build, so with `GZ_SANITIZE=ON` the same `-fsanitize=address,undefined -fno-sanitize-recover=undefined` go to libsodium's `CFLAGS` and `LDFLAGS` as well: the gcc and clang ASan+UBSan jobs instrument libsodium too (review A, L4; before, they checked our code only, against an uninstrumented `libsodium.a`). utf8proc is built by our CMake (`FetchContent`), so every option reaches it; it is fetched as its release asset `utf8proc-2.12.0.tar.gz`, not GitHub's generated tag archive, whose bytes GitHub has changed before. Under MSan two more things change, through `CPPFLAGS`. Fortification is off (`-D_FORTIFY_SOURCE=0`): on glibc libsodium's configure otherwise adds `-D_FORTIFY_SOURCE=3`, clang then compiles each `memcpy` whose destination size is known only at run time as a call to glibc's `__memcpy_chk`, and MSan does not intercept that function, so the bytes it writes stay "uninitialised" in MSan's view; that is why Argon2's output (written by `store64_le` in `argon2_finalize`) and every key and tag derived from it were reported. And the SIMD paths are left out (their `HAVE_*INTRIN_H` definitions undefined), so the code checked is the reference code whatever the runner's CPU. Every other job builds libsodium as its configure sets it, SIMD paths and fortification included. `-DGZ_DEPS_DIR=<folder>` uses local copies of the same tarballs instead of downloading. `tools/verify-libsodium.sh` repeats the minisign check of the tarball against libsodium's published key before a version change; `docs/notes/storage-crypto.md` records it.

### Chain worker under ThreadSanitizer

A step of the `build (OFF)` job, not a job of its own. Guards: the chain worker thread and the loop share two queues, a watch mirror and a generation counter under one mutex (`ports/chain/chainw.c`); a data race or a lock-order problem there shows only under a race detector. `tools/chain-tsan.sh` compiles the chain library and `ports/chain/tests/test_chainw.c` with `-fsanitize=thread` in a scratch directory and runs the test, in which loop calls, server changes, resets and shutdown race for 40 rounds. ThreadSanitizer does not mix with the other sanitizers, hence its own small build. The step first lowers `vm.mmap_rnd_bits` to 28, because the default of the runner kernel leaves ThreadSanitizer too little room to map its shadow memory.

A second step, `tools/pchain-tsan.sh`, builds the program's chain adapter (`program/pchain.c`) with the chain port and its libcurl transport under ThreadSanitizer and runs `tests/program/test_pchain_threads.c` against a local Esplora stub (`tests/program/pchain_threads.py`): the loop asks for a script's outputs, as `--check-chain` does, again and again while the chain worker polls the tip. Guards: no chain client is used by two threads (docs/notes/integration.md B11, where a shared client corrupted the heap). The stub also checks that the worker's polls and the lookups interleaved, so a run that never overlapped does not pass.

### libFuzzer, 60 s per target

Heavy tier. Guards: every parser of outside input keeps being fuzzed (checklist item 20), with coverage guidance, ASan and UBSan. The job looks for `LLVMFuzzerTestOneInput` in the C sources. If there is none (a branch from before PR 10), it prints a notice and passes. Otherwise it builds the tree with clang, `-fsanitize=fuzzer-no-link,address,undefined` and `-DGZ_LIBFUZZER=ON`, and `tools/run-fuzz.sh` runs every executable named `fuzz_*` for 60 seconds. It fails on any crash, leak, sanitizer report or 10-second input, and libFuzzer prints the failing input in the log. If the sources define fuzz targets but no `fuzz_*` executable was built, it fails, so a target cannot drop out of the job by being renamed.

The targets on `main` today: `fuzz_noise` and `fuzz_tlv` (the transport's BOLT 8 and TLV decoders, since PR 10) and `fuzz_tx_parse` (the wallet's transaction parser, since PR 11). The storage layer adds `fuzz_sc_keyfile`, `fuzz_sc_frame` (journal entries and header), `fuzz_sc_mark` (mark and guard files) and `fuzz_sc_export` (exports, their bodies and the attempts file). The chain view's fuzz test (`chain_fuzz`, `ports/chain/tests/test_fuzz.c`) has only a plain driver: it runs as a CTest test in every build, but not in this job.

How a branch adds a fuzz target. The targets on `main` are built both ways: with a plain driver as a CTest test normally, and in the libFuzzer form when `GZ_LIBFUZZER` is ON (declared once, at the top of `CMakeLists.txt`). A new target does the same:

1. Name the executable `fuzz_<name>` and define `int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)` in its source. Keep `main` in a separate driver file.
2. In CMake, when `GZ_LIBFUZZER` is ON, build the target without the driver and link it with `-fsanitize=fuzzer`, and do not register the plain-driver CTest test:

       if(GZ_LIBFUZZER)
         add_executable(fuzz_tlv tests/net/fuzz_tlv.c)
         target_link_options(fuzz_tlv PRIVATE -fsanitize=fuzzer)
       else()
         add_executable(fuzz_tlv tests/net/fuzz_tlv.c tests/net/fuzz_main.c)
         add_test(NAME net_fuzz_tlv COMMAND fuzz_tlv 200000)
       endif()
       target_link_libraries(fuzz_tlv PRIVATE gazpacho_net)

3. Optionally commit a starting corpus as `fuzz/corpus/<name>/` (one small file per interesting input). The job fuzzes a scratch copy and never writes to the repository.
4. When the job finds something, add the input to the corpus or to a unit test with the fix.

Each target costs 60 seconds of the job; past about twelve targets, lower the time per target in the workflow or split the job.

Locally (Linux, clang 18):

    CC=clang-18 cmake -B build-fuzz -DCMAKE_BUILD_TYPE=RelWithDebInfo -DGZW_BREAK_CHECKS=OFF -DGZ_LIBFUZZER=ON \
      -DCMAKE_C_FLAGS="-fsanitize=fuzzer-no-link,address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer" \
      -DCMAKE_EXE_LINKER_FLAGS="-fsanitize=address,undefined"
    cmake --build build-fuzz -j
    sh tools/run-fuzz.sh build-fuzz 60

### constant time (Debug build)

Required; heavy tier. The constant-time tests (`signing_ctime` and `signer_ctime`; `program_keys_ct` is added to the list when the program's key layer, #53, merges) run under memcheck in a Debug build, with no optimisation. Every other job optimises, and optimisation can turn a branch on a secret into straight-line code, so a Release run can pass where the code is not constant time: unoptimised, `a && b` on two secret-dependent results is a branch. The job first checks that each expected test is registered exactly once (`ctest -N -R "^name$"`), so a test that silently stopped being registered fails it. Locally: `cmake -B build-debug -DCMAKE_BUILD_TYPE=Debug`, build, then `ctest --test-dir build-debug -R '^(signing_ctime|signer_ctime|program_keys_ct)$'`.

### node mutants (shards 0 to 11)

Required (the job `node mutants`); heavy tier. `tools/mutate-node.py --shard I/12` runs the Ith of twelve shards of `tests/node/mutants.txt` (and its folder), split by measured time, not by list position: `tools/node-mutant-weights.json` holds each mutant's seconds in CI (rebuild and tests, the median of the runs measured; a mutant it does not list counts as its `default_s`, 20 s, about the 90th percentile), and the mutants are dealt longest first, each to the shard with the least time so far (`tools/time_shards.py`, the same code as the valgrind shards); within a shard they run in list order. Every shard computes the same split and checks, before running, that the twelve shards hold each mutant exactly once. Each shard writes a manifest (the selection, its mutants, the mutants with a result line), and the job `node mutants` passes only if all twelve shards passed and `tools/mutate-node.py --check-manifests . FILE...` finds one selection that is every mutant of the list at that commit, shards 0 to 11 once each, and every mutant run exactly once between them. Why (2026-12-17): every sixth mutant by list position gave shards of 26 to 52 minutes in one merge-queue run, against a 60-minute limit; six balanced shards then took 36 to 52 minutes in one run, and one passed 60 on a slow runner in the next. Re-timed from that first run, the mutants take about 240 minutes in all, so there were eight shards of about 30 minutes each plus about 3 of setup. Measured again (runs 50178184606 and 50188082228) they took about 320 minutes in all, shards ran up to 57 minutes and one passed 60, so there are twelve of about 27 minutes each. To refresh the weights after mutants are added, from a green merge-queue or `main` run: `python3 -I tools/node-mutant-weights.py --run RUN_ID [--run RUN_ID ...] --prune` (it times each mutant from the log's time stamps, one `gh api` call per shard), and commit the file; the test `node_mutant_shards` fails once a shard of twelve would pass 35 minutes. For each mutant it changes one file, rebuilds the node's tests and runs them. A shard fails if any of its mutants survives without a `# equivalent` or `# untested` line giving the reason, or does not apply or compile. Locally: `python3 -I tools/mutate-node.py . WORK [-j N] [--shard I/N] [--manifest FILE] [NAME...]`.

### mutant lists apply

Every event; seconds, nothing built; a candidate for a required check (the owner or the coordinator decides; it is not one yet). `tools/check-mutant-lists.py` loads each mutation runner of the tree as a module (every list tool of `tools/deep-checks.py`, and `tools/close-rules.py`), lets the runner's own loader read its list (the main file, then its `.d/` folder), and checks, failing with one `PROBLEM <tool> <name>: <file:line>: <why>` line each:

1. **Every entry applies to one place:** its OLD occurs exactly once in its file, or its Nth occurrence exists, tested with the runner's own apply function where it has one; OLD is not empty and differs from NEW; no name is used twice in a list and its folder. The signing rules (`tools/signing-mutants.py`) and the lobby's named mutants (`tools/lobby-mutate.py`) are checked too. This is the failure of #279: a pull request rewrote a line another list anchored on, and the merge queue's node shard said BROKEN.
2. **No orphaned or unread triage note:** every `# equivalent NAME: why`, `# untested NAME: why` or `# survivor: NAME why` names a mutant of its own list, in a form its runner reads (node, onion and storage read the first two, storage through `triage()` in `tools/mutate-storage.py` (#299), tree and signer `# equivalent`, exit, funding, lock and lock-program `# survivor:`, the others none), none lacks its colon, and nothing stands between the name and its colon (the node and onion runners read the name up to the first colon, so `# untested NAME (review A): why` is a note for no mutant, and every node shard of the queue fails on it: #283). A record of a mutant deliberately not listed is written `# not listed NAME: why`, which no runner reads. If a runner's loader returns other triaged names than this reading gives, the check stops until it is taught the new form.
3. **Every mutant new since the base has a test or a note:** an entry whose name is not in the base's list must be triaged (a note its runner reads) or named, as a whole word, in a test file its runner runs: the globs of `TEST_FILES` in `tools/deep-checks.py`, and the tracked test files (under a `tests/` folder, or named `test_*`/`fuzz_*`) the runner names. Write the name beside the assertion that kills it (`/* Kills NAME. */`). A name in the list's own comments, or in another runner's test, does not count. The base is the merge commit's first parent on a pull request and `merge_group.base_sha` in the queue (GitHub checks out the pull request merged with its base, so drift against `main` is caught); a nightly or dispatched run checks 1 and 2 only.

Also: a tracked `*mutants*.txt` no runner reads fails.

**What it cannot see: whether a mutant is killed.** It runs no test, so neither a new mutant's named test nor an existing mutant's test after a code change is proven. #286 was the second kind: `payout-floor-load` had long been listed and named by its killing test in `test_node_lobby.c`; #286 added a second raise in the code, the test stopped killing it, and the queue's node shard failed. Only the mutation runs see that: the queue's node and signer mutants, the exit list in ctest, and the deep checks with `select=changed` on a branch. The follow-up for this class is a pull-request job that runs only the mutants of the changed lines and list entries (`deep-checks.py plan --select changed`, then those shards), not yet built.

**Not checked:** `wallet/tx/tests/mutate.py` keeps its named rules in its own code and runs in no CI or deep-checks job, so this check leaves it out. Its rule `real-rate-ceiling` no longer occurs in `wallet/tx/src/funding.c` (found 2026-12-17). Re-anchoring it is a SAFE-lane follow-up (transaction building), with a kill run of the rule. Locally, with nothing built: `python3 -I tools/check-mutant-lists.py . --base origin/main`. Its own test, `tests/tools/test_check_mutant_lists.py` (ctest `check_mutant_lists`), runs in the same job.

### signer boundary and signer mutants

Both are required checks on `main`. Steps S1 and the S4 skeleton of `docs/notes/signer.md` (sections 7 and 9).

`tools/check-signer-boundary.sh` lists every signing or secret-key symbol of `tools/signer-only-symbols.txt` used outside `signer/`:
- in every file git tracks with one of the endings `.c`, `.h`, `.inc`, `.cpp`, `.cc`, `.cxx`, `.hpp`, `.hh`, `.S` and `.s` (build output is never tracked, so no folder is left out by name; a tracked `build-*/` folder is scanned);
- with backslash-newlines spliced first, as the preprocessor does, then comments and strings blanked (a digit separator such as `1'000` is not a quote);
- with `signer/` and `core/superscalar/` (imported, allowed by name) left out.

It counts the uses per file and compares them with `tools/signer-boundary-allowed.txt`, which may only shrink. CI runs it with `--no-growth`, so a new use or a stale line fails. On a pull request it also runs `--base-allow` against the merge base's copy of the list, so a change cannot add a use together with its own allow-list line. Step S4 empties the list and switches the check to `--fail`.

Some findings are **hard**: they fail in every mode, and no allow list can hold them. They all name the fixed-aux test build of the signer (decision K20) outside `signer/`:
- `GZ_SG_VECTORS`, `gz_sgv_*` or the marker `gz_sg_vectors_build_never_ship` in code;
- token pasting onto a `gz_sg` name;
- an `#include` of a `signer/*.c` or `*.inc` file;
- a computed `#include` (a macro, not a literal);
- in a tracked `CMakeLists.txt`, `*.cmake`, `*.yml`, `*.yaml`, `*.sh`, `*.json` or `Dockerfile` (a release recipe or preset included), `GZ_SG_VECTORS` (as a substring, so `-DGZ_SG_VECTORS` counts), `gazpacho_signer_vectors`, or any `signer/*.c` path.

`signer/vectors_guard.cmake` adds two more guards:
- at configure time, it refuses any target other than `test_signer_vectors` that links that build;
- the CTest `signer_never_ship` runs `nm` on every program the build makes (test and fuzz programs excepted) and requires the marker to be absent.

**The label `signer-boundary-growth`** lets a pull request grow the allow list or drop a line of the symbol list (`--base-symbols` compares `tools/signer-only-symbols.txt` with the merge base's: a symbol deleted in the same change as a new use of it is growth). Only a maintainer who reviews the signer boundary may set it, never the pull request's author, and the review must say why the new use cannot go through `signer/`. GitHub does not enforce this rule; review does.

**In the merge queue** (`merge_group`), the allow list is compared with the queue's `base_sha`. The label is read through the API from the pull request named in the queue's head ref (`gh-readonly-queue/<branch>/pr-<number>-<sha>`), because the queue event carries no labels; the job has `pull-requests: read` for that. If the ref does not parse or the lookup fails, the queue fails closed: the list may not grow. A pull request that must grow the list and cannot pass the queue merges outside it, after a maintainer of the signer boundary has reviewed it.

`tools/check-tags.py` fails on a `gazpacho/` string in code that `spec/PROTOCOL.md` 8.2 does not register. It runs with `--report` while main still has unregistered strings.

The job fails on:
- the tools' own tests (`tests/tools/test_check_signer_boundary.py`, `tests/tools/test_check_tags.py`);
- `tools/signer-vectors.py --check`, the signer's vectors recomputed in pure Python.

`signer mutants (shard 0 of 3)` to `(shard 2 of 3)` (heavy tier; the job `signer mutants` passes only if all three did and their manifests check) run `tools/mutate-signer.py --shard I/3` over `signer/tests/mutants.txt` (and its folder): one mutant per check of the signer and of the two tools. A test must kill each one, or a line `# equivalent NAME: why` must triage it.

The shards are split by measured time exactly as the node mutants' are (above): `tools/signer-mutant-weights.json` holds each mutant's seconds in CI (a mutant it does not list counts as its `default_s`), the mutants are dealt longest first, each to the shard with the least time so far (`tools/time_shards.py`), and run in list order within a shard. Every shard checks, before running, that the three hold each mutant exactly once, and writes a manifest; the job `signer mutants` passes only if all three shards passed and `tools/mutate-signer.py --check-manifests . FILE...` finds one selection that is every mutant of the list at that commit, shards 0 to 2 once each, and every mutant run exactly once between them. The test `signer_mutant_shards` checks the split, the manifest check, that `ci.yml` and `agent-run.yml` give one shard count, and fails once a shard would pass 25 minutes of mutant time under the committed weights.

Why (2026-12-18): one job of 45 minutes ran them all until #316 added 77 mutants (333 in all, and a test, `test_signer_round`, that every signer mutant now also runs). In #316's merge-queue run the job had run 232 of them after 33 minutes and was cancelled at 45, so the check failed and #316 left the queue. The tool's output was block-buffered, so that log has two time stamps for the whole run and no per-mutant times: the weights are estimates from it (9.1 s for a mutant of `signer/`, at most what those 232 took, and more than 8.4 s, since all 333 did not finish in 45 minutes; the tool mutants scaled by a local run: about 2 s for `check-signer-boundary.sh`, 0.2 s for `check-tags.py`). That is about 47 minutes in all, so three shards of about 16 minutes each plus about 3 of setup, under the unchanged 45-minute limit, with room for the next parts' mutants. The tool now prints line by line and prints `unmutated tree built and its tests pass` before its first mutant, so a green run's log times each mutant: refresh with `python3 -I tools/node-mutant-weights.py --signer --run RUN_ID [--run RUN_ID ...] --prune` and commit the file. Locally: `python3 -I tools/mutate-signer.py . WORK [-j N] [--shard I/N] [--manifest FILE] [NAME...]`.

The signer's constant-time test, `signer_ctime`, runs in the first valgrind shard, with `storage_ctime` and `signing_ctime`.

Locally: `sh tools/check-signer-boundary.sh`, `python3 -I tools/check-tags.py`.

## What the second compiler changed in the symbol checks

The first clang runs failed two existing tests on `main`, not because the code changed but because the checks only knew gcc's output:

- `wallet_keys_no_io` (`wallet/tests/check_no_io.py`): clang emits `bcmp` for a `memcmp` whose result is only compared with zero, and `memchr` for a byte-search loop. Both are now on the allow-list beside `memcmp` and `strchr`. Under clang's ASan it also saw `__start_asan_globals` and `__stop_asan_globals` (weak references to ASan's section bounds), `___asan_globals_registered`, and `switch.table.<function>` lookup tables shown as data; these are accepted by prefix, each with its reason in the file.
- `core_isolation` (`tools/check-core-isolation.sh`): the same ASan names, and under MSan the `__msan_*` runtime calls, its weak `__msan_track_origins` and its thread-local shadows reached through `%fs`. Since round 4 of PR 9's review these are accepted only from an exact list of the instrumentation's entry points (numbered families such as `__asan_report_load<N>` written as such), not by prefix: a call to any other runtime function, such as `__sanitizer_print_stack_trace`, is refused in every build, and so is ordinary state under a checker's name.

The negative tests of both checks (the sneaky object, the five bad libraries) still fail as they must in every build.

## What CI does not do

- **It does not require a review.** Since 2026-11-12, branch protection on `main` requires all 11 jobs above to pass on a branch that is up to date with `main`, applies to administrators too, and refuses force pushes and deletions. It does not require an approving GitHub review: reviews are kept as files in `docs/reviews/`, and their rule is checked by people, not by GitHub.
- **A pull request with merge conflicts gets no run.** GitHub runs `pull_request` workflows on the merge of the branch into its base; while the pull request conflicts there is no merge to test, and no run starts, however many commits are pushed. Rebase on `main` to get a result.
- **Pushes do not run CI** on their own (no workflow giving a required check has a `push` trigger; `main` is covered by the merge queue and the nightly run); a branch is tested through its pull request, by `agent-run.yml`, or nightly (`integration-slice1` and `composite-p6a`).
- **No Windows or macOS build**, no 32-bit build, no reproducible-build check. Mutation runs, long fuzz runs and the regtest node are not part of a pull request's CI; they run in the deep checks below, by hand or nightly, and never block a merge.

## Deep checks (`.github/workflows/deep-checks.yml`)

The long checks, on GitHub's runners instead of the build server: the repository is public, so standard runners cost nothing (4 CPUs, 16 GB, up to 20 jobs at once, 6 hours per job). It runs nightly on `main`, one share of the suites a night, and by hand on any branch or commit. It is not a required check and changes nothing in `ci.yml`. Read-only token, no secrets, every action pinned by commit, as above.

Suites (`suite`):

- `fuzz`: one libFuzzer build (as the CI job), then one job per `fuzz_*` target, 600 seconds each by default (`fuzz_seconds`), under ASan and UBSan. A finding is saved as a `crash-*` or `leak-*` file in the target's artifact.
- `mutation`: every mutation tool present on the ref, each list split into shards that run in parallel: `tree`, `node`, `api`, `chain-watch`, `net`, `storage`, `keys`, `s5s6`, `exit`, `funding`, `signer`, `lobby`, `journal` (one shard: the tool makes and runs its mutants as one set), `signing` (the operator mutants of the signing engine) and `signing-rules` (every safety rule of `core/signing/signing.c` removed in turn, 141 today: the run the build server made with `tools/signing-mutants.py rules`). `tools` picks some (`-f tools=signing-rules,node`), `shards` overrides the number of shards per tool. Each shard runs the tool's own script on its share of the mutants, so the verdict is the tool's. A shard is `ok`, `survivors` (exit 3: untriaged surviving mutants and nothing else wrong), `failed` (exit 1: a mutant that did not apply or build, a crash; or `timeout`) or `broken` (exit 1: the tool ran no mutant at all, because its preparation failed, the unmutated code does not build or pass its tests, or the tool crashed before naming any mutant; the tools' own words for this are `BROKEN` in `tools/deep-checks.py`). A survivor the tool's list triages is not counted (for `keys`, `net` and `s5s6`, only one with a line `# harmless NAME: why` in the list or its `.d/` folder, `tools/mutant_lists.py`; a survivor triaged only in prose still counts). A tool that exits 0 but prints untriaged survivors (`signing`, `signing-rules`, `journal`) counts as `survivors`, not `ok`. The signing shards build every target the tool rebuilds and run the unmutated tests first. A signing rule whose exact text is also an untriaged mutant of `tests/node/mutants.txt` (`SWALLOWED_FUNDING_FLAG`, `RETRY_TOLD`) cannot be killed by the signing tests. When such a rule is chosen, the plan chooses its node mutant too (a `tools=signing-rules` run gets a small `node` shard); the rule's survival is set aside with a note only if that node mutant runs, and the `summary` job counts the rule a surviving mutant, and fails, unless a `node` shard of the same run killed it.
  - **The list check** (`mutation (lists 0)`) runs first in every mutation run, in a minute: each mutant of every list must still apply, its OLD text exactly once in its file or, with N, its Nth occurrence present; every signing rule's `RULE:` marker must be on one line holding the rule's text; every lobby named mutant must apply once. A mutant that no longer applies tests nothing, and the tools find it only when they reach it. `python3 -I tools/deep-checks.py lists . /tmp/lists` runs it locally.
  - **Which mutants** (`select`): `all` (the default, and the nightly run); `changed`, the mutants that act on a line changed since the merge base with `base` (default `main`), or whose own list entry is new or changed (the `journal` tool runs all of its mutants if any is selected); `names`, the `TOOL:NAME` items of `names`, separated by commas (a name may hold spaces, as a signing operator mutant's does: `signing:core/signing/signing.c:127 delete`). A selection gets as many shards as it needs, at the size of a full run's shard. A full `node` run shards with the tool's own `--shard`, so its check of orphaned triage lines still runs; a selection passes names. A changed test (a file the tool runs, as listed in the helper's `TEST_FILES`, such as `tests/node/*` for `node`) selects the tool's whole list: a test that was weakened no longer kills what it did, and only its whole list can show it. A change to a tool's own code is not a changed line of any mutant: run that tool whole (`-f tools=<tool>`).
- `valgrind`: every compiled test under memcheck with its full arguments (CI runs reduced ones), in 6 shards, and the constant-time checks (`storage_ctime`, `signing_ctime`, `signer_ctime`) in a job of their own.
- `msan`: the MemorySanitizer build of CI with `-DGZ_LONG_TESTS=ON`, every test, in 5 shards. The MSan OpenSSL is built in every run, never taken from a cache, by a job of its own that never checks out the ref; its output is the sha256 of the tarball it uploads, and each shard checks the tarball it downloads against that output before using it. A cache is not trusted because every job of a run, the ones that build and run the ref too, can write the run's cache scope (a step can read the runner's cache token); no job of the deep checks restores a cache.
- `sanitizers`: gcc and clang with ASan and UBSan and the long tests (gcc with the wallet break-checks too), 3 shards each, and the chain worker and the program's chain adapter under ThreadSanitizer (`tools/chain-tsan.sh`, `tools/pchain-tsan.sh`).
- `regtest`: against Bitcoin Core 29.2 (the floor, CVE-2025-62861: mempool corruption on reorg; `tools/core-floor.py` refuses an older node), `tools/regtest-tree.py` and every CTest test that runs a script reading `GZ_BITCOIN_BIN`, itself or through a module it imports from its own folder (the program's Slice 1, Slice 1.5, sweep, recovery, funding and helper tests, and the tower's `tower_regtest_late`: those that skip on a server without a node), but never an opt-in live test (`GZ_LIVE_TESTS`: `program_slice1_signet`); a skipped one fails the run. Pull requests and the merge queue run none of these; `regtest-helpers.yml` runs the program tests on the look-alike, the host's recovery tests among them, on pull requests that touch the helpers or the code those tests rest on (the chain watcher, `program/pchain.c`, the exit and funding engines and their node slots, the recovery API). The tarball comes from bitcoincore.org; the job requires good signatures on `SHA256SUMS` from at least 3 builder keys of `bitcoin-core/guix.sigs` (pinned by commit), requires `SHA256SUMS` to name the hash pinned in the workflow, and checks the tarball against it.
- `all` (the default of a dispatch): everything above.

**It shares the runners with CI.** The repository gets 20 jobs at once in all, for pull requests' CI, the merge queue and the deep checks together. Since 2026-12-15 one deep-checks run goes at a time, whatever its event or branch: a nightly run's stage holds at most 3 runners, a dispatched run's 2, and a pull request's smoke set 1 (its jobs run one at a time), plus one runner for each run waiting behind it. Since 2026-12-18 a run with both lanes (below) holds the two lanes' stages together: the nightly checks share 4 runners most of the time, 5 at most; a dispatch of `all` 4 at most; the mutation nights 3, as before. Before, the nightly, dispatched and smoke runs went side by side, up to 6 runners, while merge-queue jobs waited for one (up to 34 and 40 minutes in the two worst merge-queue runs of 2026-12-11 to 12-15, both beside a dispatch and a smoke set).
- **The queue.** The plan's step `Wait for the earlier deep-checks runs` (`tools/deep-checks.py queue`) waits, checking once a minute, for any open nightly run and for every open deep-checks run whose attempt started before its own (its start time, then its run id), so a re-run of an old run queues as a new one would. **The nightly run has its own lane:** it never waits, so it always runs, beside at most the one run already going (up to 7 runners then, 9 on the checks night beside a dispatch of `all`). The order is total and the nightly run waits for no one, so no two runs wait for each other (`tests/tools/test_deep_checks_queue.py` checks every pair, and runs the command against a stand-in `gh`). "Re-run failed jobs" does not re-run the plan, so it skips the queue: use "Re-run all jobs" or dispatch again. No run is cancelled for another: GitHub keeps only one waiting run per concurrency group, which replaced (cancelled) a dispatch made while another waited (13 of 53 dispatches from 2026-12-10 to 12-15), so GitHub's group is now one run each, except the smoke sets of one pull request (`deep-checks-smoke-<number>`), where a third push's set replaces the second's, both made stale by the newest commit. A run that has waited 4 h 30 min fails, saying which runs are ahead: dispatch it again later. If the runs cannot be listed 10 times in a row, the run starts without waiting, with a warning. The nightly run's share is chosen by the time GitHub made it, so its merge-queue wait does not move it to another night. See the queue with `gh run list --workflow deep-checks.yml`.
- Within a run the suites go in two lanes, side by side from the plan. The memory lane: sanitizers with TSan (one runner for TSan, the rest for the shards); valgrind with its constant-time job (the same); the OpenSSL build, then msan. The fuzz lane: the fuzz build, then fuzz; then the onion differential beside mutation; regtest (1). Each stage takes at most the run's budget (3 nightly, 2 dispatched); when both lanes run (the nightly checks share, or `suite=all`), the fuzz lane's matrices (fuzz, mutation) take one runner less (nightly 2, dispatch 1), and the run holds both lanes' stages at once (see above). Until 2026-12-18 the lanes were one chain; on 2026-12-17 the memory checks alone ended 5 h 22 min after the plan, and 21 of the 27 fuzz targets, the onion differential and regtest were refused at the deadline. A suite that fails does not stop the ones after it. `all` therefore takes hours in a dispatch; prefer one suite, and `tools` or `select=changed` for a mutation run.
- **The nightly run** is due at 05:17 UTC (00:17 in New York in winter, 01:17 in summer), but GitHub starts this repository's scheduled runs hours late on most days (8 to 11 hours in December 2026, once 22 hours). So the run never depends on the hour it starts. It runs one share of the suites, chosen by the day it was due (the day number of its start time less 05:17, modulo 3; the plan's summary names the night):
  - 0: mutation of the `signing` tool (the 16 long shards, about 16 runner-hours, about 5 h 30 min on 3 runners);
  - 1: mutation of every other tool, read from the helper's `TOOLS` table (about 13 runner-hours, about 4 h 30 min);
  - 2: sanitizers with TSan, valgrind, msan, fuzz, the onion differential and regtest (about 15 runner-hours on 2026-12-17's job times), in the two lanes: the memory lane, unchanged, took 5 h 22 min after the plan on 2026-12-17 (3 h 35 min on 12-14); the fuzz lane, two targets at a time, then the onion differential and regtest side by side, about 4 h 05 min on those job times (27 targets of about 10 min, regtest up to 78 min). Both end inside the 6 h 30 min deadline; in one chain they needed about 7 h 45 min on 2026-12-17's job times, before any wait for a runner.

  Each suite therefore runs every third night.
  - It first waits, on one runner and for an hour at most, while merge-queue runs are queued; then it starts anyway. The deadline counts from the end of that wait, so the wait delays the run but takes none of its 6 h 30 min (on 2026-12-17 it took the whole hour: the merge queue's own runs were waiting up to 48 minutes for a runner and took 3 hours).
  - Every job of it stops 6 h 30 min after the plan. A job with under 30 minutes left fails at once (`the nightly run's deadline is near`), and a running check's time budget ends at the deadline (its result says `timeout`). Either way the run is red, so a share that outgrows its 6 h 30 min shows, and is split further then.
  - The order of the mutation shards turns by one place every three nights (the list check stays first), so the shards cut short are not always the same ones.
  - A Build step stops after 45 minutes in every run.
- Pull requests' smoke sets queue in their own group (`deep-checks-smoke`), one job at a time.

The workflow file and its helper, `tools/deep-checks.py`, are taken from the workflow's own commit; only the code under test comes from `ref`. That holds against an honest ref only: a job that builds the ref runs its CMake code and tests in the same workspace before the helper reports, so a hostile ref could rewrite its own report. The token is read-only and no secret is present, but every job of a run can write the run's cache scope (`main`'s, for a dispatch from `main`), so the ref is trusted code: the plan refuses a pull request ref and any commit on no branch of this repository, and only people who can push here can dispatch. The deep checks themselves restore no cache. On a pull request the workflow's commit is the merge commit, so the helper there is the pull request's own copy. Adding a mutation tool is one entry in the helper's `TOOLS` table.

**Mutant lists and their folders.** A tool's list (`LIST.txt`, for example `tests/exit/exit_mutants.txt`) is read whole, then every `*.txt` file of the folder `LIST.d/` (`tests/exit/exit_mutants.d/`) in sorted file-name order, each in the list's own format. Every tool reads them through `tools/mutant_lists.py`; the helper has its own copy of the same rule (the workflow checks the helper out alone). New mutants go in a new file there, one per feature or pull request, so parallel pull requests stop conflicting on the last lines of the same list (30 merges of `main` into branches from 2026-12-08 to 12-15 resolved a mutant list by hand). Existing entries stay where they are. A name must be unique across the list and its folder (the list check says where each one is); anything in the folder that is not a `*.txt` file stops the tool, since its mutants would never run. In `tests/lock/lock_program_mutants.d/`, each file begins with its own `# tests:` line. `select=changed` treats a changed line of a folder file like a changed line of the list: its entry is chosen, and the folder is not counted as a changed test. A pull request that changes either file runs a smoke set on its own head: fuzz at 30 seconds per target, the list check and `exit` in 2 shards (a tool with no stale entry and no survivor on `main`, so the smoke set is green when the plumbing works; exit 3, survivors only, would still pass there and list them, while a failed preparation or a timeout stays red), and regtest, one job at a time.

**How long each suite takes** (measured 2026-12-06 on this branch, merged with `main`; wall clock from the dispatch to the summary, while other suites and CI's runs shared the 20 runners, so queueing is included):

| Suite | Wall clock | Jobs | Notes |
|---|---|---|---|
| `regtest` | 17 min | 1 (10 min) | 14 node tests on Core 29.1 and the T1 tree, none skipped |
| `sanitizers` | 44 min | 6 + TSan | gcc and clang ASan+UBSan, long tests included |
| `fuzz`, 60 s per target | 26 min | build + 22 | 4 targets at a time |
| `msan` | 19 min | OpenSSL + 5 | OpenSSL built in the run (2 min), each shard checks it against the digest; measured 2026-12-07 |
| `valgrind` | 60 min | 6 | full arguments, and the constant-time checks; measured before the split into 4 shards and the constant-time job |
| `mutation`, `select=all` | 4 h 53 min | 68 | 6 shards at a time; the 16 `signing` shards are the long part (31 to 51 min each, up to 2 h when a mutant hangs until the tool's 90-minute limit); 615 survivors, 579 of them operator mutants of the signing engine, which the tool does not triage |
| `mutation -f tools=signing-rules` | 17 min | lists + 8 | the 141 rules, 7 to 12 min per shard (61 min on the build server with 3 workers) |
| pull request smoke set | 50 min | lists + `exit` 2 + fuzz 22 + regtest | one job at a time; measured 2026-12-07 |

`select=changed` on a typical branch runs a few shards of the touched tools: minutes for the list tools, about 15 minutes for a `signing` or `signing-rules` shard (most of it the build).

**Starting a run.** Run it on your own branch, and keep runs on someone else's branch small:

    gh workflow run deep-checks.yml -f ref=<branch> -f suite=mutation -f select=changed      # the mutants of your changed lines
    gh workflow run deep-checks.yml -f ref=<branch> -f suite=mutation -f tools=signing-rules # the 141 rules
    gh workflow run deep-checks.yml -f ref=<branch> -f suite=mutation -f select=names -f names='signing-rules:H11_MEMBER, node:kind-lobby-first'
    gh workflow run deep-checks.yml -f ref=<branch> -f suite=mutation -f tools=net -f shards=4
    gh workflow run deep-checks.yml -f ref=<sha> -f suite=fuzz -f fuzz_seconds=1800

The workflow runs from `main` unless `--ref` names another branch; `-f ref=` is the code checked. A builder checks its own branch with `select=changed` while it works, and before handing over; the full run is the nightly one.

**Reading the results.**

    gh run list --workflow deep-checks.yml --limit 5      # the run's number
    gh run watch <run-id>                                 # wait for it
    gh run view <run-id>                                  # each job's result; the summary job's table
    gh run view <run-id> --log-failed                     # the failing steps' output
    gh run download <run-id> -n summary                   # summary.md, survivors.txt, results.json
    gh run download <run-id> -p 'deep-mutation-net-*'     # each shard's log.txt, survivors.txt, result.json
    gh run download <run-id> -n mutation-selection        # the mutants the plan chose, per tool

The `summary` job merges every shard's `result.json` and `survivors.txt` into one table (also shown on the run's page) and one list of surviving mutants, one `TOOL<tab>MUTANT` per line (`survivors.txt` of the `summary` artifact: the survivors to kill or triage). Each shard's `log.txt` has the tool's whole output, with the test that killed each mutant; the `lobby` and `journal` shards keep the tool's `results.txt` too. A shard stopped by its time budget says `timeout`; its log and the survivors found so far are still kept. A job that did not succeed is named in the headline even when it failed before writing a result (in Configure or Build, say), and every job's result is listed at the end. A `broken` shard is named above everything else ("BROKEN RUNNERS"), with its reason and an error annotation on the run's page, and makes the `summary` job fail: a runner that cannot build tests none of its list, and a red shard among the nightly run's other red shards is easy to miss (the storage runner's baseline stopped linking on 2026-12-09, when `sc_bundle.c` joined the library but not the runner's own copy of the source list, and no storage mutant ran for a week while the summary job stayed green). `tests/tools/test_deep_checks_broken.py` (CTest `deep_checks_broken`) checks this. Artifacts are kept 14 days, the summary 30.
