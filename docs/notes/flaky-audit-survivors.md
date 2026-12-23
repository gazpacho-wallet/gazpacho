# The surviving mutants the flaky-test audit saw on main

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.

Written 2026-12-21 (job realfails) from the flaky-test audit (PR #362), row "mutation survivors (Deep 12-16 to 12-19): real". The source is the logs of the nightly deep checks on main: runs 49840731891 (2026-12-16), 50285336584 (2026-12-18, the signing tool), 50478282495 (2026-12-19) and 50807331109 (2026-12-21, the signing tool). Every survivor any of them printed is listed here, with its state on main today.

Triage, one of:

- **killed**: a test on main kills it now (named), or one added here does;
- **equivalent** or **harmless**: with the reason, read by the runner;
- **owed**: needs a test or a runner change; the owner named is a lane, since no one is assigned yet (the coordinator assigns).

## What this branch changes

- The 2026-12-18 triage called four survivors equivalent in prose only, so the nightly run kept failing on them (12-19: keys 1 and keys 2; s5s6 2 had not run). They are now restated where their runners read them: `exec-grant-on-error` and `main-scoped-only` in `tests/program/keys_mutants.d/harmless.txt`, and `wrong_not_counted` and `wrong_not_counted_check` in `tools/mutants-s5s6.d/harmless.txt`. The reasons are the 2026-12-18 ones, unchanged.
- The four funding survivors of 2026-12-16 were run again on today's main (`tools/mutate-funding.py`): all four are killed by `test_funding`.
- The storage mutants of the KDF helper fix (`race_*` in `ports/storage/crypto/tests/mutants.txt`): four killed by the new test in `test_files.c`, two equivalent with reasons.

## Keys (`tools/mutate-keys.py`, `tests/program/keys_mutants.txt`)

| Mutant | Last survived | Triage |
|---|---|---|
| exec-note-index | 12-19 | **owed** (keys lane): an executor mutant only a program test kills: T13 step 8 with the lobby node asking for the join's factory key, asserting used=1 and the member ready (keys_mutants.txt, "not reachable on main") |
| exec-grant-on-error | 12-19 | equivalent, restated here (the fatal error stops everything before the grant's only consumer; the next incarnation clears it) |
| main-scoped-only | 12-19 | equivalent by H3, restated here (the executor sets the key routing at every incarnation's first start step) |
| main-role, exec-gate-close-keeps-grant | 12-16 | killed since 12-18 by T13 (`derived_keys.py`) steps 6 and 12 (PR #328) |
| raw-no-zero-fail, host-no-zero-fail, pub-wipe, scope-index-range, scope-raw, exec-forget, exec-forget-all | 12-16 | equivalent, already in harmless.txt |
| main-payout-check | 12-16 | harmless (self-check), already in harmless.txt |
| exec-sign-range, exec-pub-range | 12-16 | harmless (defence in depth), already in harmless.txt |

## Net (`tools/mutate-net.py`, `tests/net/mutants.txt`)

| Mutant | Last survived | Triage |
|---|---|---|
| peers-max-conns-off | 12-19 | **owed** (net lane): not reachable by a deterministic test today (mutants.txt, the reviewer's c11); needs a test that fills the connection table before a handshake completes |
| env-lazy-release-gone | 12-19 | equivalent, in harmless.txt |
| env-part-capped-again, env-part-odd-type-kept, peers-ping-same-length | 12-16 | equivalent, in harmless.txt (net 0, 4 and 7 passed on 12-19) |

## S5/S6 program storage (`tools/mutate-s5s6.py`, `tools/mutants-s5s6.txt`)

| Mutant | Last survived | Triage |
|---|---|---|
| view_inc | 12-19 | **owed** (storage lane): the follow-up test with two forked copies of one folder (mutants-s5s6.txt) |
| setup_no_counter | 12-19 | **owed** (storage lane): killed by `program_journal_kill`, which only the wider rerun set runs (`GZP_MUT_TESTS`); the nightly shard should use that set for it, or a faster test should catch it |
| wrong_not_counted, wrong_not_counted_check | 12-16 | equivalent in the program, restated here |
| append_no_flush | 12-16 | **owed** (storage lane): the sync-failure cases of `program_storage_failure` on the journal store (the list's follow-up) |
| settle_newer | 12-16 | **owed** (storage lane): a readout of guard.gzg's counter in the dump, compared with the journal's after each kill (the list's follow-up) |
| mark_restart | 12-16 | **owed** (storage lane): no triage, and shard s5s6 2 has not run since 12-16 (deadline); rerun it first |
| view_kept, sealed_create, commit_recheck, frame_small_len, counter_format | 12-16 | harmless, in harmless.txt |

## Funding (`tools/mutate-funding.py`)

| Mutant | Last survived | Triage |
|---|---|---|
| member-whole-tree, load-unknown-even, load-unknown-type, load-bad-state | 12-16 | killed on today's main by `test_funding` (run here; the shards have not run since 12-16) |

## Tree (`tools/mutate-tree.py`)

All 30 survivors of 12-16 (shards 0, 1, 2 and 5) are killed or triaged on 12-19, each checked in that run's log: `f1-worst-null-open` and `f1-worst-end-ignored` are killed (by terms); the other 28 (`c5-path`, `c5-path-length`, `c5-timeout-direction`, `c1-import-bytes`, `c8-channel-terms`, `c8-fixed-levels`, `c8-leaf-count`, `d2-rebuild-order`, `f1-cost-last-member`, `fee-no-supply-cap`, `fixed-input-boundary`, `gate-height-zero`, `gate-leaves-output`, `gate-leaves-parse`, `gate-txlen`, `glue-fee-audit`, `glue-placement`, `glue-point-prefix`, `leaf-signers-2`, `leaf-tx-outputs-1`, `max-members-2`, `path-wrong-member`, `r1-build-sum-unchecked`, `r1-import-distribution-any-mode`, `r1-member-step5-off`, `r1-requirement-past-max`, `split-leaves-count`, `vsize-floor`) print "survivor (triaged: ...)" with their reasons from `tests/tree/mutants.txt`.

Shard 0 still exited 1 on 12-19 although it printed no untriaged survivor; the log does not say why (the shard's time budget is the likely cause). **Owed** (coordinator): one rerun of tree shard 0.

## Signing (`tools/signing-mutants.py`, generated)

The signing tool generates its mutants from the operators of `core/signing/signing.c`, `sign_tx.c` and `round_msg.c` and has no triage list. Its 16 shards printed 451 distinct survivors (by file, line and operator) on 12-18 and 12-21; 8 shards on 12-18 and 4 on 12-21 finished, the rest were stopped by the nightly deadline. They are listed one per line, with the date seen, in [flaky-audit-survivors-signing.txt](flaky-audit-survivors-signing.txt).

Triage: **owed** (signing lane, SAFE). None is triaged here: a generated survivor needs its line read in the version of the day (the line numbers move between the two runs), and the tool needs a triage list before any survivor can be marked equivalent. First step: give `tools/signing-mutants.py` a triage list in the form `tools/mutant_lists.py` reads, then work through the file by file.

## Not survivors, but the same nightly runs failed

- tower (12-16): 27 and 29 mutants did not compile; the list was retargeted on 12-20 (commit 87409f13) and has not run since. **Owed** (coordinator): one run of the tower shards.
- storage (12-16): the runner did not link; green on 12-19.
- journal (12-16) and lobby (12-16): the runner did not build or configure; not run since (deadline). **Owed** (coordinator): one run each.
- 12-19: 33 shards did not start (the nightly deadline), so exit, lock, lock-program, onion, signer, signing-rules and the shards above have no result since 12-16.
