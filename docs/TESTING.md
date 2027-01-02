# Testing

How Gazpacho is shown to work. Two parts, kept apart on purpose:

- **Part 1, what runs today:** only what exists, and where it runs.
- **Part 2, planned:** the full plan, each item with the milestone that adds it.

Rewritten 2026-11-12 after the gap review, which found that the plan read as if it already ran. Update Part 1 whenever a test is merged, and move an item from Part 2 to Part 1 only when it runs.

## Principles

These hold for both parts.

1. **Every safety rule has two tests:** one showing the rule stops the attack, and one with the rule removed that must show a loss. The second proves the first can catch the bug it exists for.
2. **The checker is independent of the code it checks.** Money is counted from the transactions themselves, not by the module under test.
3. **Failures can be replayed.** Anything random is driven by a recorded seed.
4. **Nothing is "done" on a claim.** A milestone is finished when its tests pass in the automated checks.

# Part 1: what runs today

As of 2026-11-12, on `main` at `67678bb` (after PR 19). Nothing here touches a real network, except where it says so.

## On GitHub, on every pull request and every push to `main`

The workflow is `.github/workflows/ci.yml`: 11 jobs on Ubuntu 24.04, every one required before a merge into `main` (branch protection, since 2026-11-12). `notes/ci.md` says what each guards and how to run it locally. In short:

- gcc 13, two builds: Release, and AddressSanitizer with UndefinedBehaviorSanitizer (`GZ_SANITIZE=ON`). Each runs `ctest`, then the scale check. The Release build also runs the wallet break-checks.
- clang 18, two builds: plain, and ASan with UBSan.
- clang MemorySanitizer, with secp256k1-zkp and OpenSSL built for it.
- valgrind on every compiled test of a build without sanitizers.
- libFuzzer: each fuzz target for 60 seconds (`fuzz_noise`, `fuzz_tlv`, `fuzz_tx_parse`).
- The imported SuperScalar files are byte for byte what `IMPORT.md` records.
- No tracked file names a real address or a local user path.
- `tools/spec-vectors.py` runs and its own self-checks pass. It does not compare its output with the specifications' text.
- The committed handbook matches its Markdown.

The tests that `ctest` runs:

| Test | What it checks |
|---|---|
| `reference_tree` | The imported tree code reproduces the 14 transaction IDs recorded from a real SuperScalar run |
| `action`, `runner`, `node` | The core's action list, the save-before-send runner and the placeholder node |
| `core_isolation`, `core_isolation_refuses_sneaky_object` | The compiled core reaches no system call it should not, and the check catches an object that tries |
| `rng`, `sim` | The simulator's seeded generator and harness |
| `sim_known_trace` | One fixed seed gives the trace digest written in the test |
| `sim_seeds` | 1,000 seeds of 400 steps with every fault at a moderate rate |
| `sim_profile_1` to `sim_profile_9` | 100 seeds of 300 steps under each of nine extreme fault profiles |
| `wallet_vectors`, `wallet_keys`, `wallet_rare` | Wallet keys against the BIP 32, BIP 39 and BIP 86 test vectors, and rare cases |
| `wallet_tool`, `wallet_tool_faults` | The `gz-wallet-keys` tool, including injected faults |
| `wallet_keys_no_io`, `wallet_no_io_rejects_*` | The wallet library does no input or output, and the check refuses objects that would |
| `wallet_break_checks` (Release build only, label `slow`) | Each protection is damaged in turn in a scratch copy and a test must fail |
| `wallet_tx_vectors`, `wallet_tx`, `wallet_tx_faults` | Wallet transactions (PR 11): the BIP 341 signature-message vectors, serialising and the strict parser, fees and sizes, coin selection, the funding held until release, and injected faults |
| `wallet_tx_fuzz`, `wallet_tx_fuzz_refuses_flags` | The parser fuzz loop with its plain driver, and the driver's refusal of a libFuzzer flag as a round count |
| `wallet_tx_no_io`, `wallet_tx_header_cxx` | The library does no input or output; its header compiles as strict C++11 |
| `wallet_tx_tool`, `wallet_tx_tool_chain` | The `gz-wallet-tx` tool (PRs 12 and 19); with the chain port, against a fake Esplora server on the loopback address only |
| `chain_json`, `chain_headers`, `chain_esplora`, `chain_multi`, `chain_confirm`, `chain_model`, `chain_fuzz` | The chain view (PR 7): the strict JSON reader, header and Merkle-proof checks, the Esplora backend on recorded answers, the comparing layer, confirmations along linked headers (fabricated signet blocks), a model of the comparing rules, a parser fuzz loop |
| `chain_local_servers`, `chain_tool_usage`, `chain_tool_refuses_mainnet_broadcast` | The libcurl transport against local hostile servers (bad certificates, redirects, slow and huge answers), and the `gz-chain` tool's usage, exit codes and mainnet refusal. `chain_live`, against the real signet servers, is opt-in and not run in CI |
| `net_*` (including `net_fuzz_noise`, `net_fuzz_tlv` and `net_gz_net`) | The transport (PR 10): BOLT 8 and BOLT 1 vectors, connection tests (timeouts, phases, the member check), the wipe test, the frame and TLV fuzz loops, the `gz-net` tool. `net_interop_py`, against an independent Python BOLT 8 peer, is opt-in (`-DGZ_INTEROP_PY=ON`) and not run in CI |
| `tree_shapes 64 8,ps 0` and `tree_shapes defects` (a workflow step, not `ctest`) | One small scale-check case, and reproductions of two defects in the imported code. These reproductions will start failing when SuperScalar fixes the defects; that is intended, and the step is then changed |

**The simulator checks four invariants** after every step (`sim/sim.h`): nothing is sent before it is saved; storage keeps what it stored; a confirmation from before a crash releases nothing; the same seed gives the same run. It runs a placeholder node and a test node. **No factory can be simulated yet**, because no engine is merged.

**A gate.** Branch protection on `main` requires all 11 jobs on a branch up to date with `main`, for administrators too. A pull request with merge conflicts gets no run at all (PR 9 today), so it cannot merge until it is rebased.

### The hostile-host suite and the hostile-first rule

Added 2026-12-21. The suite is specified in `docs/design-2026-12/THREAT-MODEL-2.md` section 5 (cases HH-0 to HH-16, the gap table 5.4, the test map 5.5) and lives in `tests/hostile/`. Each case plays a host, member, tower or chain server doing every wrong thing within its power on regtest, and asserts the honest party's exact outcome from the chain alone (`oracle.py`): txids, sats to each script, heights, states.

**The hostile-first rule** (owner, 2026-12-21; also `docs/ENGINEERING-CHECKLIST.md` 38 to 40). The owner's five points: cases built inside the feature's pull request; reviewed by its normal reviewers; a cheap check on every pull request; heavy work nightly; one gap-hunt review per milestone. What is marked *(derived)* below is this suite's reading of them, not the owner's words (D-hostile2-1, D-hostile2-8):
- Adversarial tests are built **as we go, inside the feature's own pull request**, and reviewed by that pull request's normal reviewers. There is no separate review lane for the suite.
- *(derived)* **A feature merges only with its HH case flipped from red to green in the same pull request.** Until then the case is *expected red*: a ctest labelled `hostile;expected-red`, listed in `tests/hostile/expected-red.txt` with the features that turn it green. It probes for each of them by the behaviour the specification defines, not by a code name (the feature's build piece, such as CLAIM-SAFETY 9.7's CE-3, cited in the sources; or that piece's acceptance test, such as CS-23, cited where a test is registered; or the case's switch in the test build), prints `EXPECTED-RED HH-n: <what is missing>` naming only what it did not find, and passes ctest only on that line (`PASS_REGULAR_EXPRESSION`). It fails once every feature it probes by spec id is found (whether or not its own switch is built), when its own switch is built while one is missing, when it is given another binary than the test build or another source tree, or when its oracle does not give its expected outcomes. A crash, a wrong reason or an unexpected pass fails it. What forces the flip is the last spec-id feature landing in a pull request that cites its piece or test id (`docs/ENGINEERING-CHECKLIST.md` 41); one that cites neither leaves the case red, which its review must catch. Nothing may silence a red case, or the check: the coverage check compares ctest's own effective configuration (`ctest --show-only=json-v1`, the whole build) of every hostile ctest with the checked-in manifest `tests/hostile/ctest-manifest.json` and fails on any difference in the set of tests, a command or any property; the manifest's own rules refuse an inverted (`WILL_FAIL`), disabled or output-skipped hostile ctest, a pass expression on anything but a listed red case's `EXPECTED-RED` line, and any other command or property set for a red case or the check. CI runs the check outside ctest too, as a plain step in every per-PR build job (the check requires the step), and that step runs each red case's command itself. The red case checks its own registration against the manifest before it runs, and writes a ran-marker it reads back; the check's ctest requires the case as a fixture, recomputes the marker and deletes it, so a case that was not run, ran something else or was inverted fails CI.
- **Cheap checks per pull request:** the threat-coverage check `tools/check-hostile-cases.py` (ctest `hostile_cases_listed`: every case of 5.2 has a row in 5.5, green rows name registered ctests, red rows are listed and pass only on their `EXPECTED-RED` line with no property that could silence them, the gap table 5.4 names only defined cases and its counts add up; with `--build` it compares the effective configuration with `tests/hostile/ctest-manifest.json`; it feeds itself 107 faults (61 in the sources and the manifest, 16 in the build's files, 22 read back by the real ctest, 1 outside ctest, 1 to the case's own registration check, 6 to the ran-marker), each of which must be refused; and it runs again outside ctest as a CI step, with setup-python's interpreter by absolute path, which runs the red cases itself), the expected-red cases and HH-12's oracle: every targeted pull request's ctest pattern names them (`tools/ci-changes.py`), and a change to `tests/hostile/` or THREAT-MODEL-2 is never documents only. An area that runs the program also selects the short hostile cases; the per-PR job has no Bitcoin Core, so those that need a node skip there (exit 77) and run in the deep checks. **Expensive checks nightly** (`ctest -L hostile` in the deep checks): the random adversary, long seeds, long fee stretches, assumption checks. They never block a pull request.
- **One gap-hunt review** per milestone (*(derived)* the milestones read as balances, the signet run, mainnet, and the end of 1.0): an independent reviewer reads the threat model, the suite and the code, looking only for attacks with no case.

| ctest | What it checks | Needs a node |
|---|---|---|
| `hostile_never_fund`, `hostile_replace_funding`, `hostile_fund_late` | HH-0: the host never funds, replaces its funding, funds late | yes |
| `hostile_withhold_tier`, `hostile_withhold_complete` | HH-3: the host withholds the round's results | yes |
| `hostile_reuse_outpoint` | HH-27: a second tree on a funding output that was buried too late to be live; whole nodes, no program | no |
| `hostile_payments_on`, `hostile_payments_on_lost` | HH-47: a host that pays past the cap, after the stop date, at another fee than the frozen one, or to a member whose gate says no; each side killed at every record of a payment; a dishonest member that is closed on chain and pays on; nine later rounds in an engine that holds eight; whole nodes over the test library, no program | no |
| `hostile_solo_channel` | HH-44: a solo tree's channel taken for its neighbour's on the same transaction; whole nodes over the test library, no program | no |
| `hostile_solo_node` | HH-45: a member's end date in a solo tree, whole nodes over the test library: false tips, reorganisations, kills, a full journal, a locked wallet; no program | no |
| `hostile_solo_leave` | HH-39: a member leaves a solo tree before its end date, judged for it and for every sibling; no program | no |
| `node_solo_gate_walk` | HH-42h: no credit on a solo tree when the member's own exit engine lacks its plan or its payouts, each cause by name; whole nodes, no program | no |
| `hostile_solo_gate` | HH-42: a balance offered on a solo tree whose member lacks a signed item of its path, holds a signature for something else, or whose attempt is not live; whole nodes, no program | no |
| `hostile_solo_locked` | HH-37: a wallet locked over the end date of a solo tree, its bundle and its locked watcher; no program | no |
| `hostile_solo_walk` | HH-34: the end-date walk of a solo tree in the exit engine under each of its dangers; no program | no |
| `hostile_host_recovery` | HH-35: random worlds of the host's design-2 recovery, every satoshi accounted for; no program | no |
| `hostile_hh40_host_recovery_program` | HH-40: HH-35's worlds under the host's whole node, killed at any action, restored, with wrong clocks; no program | no |
| `node_hostrec_regtest`, `exit_hostrec_regtest` | the host's recovery on a regtest node, by the whole node and by the engine alone; every satoshi from the blocks | yes |
| `hostile_hh46_paid_twice` | HH-46: one invoice handed out again through a member's long use, the clock moving both ways, kills; an independent list of what was paid; no program | no |
| `hostile_crash` (label `slow`) | the host killed at each step of the round | yes |
| `hostile_reorg_unburied`, `hostile_reorg_buried` | C-8, C-9: the funding reorganised out | yes |
| `hostile_exit_reorg_end` | HH-36: a tip that goes back below the end date, or was never true, in the exit engine; no program | no |
| `hostile_fee_squeeze` | HH-43: a host that uses fee changes to push a member out, in the channel engine over real signatures; no program | no |
| `hostile_feemarket` | the regtest fee-market driver (`tests/hostile/feemarket.py`): a schedule of `BLOCKS@RATE` steps in compressed blocks, made with the driver's own regtest wallet; in every step probes under the rate (a 65-vB anchor spend among them) are held out of every block, one above it taken at once, every block full to within 65 vB; a node without compressed blocks is refused | yes |
| `hostile_claim_oracle` | HH-12's independent oracle: the claim ladder and the case's outcomes per payment size against the floor (no refusals and the stall rule, #359 at `53a2114c`), checked against PR #354's numbers; the bound of 49,999 per channel and incident, with the rows that break it owner-pending (D-hostile2-3, D-norefuse-14); the other direction under #354's `ce1-seq` and `ce1-range`; HH-12o's message-order check, failing on its defence-off capture; the expected-red case's feature probes on throwaway trees | no |
| `hostile_hh12_withheld_fulfil` (label `expected-red`) | HH-12, the withheld fulfil: red until window D, the ladder, the hold, the broadcaster, the floor and P6q are found (probed); fails once window D to the floor are all found, P6q or not; checks its binary and tree, runs its oracle and writes the ran-marker the coverage check reads | no (yes once green) |
| `hostile_cases_listed` | the threat-coverage check, with the build's registrations (`--build`) and each red case's ran-marker; requires the red cases as fixtures | no |

**The fee-market driver.** `feemarket.py` is a module for the cases (`FeeMarket(node).prepare(schedule)`, then `run(schedule, before_block=...)`, one report per block) and a program (`feemarket.py drive --datadir D --rpcport P --schedule 72@20`). It runs on regtest only: every call checks that the node's chain is regtest, and every coin it spends comes from regtest blocks it mined or a regtest wallet the case names. Its small fillers are keyless-anchor coins, so it needs a regtest node of its own. Start the node with `feemarket.NODE_ARGS` (`-blockmaxweight=40000 -blockreservedweight=8000`, 8,000 vB of transactions a block), so a block is filled with a few dozen transactions rather than thousands.

### CI changes: the commit status `ci-change-reviewed`

Added 2026-12-21 (review B of #358, M-R6; bound to the commit in round 7, after M-R7, M-R8, R6-M1 and R6-M2). Any pull request can rewrite the CI it is tested by: one edit to the build action wrote a CTestCustom file and put a fake `python3` on `PATH`, and HH-12 went silent with CI green. No check in the tree can refuse that, since the change edits the check's surroundings, so the guard is a human read, made required and bound to the exact commit that was read:
- **What is guarded:** everything under `.github/` (workflows, the build action, `CODEOWNERS`), any `CTestCustom*` file, the hostile manifest `tests/hostile/ctest-manifest.json`, `tests/hostile/expected-red.txt`, `tests/hostile/hh_claim.py`, the coverage check `tools/check-hostile-cases.py`, what decides which checks a run needs (`tools/ci-changes.py`, `tools/mutant-scope.json`, `tools/mutant_lists.py`, `tools/ci-mutant-scope.py`, `tests/tools/test_ci_changes.py`), the red-nightly alarm (`tools/nightly-alarm.py` and its test), the handbook's gate and its refresh (`tools/check-handbook.py`, `tools/refresh-handbook.sh` and their test `tests/tools/test_build_handbook.py`; the generator `tools/build-handbook.py` they run is listed, not guarded), how CI splits its tests and mutants into shards and checks that each ran once (`tools/ctest-shard.py`, `tools/time_shards.py`, the weight files `tools/ctest-weights-*.json`, `tools/msan-shard.py`, `tools/msan-weights.json`, `tools/ci-valgrind.py`, `tools/valgrind-tests.py`, `tools/valgrind-weights.json`, `tools/mutate-node.py`, `tools/node-mutant-weights.json`, `tools/mutate-signer.py`, `tools/signer-mutant-weights.json`), which deep checks and mutants a run picks (`tools/deep-checks.py`), how long and on what the fuzzers run (`tools/run-fuzz.sh`), the node version every regtest run needs (`tools/core-floor.py`), the tests of these tools (`tests/tools/test_ctest_shards.py`, `test_msan_shards.py`, `test_memcheck_shards.py`, `test_node_mutant_shards.py`, `test_signer_mutant_shards.py`, `test_deep_checks_*.py`, `test_core_floor.py`), and the check itself (`tools/check-ci-change-label.py` and its test). A rename counts by both names.
- **How the list stays whole:** it is derived from the workflows, not guessed. The check's test scans every file under `.github/` (comments, `paths:` filters with `**` and `CODEOWNERS` aside) for every file under `tools/` and every `.json` or `.txt` data file it names, a shell variable read as a wildcard, and follows every guarded tool's imports and the `tools/` files it names, through guarded tools in turn. Each file found must be guarded or be listed in the test's `DECIDES_NOTHING` table with the reason it decides nothing about which jobs or tests run, how they are split or with what limits: a check that is itself one of the tests (`tools/check-*.py`, for example), a test or its data (vectors, regtest drivers, mutant lists and the mutation suites other than the node's and the signer's, whose shards `tools/deep-checks.py` splits), the build, or a report. A new workflow step, import or weight file that is neither fails the test, and so does a listed file that is gone, guarded or no longer named. The table is in the guarded test, so adding to it is a CI change too. What the scan cannot see: a file a guarded tool reads under a name it builds at run time from pieces, and files outside `tools/` that are not `.json` or `.txt` (test sources and build files, which are what is tested).
- **The check:** a step of the required job `no addresses or local paths` (`ci.yml`; it runs on every pull request, documents-only included, and in the merge queue) fails when the pull request changes a guarded path, unless the pull request's **current head commit** carries the commit status `ci-change-reviewed` with state `success`. Statuses belong to one commit (SHA), so an approval never carries over to another commit: a later push, a fast-forward to a child of the approved commit, or a force-push to any other commit needs a new approval of that commit. A head that is exactly an approved commit passes, however it got there, since its content is what was read. The latest status of the context on the commit decides, so a later `failure` (or `error`, `pending`) withdraws the approval. A status set by a bot (for example a workflow's own token, `github-actions[bot]`) does not count. The run must test the pull request's current head; a run of an older head is refused and the head's own run decides. There is no time rule. In the merge queue it checks the head commit of every pull request of the group, and each guarded file of the group's diff must come from an approved one. A failed or truncated lookup fails closed. Its test (`tests/tools/test_check_ci_change_label.py`, ctest `ci_change_label`) covers a status on an older commit (refused), on the current head (allowed), a fast-forward after the approval (refused), a force-push back to the parent and forth to the unreviewed child (refused), withdrawal, a bot's status, a stale run, and pull request and merge group events against a stand-in API that keeps statuses per commit.
- **The procedure.** Both reviewers check the CI change itself for tampering, at one named head commit: that no step, action, environment (`GITHUB_PATH`, `GITHUB_ENV`, `env:`, `defaults:`), ctest filter or ignore list drops or fakes a test or a check, and that the guarded hostile files still hold what they held. Each review names that commit's full SHA. When both have passed **that same SHA**, and it is still the pull request's head, the coordinator, never the pull request's author, sets:

      gh api repos/:owner/:repo/statuses/<sha> -f state=success -f context=ci-change-reviewed

  `ci-status.yml` (which runs from `main`) then re-runs `no addresses or local paths` in the pull request's newest run of that commit; for a fork's pull request a maintainer re-runs the job by hand. After any push, the new head has no status: the reviewers read the new head and the coordinator sets the status on it. To withdraw an approval, set `-f state=failure` on the same commit. The label `ci-change-reviewed` is no longer read; it may stay as a marker for people.
- **What it does not do:** it guards the approval, not the content; the reviewers' read is the guard. Anyone with write access can set a status, and here the author and the coordinator share one account, so the check cannot tell who set it beyond refusing bots. A pull request runs the `ci.yml` of its own merge commit, so a pull request that deletes or weakens this step is not refused by it: that edit is under `.github/`, and only the reviewers' read of every `.github/` change catches it. `.github/CODEOWNERS` names the owner for every guarded path, but main does not require a code owner's review. Making that review required, or running this check as a ruleset-required workflow taken from `main` (which a pull request cannot edit), is the owner's setting (D-hostile2-14).

### Mutant lists: the conventions the CI check holds

Every mutation runner reads its list (for example `tests/node/mutants.txt`, then `tests/node/mutants.d/*.txt`). The job `mutant lists apply` (`tools/check-mutant-lists.py`, about a second, nothing built) holds these conventions on every pull request and in the merge queue (`docs/notes/ci.md`, "mutant lists apply"; `CONTRIBUTING.md`, "Mutant lists"):

- **Every entry applies** to exactly one place (or its Nth occurrence exists), read by its runner's own loader.
- **A new mutant names its killing test, or is triaged.** Write `/* Kills NAME. */` beside the assertion that kills it, in a test its runner runs; or triage it with a note its runner reads: `# equivalent NAME: why`, `# untested NAME: why` or `# survivor: NAME why`. The colon follows the name at once; review references go after it.
- **Every triage note names a listed mutant.** A record of a mutant deliberately not listed is written `# not listed NAME: why`, which no runner reads.
- **Guarded triage: signing and key-handling survivors** (since 2026-12-24, review A of #383, H1 and M1: one unreviewed `# harmless` line had turned a signing survivor green, every gate passing). For the signing rules (`tools/signing-mutants.py`), the signer, the key handling and the sealed journal and storage files (`mutate-signer.py`, `mutate-keys.py`, `mutate-s5s6.py`; `tools/mutant_lists.py`, `GUARDED`) a triage line counts only if (1) it gives a written reason, at least 8 words and 40 characters, so `equivalent` alone is refused; (2) the guarded allow list `tools/mutant-triage-allowed.txt` has a row naming the tool, the mutant, the hash of the mutant's present text (file, old, new, occurrence) and who reviewed the reason, so a mutant or rule changed since its review needs a new one; and (3) the mutant is not killed. The runners print `REFUSED` for a line failing (1) or (2) and count its survivor; a killed mutant still triaged prints `STALE` and fails the run. `mutant lists apply` checks (1), (2), every row naming a triage line, and that a `# harmless` line stands in its tool's one triage file (`tools/signing-mutants.d/`, `tools/mutants-s5s6.d/harmless.txt`, `tests/program/keys_mutants.d/harmless.txt`). The allow list, those triage files and the code that reads and honours them are guarded by `ci-change-reviewed` (above) and named in `.github/CODEOWNERS`: a row is added only after both reviewers have checked its reason. The rows of 2026-12-24 for lines triaged before the list existed say "grandfathered". Since 2027-01-01 the signing tool's own mutants of the engine (`tools/signing-mutants.py mutants`, guarded as tool `signing`) can be proven too, in `tools/signing-mutants.d/proven.txt`: `# proven KEY: why`, KEY a hash of the file, the function, the line's code, the mutation and which of the function's equal lines it is. A line that only moves keeps its proof; one whose code changes loses it. A key does not see a change of another line its proof rests on: read the proofs of the functions a change touches.

The check runs no test. Whether a mutant is killed, including an existing one after a code change (#286), is shown only by the mutation runs: the queue's node and signer mutants, the exit list in ctest, and the deep checks. A pull-request job running only the mutants of changed lines is the planned follow-up.

## On unmerged branches

These run in CI only on their own pull requests, and are not on `main`:

| Branch, pull request | Tests | CI today |
|---|---|---|
| `m1a-followup`, 9 | The core follow-up's tests: runner latches, stepped start, restore from backup, simulator faults | No run: the pull request conflicts with `main` |
| `core-contract-slice1`, 21 (stacked on 9) | The contract additions: watch kinds, the restore marker, the simulator invariant "secrets never leave" | Red: the handbook and the three clang jobs fail |
| `signing-core`, 15 (old draft, stacked on 9) | The signing engine as it stood when the draft was opened | Red |

Built and tested only on the build server, not on GitHub: the journal (`journal`), the lobby engine (`lobby`), the signing engine's newer state, and the core follow-up's newer commits (`SLICE1-WORK.md`).

## On the build server, by hand

Run by a builder or reviewer when they choose; results are kept in review notes, not in the repository.

- **Mutation testing**, with a different script per component (`wallet/tests/break-checks.sh`, `tools/mutate-net.py` on `transport`, and others). Survivor lists are in the review notes listed in `reviews/README.md`.
- **The full scale check** (`tree_shapes`) at sizes up to 1,000 members (`docs/notes/tree-scale-check.md`).
- **Long fuzz runs** (millions of inputs per decoder), valgrind, `gcc -fanalyzer`.
- **Comparing `python -I tools/spec-vectors.py` with the specifications.** CI runs the script and its self-checks, but nothing compares its output with the hex printed in the specifications; that was done by hand in the confirmation review.

## Not run anywhere today

- No engine tests: no engine is merged.
- No regtest: the project runs no Bitcoin node (owner's decision, `RECORD.md` section 25).
- **No automated broadcast.** One signet funding transaction was broadcast by hand with `gz-wallet-tx` on 2026-11-12; PR 19 fixed the four problems it showed (`docs/notes/wallet-tx.md`, section 10). Nothing broadcasts in CI.
- No MuSig2 (BIP 327) vectors.
- No kept fuzz corpus, no long fuzz runs in CI (60 seconds per target), no coverage report.
- No Windows or macOS build.
- No nightly job and no long soak runs.
- No interoperability test with a real Lightning node.
- No reproducible build.

# Part 2: planned

Each item names the milestone that adds it (`PLAN.md`). Where a milestone is not decided, it says so.

## Levels

| Level | What runs | What it proves | When it runs | Added by |
|---|---|---|---|---|
| 1. Reference values | The imported tree code against recorded transaction IDs | The foundations behave exactly as upstream | Every push | **Runs today** |
| 2. Standard vectors | Official vectors for signatures, group signing (BIP 327), key derivation, recovery phrases, invoices, and Lightning's message and transaction vectors | We agree with the standards byte for byte | Every push | Partly today: wallet keys (BIP 32, 39, 86), BOLT 8 and BOLT 1 (transport), BIP 341 (wallet transactions). BIP 327 with the signing engine (M1); invoices and channel vectors with M2 |
| 3. Engine tests | One engine at a time, fed events, checked on the actions it returns | Each engine's rules | Every push | Signing round: M1. Lobby and journal: Slice 1. Channel and payment: M2. Exit, watch, schedule: M3 |
| 4. Simulator | A host, many members, a pretend chain and network in one process | The whole system under failure and attack | Short runs every push (today); long runs nightly | Factories in the simulator: M1. Payments: M2. Crash and cheating runs that must pass: M3. Nightly job: not scheduled; wanted before Slice 1 is called done |
| 5. Regtest | The real programs with a real Bitcoin node and Electrum server | The ports and programs, end to end | Core set every push; all scenarios nightly | M5 ("a node of our own for controlled-chain tests") |
| 6. Signet and testnet | Our public host with scripted users | It works on a real network over days | Nightly | Slice runs by hand from Slice 1; nightly with M6 |
| 7. Release candidate | Everything above, at full size and length, plus a clean install by hand | Fit to hand to outside reviewers | Before each release candidate | M6 |

## The simulator, as planned

The main safety net. It is possible because the core does no input or output.

- **Schedules:** a seeded generator picks operations for every party: join, pay, receive, rotate, close, exit (M1 to M4). Liquidity changes and layer updates come later in 1.0, in its receiving-room phase (owner decision 9).
- **Network faults:** each message may be dropped, delayed, duplicated or reordered. *Runs today for the placeholder node.*
- **Crashes:** each party may be stopped at every point where it saves or sends, and restarted from what it saved. *Runs today for the placeholder node.*
- **Cheating:** scripted dishonest hosts and members try each attack in the threat list (`THREAT-MODEL.md`): paying a close to themselves, shrinking a balance, publishing an old state, sending a bad partial signature, withholding a result, altering a nonce. M1 for the signing round; M2 and M3 for the rest.
- **After every step,** the invariants below are checked.
- **On failure,** the seed and schedule are saved so the case becomes a permanent test.

## Invariants, as planned

To be checked after every simulator step and at the end of every regtest scenario. Numbers 4 and part of 5 run today (Part 1); the rest need the engines named.

| # | Invariant | Added by |
|---|---|---|
| 1 | Money is conserved across every state change | M1 (creation), M2 (payments) |
| 2 | Every member can leave alone with at least what they are owed | M3 |
| 3 | A party signs two different transactions that spend the same output only where the safe-to-sign rule allows it (`spec/safety-rule.md` C7): never two trees on one funding output; two cooperative closes only if each pays it at least what it is owed; one channel state number only for the same state on each of a channel's live anchors, with one revocation secret (section 4.1 rule 1). It never sends two different nonces or partial signatures for one round and item | M1 (rounds), M2 (channel states) |
| 4 | Nothing is sent before it is saved | **Runs today** |
| 5 | No secret nonce survives a restart or is used twice | M1 (the restart half runs today as "a confirmation from before a crash releases nothing") |
| 6 | No party's software publishes a state it has cancelled | M2 |
| 7 | Every payment deadline is later than the time needed to exit | M2 and M3 |
| 8 | The host's funding is never signed before every exit is signed | M1 |
| 9 | An honest party is never named as the cause of a failed signing round | M1 |

## Regtest scenarios, as planned (M5)

Each runs through a Bitcoin node and again through an Electrum server. Until a node exists these behaviours are tested in the simulator only.

- Lobby fills to target; lobby starts at the deadline; lobby misses its minimum.
- Join, receive, pay inside the factory, pay out through the host's Lightning node, receive from outside.
- Rotation into a new factory; cooperative close. (Liquidity change and layer update: later in 1.0, its receiving-room phase.)
- A member exits alone with the host gone, through to spendable coins.
- The host publishes an old state; a member publishes an old state.
- Restart of each program in the middle of each operation.
- A member away for the whole response window.
- Restore from backup, then recover without publishing.

## Signet, as planned

- **One supervised funding broadcast** with `gz-wallet-tx` and `gz-chain`: done 2026-11-12. What it found is in `docs/notes/wallet-tx.md` section 10, fixed in PR 19.
- Slice 1, 2 and 3 runs by their walkthroughs (`SLICES.md`).

## Sizes

Routine runs use 4, 8 and 32 members. Nightly runs use 128 and 256. Release candidates run the target of 512. (Today: the simulator runs a placeholder; the one-process scale check runs up to 1,000 by hand.)

## Tooling, as planned

| Item | Added by |
|---|---|
| Fuzzing of every message decoder with a kept corpus and coverage guidance (clang and libFuzzer) | libFuzzer for 60 s per target in CI since PR 16 (the transport and wallet-transaction parsers). Not scheduled: a kept corpus, long runs, the chain parser in libFuzzer form |
| A second compiler (clang) and MemorySanitizer | In CI since PR 16 |
| valgrind in CI on `main` | In CI since PR 16 |
| A thread-error checker for anything concurrent | When the host serves more than one connection at once (a choice still open, `OPEN-QUESTIONS.md` Q4) |
| Coverage reports | Not scheduled |
| A nightly job for long runs | Not scheduled; wanted before Slice 1 is called done |
| One mutation runner and a committed survivors file per component | Not scheduled |
| A CI check that the imported files match `core/superscalar/IMPORT.md` | In CI since PR 16 |
| A CI check that the handbook is current | In CI since PR 16 |
| A CI check that the specifications' hex equals what `tools/spec-vectors.py` prints | Not scheduled. The CI job runs the script and its self-checks only |
| Windows and macOS builds | Depends on the platform decision (`OPEN-QUESTIONS.md` Q3) |
| Reproducible builds, pinned toolchain | Before mainnet |
| Compiler warnings are errors | Always for new code (`-Wall -Wextra -Werror`, `CMakeLists.txt`); the chain port's stricter set is the option `GZ_WERROR`, on in the gcc CI builds, so a newer compiler's new warning does not stop a local build |

## Before a release candidate (M6)

- Every invariant has passing tests at all three of simulator, regtest and signet.
- Every safety rule has its rule-removed test.
- The long simulator run and the fuzzers have run clean for a day.
- Nightly scenarios have been green for seven nights.
- Each engine has had an independent review, and its findings are closed or recorded as accepted.
- The documents state what is unreviewed.

Outside review then begins; the owner arranges it.
