# The signing tool's surviving mutants on main

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.

Written 2026-12-25 (job sigsurv); every equivalent re-checked in the fix round on reviews a and b (below). Names, lines and line numbers are as on main aaae7ef4 (merged into the branch on 2026-12-25; every row was renumbered from the PR's first base 2a71ea87 by the line's text, and each name was checked to be a mutant the tool makes on the merged tree); lines move when the engine changes. Sources: the nightly deep checks' signing shards on main, runs 50285336584 (2026-12-18, commit b27df777, the shards that finished), 50807331109 (2026-12-21, 384761d7) and 51585885193 (2026-12-24, d9cbcc75), plus this job's own runs of the tool on today's main (`tools/signing-mutants.py mutants --names`).

## The night of 2026-12-24

The run's summary counts 116 survivors (96 in `signing.c`, 12 in `sign_tx.c`, 8 in `round_msg.c`). Those are the SURVIVOR lines of the three signing shards that finished: 10, 11 and 12 of 16, with 32, 41 and 43 survivors in 236, 283 and 326 minutes. Shards 13 and 14 hit the run's deadline after 118 and 79 minutes. Before they stopped they printed 33 more survivors (24 and 9), which the summary does not count. That makes 149 in all (129, 12, 8), and every one is listed below under its name on main. The other 11 signing shards did not run that night.

## Mapping to main

The 2026-12-24 nightly ran before #211 (DG-2, the explanation records) was merged. #211 changed 147 lines of `signing.c`, so the nightly's `signing.c` line numbers do not name today's mutants. `sign_tx.c` and `round_msg.c` are unchanged. Each night's mutant was mapped to today's mutant with the same line text and the same mutation (difflib over the file's lines). One old survivor's line changed under #211 (old 1670, `&&` → `||`), so it has no mutant on main. #211's new lines give 51 mutants that no night ran. No mutant has a killed verdict in one night and a survived verdict in another.

On main the tool makes 2781 mutants: `signing.c` 2271, `round_msg.c` 291, `sign_tx.c` 219. 955 of them were never run by any night (shards that timed out), and this job runs them in batches (see "Still to run").

## #211's explanation records

None of the nightly's `signing.c` survivors (the summary's 96, or all 129) lies in a line #211 added or changed. #211 merged after the run, and on main no survivor's line holds a rule code, a trace or a diagnostic call. One survivor is in a reason-code line: 893 (`exposed[i].why = 0` deleted, when a slot is freed). It is listed below under its class. So there is nothing to split between API-contract reasons and cosmetic ones: the reason codes the tests below assert (`GZ_SIGN_WHY_*` from `check_def`) are API contract, and no survivor was triaged as cosmetic.

## Classes

- **killed**: a test added here kills it (named: test, function). Each was checked by building the mutant (`GZ_MUTATION_BUILD`) and running the named test, and each assertion carries `/* Kills NAME. */`.
- **equivalent**: no input can tell the mutant from the original (return code, reason code, bytes sent or saved, state a caller reads, what a hook is passed, memory safety). Each proof names its line. In the fix round every equivalent was run again as a mutant against the branch's signing tests (Release, and ASan+UBSan) and its proof re-read by two independent reads; the rows that moved are listed under "Fix round 1".
- **memory-only** (D-sigsurv-3): the mutant reads or writes one entry past a count (or past an array at its ceiling) and changes no outcome. The entry past the count is zero, because definitions and tables are cleared before use, and the loop body skips a zero entry. Only ASan or valgrind sees it, and the mutation build runs neither. These are not claimed equivalent.
- **memory-tested**: a mutant that only overruns memory or reads it uninitialised, killed by a test under a sanitizer and by nothing in the Release mutation build. The table says which: **killed under ASan+UBSan only** (`GZ_SANITIZE=ON`; 34 rows) or **killed under clang MSan only** (the uninitialised reads; 4 rows), with the sanitizer's report. These kills were verified on this job's builds only: no CI job rebuilds these mutants under a sanitizer, so the nightly's Release shards print every one of them as `SURVIVOR` (see "Killed under a sanitizer only" below; D-sigsurv-8, D-sigsurv-16).
- **open**: not classified. The only open rows are the two proposed for the owner (see below and the PR body).
- **unreachable**: the line checks a library result that fails only on arguments the engine never passes. Keep it: the checklist requires checking the library's results.
- **dead code**: the mutated value is never read. A follow-up can delete it.
- No survivor so far shows a defect in the original code.
- `gz_sign_handle`'s final key wipe (3613): every exit path wipes; the delete is killed by `test_sv_handle_wipes`, which puts real keys in the work area before each event and reads it back after the call.
- Rows left **open** with "proposed for the owner" are listed with their reasons in the PR body; they are not triaged.
- `gz_sign_holds_scope` (D-sigsurv-5): the code is right; its header comment is corrected and the behaviour pinned (`test_sv_holds_scope`).

A name is the tool's own (`FILE:LINE OP`). No runner reads this file. Since 2027-01-01 the tool reads the proofs of the rows **equivalent**, **unreachable** and **dead code** from `tools/signing-mutants.d/proven.txt` (D-sigsurvb-1; until then it had no form for these names, D-sigsurv-1); the other classes stay survivors there.

After the merge of main (2026-12-25): main added one line at the top of `signing.c` and seven in `sign_item`, changing the text of no survivor's line; every row, proof and `Kills` mark was renumbered by the line's text (+1 from line 7, +8 from line 1350) and each name checked against the tool's own list on the merged tree. No survivor lies in `sign_item`, the one engine function main touched.


## Fix round 1 (reviews a and b of the PR)

The reviews found "equivalent" verdicts that were wrong. Every one of the 119 was then run again as a mutant against the branch's signing tests (`test_signing_wb` survivors and main sections, `test_round_msg`, `test_close_round`, `test_signing` g2), in Release and under ASan+UBSan, and every proof re-read against the code by two independent reads. Rows marked **(r1)** in the table moved in this round; their old class is given in brackets.

**30 of the 119 equivalents moved** (25 to killed, 5 to memory-tested); also 1 open to memory-tested; the proofs of the other 89 were rewritten (each names its line).

- `signing.c:3154 return 0;->return 1;` (was equivalent, now **killed**): test_signing_wb test_sv_replay_other_started_same_batch (wb_survivors_review.h:34): sv_restart_with(&h, 1, l, k) == GZ_ERR_CORRUPT
- `signing.c:494 >=->>` (was equivalent, now **killed**): test_signing_wb test_sv_definition_tier_first (wb_survivors_review.h:74): check_def(e, &d, &scratch) == GZ_SIGN_WHY_INVALID_ROUND
- `signing.c:214 !(?=[a-z(])->` (was equivalent, now **killed**): test_signing_wb test_sv_needs_tick (wb_survivors.h:552): needs_tick(e) == 1
- `signing.c:2885 delete` (was equivalent, now **memory-tested**): test_signing_wb test_sv_host_build_inputs (wb_survivors_review.h:120), under clang MSan: the build hook's inputs are read uninitialised (in a Release build the same check fails only if the stack bytes are not zero)
- `signing.c:2877 delete` (was equivalent, now **killed**): test_signing_wb test_sv_host_build_inputs (wb_survivors_review.h:120): sv_hin.clean == sv_hin.calls
- `signing.c:3086 delete` (was equivalent, now **killed**): test_signing_wb test_sv_resume_checks (wb_survivors.h:2644): sv_work_clear(e)
- `signing.c:2799 (?<![<>=!-])<(?![<=])-><=` (was equivalent, now **memory-tested**): test_signing_wb test_sv_kept_at_ceilings, under ASan+UBSan: index 65 out of bounds for type 'gz_tree_participant_t [65]'
- `signing.c:2348 (?<![<>=!-])<(?![<=])-><=` (was equivalent, now **memory-tested**): test_signing_wb test_sv_kept_at_ceilings, under ASan+UBSan: index 4 out of bounds for type 'uint8_t [4]'
- `signing.c:2056 (?<![<>=!-])<(?![<=])-><=` (was equivalent, now **memory-tested**): test_signing_wb test_sv_member_result_tier_past, under ASan+UBSan: index 4 out of bounds for type 'uint8_t [4]'
- `signing.c:3230 >=->>` (was equivalent, now **memory-tested**): test_signing_wb test_sv_replay_signed_index_past, under ASan+UBSan: index 512 out of bounds for type 'gz_sign_item_t [512]'
- `signing.c:2800 (?<![<>=!-])<(?![<=])-><=` (was open, now **memory-tested**): test_signing_wb test_sv_kept_at_ceilings, under ASan+UBSan: index 512 out of bounds for type 'uint8_t [512]'
- `signing.c:294 delete` (was equivalent, now **killed**): test_signing_wb test_sv_handle_wipes (wb_survivors.h:1515): r != NULL && sv_work_clear(e0) && sv_work_clear(e1)
- `signing.c:295 delete` (was equivalent, now **killed**): test_signing_wb test_sv_handle_wipes (wb_survivors.h:1515): r != NULL && sv_work_clear(e0) && sv_work_clear(e1)
- `signing.c:296 delete` (was equivalent, now **killed**): test_signing_wb test_sv_load_begin_resets (wb_survivors.h:960): sv_keys_clear(e) && all_zero(e->work_ckey, 33)
- `signing.c:310 delete` (was equivalent, now **killed**): test_signing_wb test_sv_take_keys_fresh (wb_survivors_review.h:348): e0->keys_port == 0
- `signing.c:1313 delete` (was equivalent, now **killed**): test_signing_ctime (signing_ctime, valgrind memcheck on the Debug build): with the mark deleted, the branch on nonce_gen's result is reported as depending on secret data (it is the ctime job, which the mutation tool does not run)
- `signing.c:1535 &&->||` (was equivalent, now **killed**): test_signing_wb test_sv_hold_keys_held (wb_survivors_review.h:385): hold_keys(e0, r, 0, &took) == 1 && took == 1 && sv_key_calls == 4 && e0->keys_held == KEYS_CONTRIBUTION
- `signing.c:1535 \|\|->&&` (was equivalent, now **killed**): test_signing_wb test_sv_hold_keys_held (wb_survivors_review.h:377): hold_keys(e0, r, 1, &took) == 1 && took == 0
- `signing.c:1535 !(?=[a-z(])->` (was equivalent, now **killed**): test_signing_wb test_sv_hold_keys_held (wb_survivors_review.h:380): hold_keys(e0, r, 0, &took) == 1 && took == 0 && sv_key_calls == 2 && e0->keys_held == KEYS_CONTRIBUTION
- `signing.c:2512 delete` (was equivalent, now **killed**): test_signing_wb test_sv_combine_drops_keys (wb_survivors_review.h:416): sv_work_clear(e0)
- `signing.c:2817 delete` (was equivalent, now **killed**): test_signing_wb test_sv_kept_at_ceilings (wb_survivors_review.h:227): all_zero(&e0->pending, sizeof e0->pending)
- `signing.c:892 delete` (was equivalent, now **killed**): test_signing_wb test_sv_exposure_again_resets (wb_survivors_review.h:542): e->exposed[0].state == GZ_SIGN_ROUND_FREE
- `signing.c:893 delete` (was equivalent, now **killed**): test_signing_wb test_sv_exposure_again_resets (wb_survivors_review.h:543): e->exposed[0].why == 0 && e->exposed[0].ticks == 0
- `signing.c:1842 return 0;->return 1;` (was equivalent, now **killed**): test_signing_wb test_sv_release_and_exposure (wb_survivors.h:1714): em.st == GZ_ERR_ARGUMENT && list.count == 0 && e->n_exposures == n0
- `signing.c:1189 (?<![<>=!-])<(?![<=])-><=` (was equivalent, now **killed**): test_signing_wb test_sv_load_counts_named_tiers (wb_survivors_review.h:329): sv_last_abort(&h, 1) == (int)gz_sign_reason(GZ_SIGN_WHY_CAPACITY, 0)
- `signing.c:1216 \|\|->&&` (was equivalent, now **killed**): test_close_round test_sv_close_c10_outpoint_whole (test_close_round.c:1045): last_abort(&h, 1) != 6 && e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 1
- `signing.c:2910 delete` (was equivalent, now **killed**): test_signing_wb test_sv_host_begin_readback_refused (wb_survivors_review.h:437): sv_work_clear(e0)
- `signing.c:3157 \|\|->&&` (was equivalent, now **killed**): test_signing_wb test_sv_replay_zero_id (wb_survivors_review.h:488): sv_restart_with(&h, 1, l, (size_t)ms0 + 1) == GZ_ERR_CORRUPT
- `signing.c:3240 &&->||` (was equivalent, now **killed**): test_signing_wb test_sv_replay_signed_after_complete (wb_survivors_review.h:521): h_find(&h, 1, id) && h_find(&h, 1, id)->state == GZ_SIGN_ROUND_COMPLETE
- `signing.c:2909 delete` (was equivalent, now **killed**): test_signing_wb test_sv_host_begin_readback_refused (wb_survivors_review.h:438): gz_sign_latest(e0) == NULL && all_zero(&e0->pending, sizeof e0->pending)
- `signing.c:3756 delete` (was equivalent, now **killed**): test_signing_wb test_sv_drop_scope_close_only (wb_survivors_review.h:571): e->exposed[0].state == GZ_SIGN_ROUND_UNFINISHED

## Totals

420 survivors on main; dead-code 2, equivalent 89, killed 287, memory-tested 38 (34 killed under ASan+UBSan only, 4 under clang MSan only; verified locally, no CI job re-runs them), open 2, unreachable 2

## Killed under a sanitizer only: what the nightly shows

- The 38 memory-tested rows are named below in the tool's `--names` form (one name a line). They are kept in this file, not as list files: `check-mutant-lists.py` rightly refuses a tracked mutant list that no runner reads.
- The nightly's signing shards build Release with `GZ_MUTATION_BUILD=ON` and no sanitizer (`tools/deep-checks.py`, `CONFIGURE`), so each of the 38 survives there and is printed as `SURVIVOR`.
- The summary cannot mark them as triaged. The signing tool's mutants are generated: it has no list (`list=None, generated=True`), it reads no triage note (`tools/check-mutant-lists.py`'s `READS` has no entry for it), and the summary counts every `SURVIVOR` line of its output. So "killed under a sanitizer only" has no form the summary accepts today, and no rule was loosened to make one: until the CI change, the nightly's signing count includes these 38, and this file is where they are told apart.
- The CI change (a separate, reviewed PR; written out in this PR's body under "CI follow-up"): the two lists below become gating list files under `tools/`, read by the new shards and checked by `check-mutant-lists.py`; the nightly runs `signing-mutants.py mutants --names` over the first on a `GZ_SANITIZE=ON` mutation build and over the second on a clang MSan mutation build, where a `SURVIVOR` fails; and the summary lists a Release survivor that its sanitizer shard killed that night apart, not as a survivor.

Killed under ASan+UBSan only (34):

```
core/signing/signing.c:497 \|\|->&&
core/signing/signing.c:499 >=->>
core/signing/signing.c:653 (?<![<>=!-])<(?![<=])-><=
core/signing/signing.c:682 (?<![<>=!-])<(?![<=])-><=
core/signing/signing.c:744 (?<![<>=!-])<(?![<=])-><=
core/signing/signing.c:754 (?<![<>=!-])<(?![<=])-><=
core/signing/signing.c:778 (?<![<>=!-])<(?![<=])-><=
core/signing/signing.c:803 (?<![<>=!-])<(?![<=])-><=
core/signing/signing.c:804 (?<![<>=!-])<(?![<=])-><=
core/signing/signing.c:806 (?<![<>=!-])<(?![<=])-><=
core/signing/signing.c:808 (?<![<>=!-])<(?![<=])-><=
core/signing/signing.c:924 (?<![<>=!-])<(?![<=])-><=
core/signing/signing.c:944 (?<![<>=!-])<(?![<=])-><=
core/signing/signing.c:1443 (?<![<>=!-])<(?![<=])-><=
core/signing/signing.c:1817 (?<![<>=!-])<(?![<=])-><=
core/signing/signing.c:1848 (?<![<>=!-])<(?![<=])-><=
core/signing/signing.c:1884 >=->>
core/signing/signing.c:1940 (?<![<>=!-])<(?![<=])-><=
core/signing/signing.c:2056 (?<![<>=!-])<(?![<=])-><=
core/signing/signing.c:2348 (?<![<>=!-])<(?![<=])-><=
core/signing/signing.c:2799 (?<![<>=!-])<(?![<=])-><=
core/signing/signing.c:2800 (?<![<>=!-])<(?![<=])-><=
core/signing/signing.c:2807 (?<![<>=!-])<(?![<=])-><=
core/signing/signing.c:3171 &&->||
core/signing/signing.c:3230 >=->>
core/signing/signing.c:3608 (?<![<>=!-])<(?![<=])-><=
core/signing/sign_tx.c:22 (?<![<>=!-])<(?![<=])-><=
core/signing/sign_tx.c:24 (?<![<>=!-])<(?![<=])-><=
core/signing/sign_tx.c:63 (?<![<>=!-])<(?![<=])-><=
core/signing/sign_tx.c:159 (?<![<>=!-])<(?![<=])-><=
core/signing/sign_tx.c:209 (?<![<>=!-])<(?![<=])-><=
core/signing/sign_tx.c:242 (?<![<>=!-])<(?![<=])-><=
core/signing/sign_tx.c:307 (?<![<>=!-])<(?![<=])-><=
core/signing/round_msg.c:327 (?<![<>=!-])<(?![<=])-><=
```

Killed under clang MSan only (4):

```
core/signing/signing.c:2885 delete
core/signing/signing.c:3360 delete
core/signing/signing.c:3361 delete
core/signing/sign_tx.c:85 return 0;->return 1;
```

## Still to run

- 902 of the 955 mutants no night ran have not been run on main yet (this job ran 53).
- 185 of the 185 survivors seen only on 2026-12-18 (older code) have not been rerun on main yet; until then they are listed above as survivors.
- Both lists go to GitHub's runners with `tools/signing-mutants.py mutants --names FILE` (D-sigsurv-6).

## One-past reads inside the same struct (D-sigsurv-8 (d)): every site

A loop one entry past its count, where the entry past it is still inside the engine's struct, so no sanitizer sees it. Each is tested by making the bytes past the count read as a matching entry (with a control that counts it), so the wrong read changes the outcome:

- `signing.c:661` (add_known / the known table's walk): the place past n_known made to read as the identifier; (batch 1).
- `signing.c:1437` (round_all_nonces over items[]): items[n_items] made to read as an item; (batch 1).
- `signing.c:901` (exposure_meta over exposed[]): the place past n_exposures holding the round's identifier; test_sv_slots_one_too_far.
- `signing.c:934` (unresolved over rounds[]): rounds[GZ_SIGN_MAX_ROUNDS] (the host's kept area) as a Complete round; test_sv_slots_one_too_far.
- `signing.c:1026` (h11_refuses over rounds[]): rounds[GZ_SIGN_MAX_ROUNDS] as a Complete round of the lobby; test_sv_slots_one_too_far.
- `signing.c:1038` (h11_refuses over exposed[]): the place past n_exposures as an entry of the lobby; test_sv_slots_one_too_far.
- `signing.c:528` (check_def's parent search over items[] and its txid cache): items[n_items] holding a real parent, its id still cached; test_sv_parent_past_count.
- `signing.c:1906` (member_all_nonces over items[]): items[n_items] as a copy of an own item, its nonces signed for that index; test_sv_all_nonces_index_past.
- `signing.c:2376` (may_have_released over tier_state[]): tier_state[n_tiers] as "signed"; test_sv_release_and_exposure.
- `signing.c:1163` (load_round's close prior list over rounds[]): rounds[GZ_SIGN_MAX_ROUNDS] as an earlier close attempt; test_sv_close_prior_bounds.
- `signing.c:1170` (load_round's unheld close attempts over exposed[]): the place past n_exposures as an unheld attempt; test_sv_close_prior_bounds.
- `signing.c:1206` (load_round's close C10 guard over rounds[]): rounds[GZ_SIGN_MAX_ROUNDS] as an Unfinished creation on the close's outpoint; test_sv_close_c10_slots.
- `signing.c:1238` (load_round's C7 nonce-step check over rounds[]): rounds[GZ_SIGN_MAX_ROUNDS] as an Active round with another tree; test_sv_c7_nonce_step_rounds.
- `signing.c:1071` (lobby_abandoned over rounds[]): rounds[GZ_SIGN_MAX_ROUNDS] as an Abandoned round of the lobby; test_sv_past_items_and_slots.
- `signing.c:1076` (lobby_abandoned over exposed[]): the place past n_exposures as an Abandoned entry of the lobby; test_sv_past_items_and_slots.
- `signing.c:1213` (load_round's close C10 guard over exposed[]): the place past n_exposures as an Unfinished creation entry on the close's outpoint; test_sv_close_c10_slots.
- `signing.c:1425` (build_abort's per-item list over items[]): items[n_items] as an own item of the tier, the buffer ending where the list ends; test_sv_past_items_and_slots.
- `signing.c:1634` (member_begin_tier's nonces over items[]): items[n_items] as an own item of the next tier; test_sv_past_items_and_slots.
- `signing.c:2015` (check_result over items[]): items[n_items] as a copy of an own item, the result re-signed by the host; test_sv_result_index_past.
- `signing.c:3387` (gz_sign_resume over exposed[]): the place past n_exposures marked as a held round's entry; test_sv_resume_checks.
- `signing.c:3476` (unfinished_due over exposed[]): the place past n_exposures read as a due Unfinished entry; test_sv_unfinished_due.
- `signing.c:3747` (gz_sign_drop_scope over rounds[]): rounds[MAX] (the kept area) read as an Active round of the scope; test_sv_scope_calls.
- `signing.c:3775` (gz_sign_drop_scope over exposed[]): the place past n_exposures read as an entry of the dropped scope; test_sv_scope_calls.
- `signing.c:3804` (gz_sign_partials_out over exposed[]): the place past n_exposures read as an entry with partials out; test_sv_scope_calls.
- `signing.c:3726` (gz_sign_forget_scope over kept[]): kept[MAX] (the known table) read as a kept round of the scope; test_sv_scope_calls.
- `signing.c:3786` (gz_sign_forget_kept_unless over kept[]): kept[MAX] (the known table) read as a kept round; test_sv_scope_calls.
- `signing.c:3833` (gz_sign_holds_scope over kept[]): kept[MAX] (the known table) read as a kept round of the scope; test_sv_scope_calls.
- `signing.c:3333` (replay of round_archived): the 32 bytes past the record's last identifier read as the round's; test_sv_replay_archived.
- `signing.c:2807` (kept_message over tier_state[]): a tier past n_tiers marked done in the kept entry; test_sv_kept_answers.
- `signing.c:2327` (members_missing over items[]): items[n_items] made to read as an item of member 1 with an empty slot; test_sv_blame_and_missing.
- `signing.c:2683` (abort_blame over rounds[]): rounds[MAX] (the kept area) read as a round of the same funding output left at a host restart; test_sv_blame_and_missing.
- `signing.c:3691` (gz_sign_member_left over participants[]): participants[n_participants] holding member 1's key; test_sv_member_left_past.

## The table

"survived in": the nights (12-18, 12-21, 12-24) and this job's run on main ("here") whose run of the mutant survived.

| # | file:line | mutation | function | survived in | class | killing test, or proof |
|---|---|---|---|---|---|---|
| 1 | signing.c:188 | `<` → `<=` | emit_send_r | 12-18,12-21 | equivalent (r1: proof rewritten) | signing.c:188: every length that reaches it is 0 or a message the engine encoded or restored through saved_msg, each carrying at least its 34-byte round-id record after the 38-byte header: len == 38 never occurs. |
| 2 | signing.c:214 | remove `!` | needs_tick | 12-18,12-21,12-24 | killed (r1; was equivalent) | test_signing_wb test_sv_needs_tick (wb_survivors.h:552): needs_tick(e) == 1 |
| 3 | signing.c:215 | `==` → `!=` | needs_tick | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_needs_tick: 1 with a member exposure unsettled, 0 when none |
| 4 | signing.c:215 | `return 1;` → `return 0;` | needs_tick | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_needs_tick: 1 with a member exposure unsettled |
| 5 | signing.c:294 | delete statement | drop_keys | 12-18 | killed (r1; was equivalent) | test_signing_wb test_sv_handle_wipes (wb_survivors.h:1515): r != NULL && sv_work_clear(e0) && sv_work_clear(e1) |
| 6 | signing.c:295 | delete statement | drop_keys | 12-18 | killed (r1; was equivalent) | test_signing_wb test_sv_handle_wipes (wb_survivors.h:1515): r != NULL && sv_work_clear(e0) && sv_work_clear(e1) |
| 7 | signing.c:296 | delete statement | drop_keys | 12-18 | killed (r1; was equivalent) | test_signing_wb test_sv_load_begin_resets (wb_survivors.h:960): sv_keys_clear(e) && all_zero(e->work_ckey, 33) |
| 8 | signing.c:310 | delete statement | take_keys | 12-18,12-21 | killed (r1; was equivalent) | test_signing_wb test_sv_take_keys_fresh (wb_survivors_review.h:348): e0->keys_port == 0 |
| 9 | signing.c:359 | `return 0;` → `return 1;` | signed_by | 12-18 | killed | test_signing_wb test_sv_signed_envelope: a message without record 240 is signed by no one |
| 10 | signing.c:386 | `return 0;` → `return 1;` | sign_env | 12-21,12-24 | killed | test_signing_wb test_sv_signed_envelope: no key from the hook: no signature, nothing to send |
| 11 | signing.c:402 | `return 0;` → `return 1;` | msg_end_signed | 12-18 | killed | test_signing_wb test_sv_signed_envelope: a message the writer could not hold: nothing to send |
| 12 | signing.c:420 | `>=` → `>` | gz_sign_item_set_tx | 12-21,12-24 | killed | test_signing_wb test_sv_round_id_spent: gz_sign_item_set_tx refuses an index past the items, nothing written |
| 13 | signing.c:423 | delete statement | gz_sign_item_set_tx | 12-18 | killed | test_sv_set_tx_refused_empties |
| 14 | signing.c:424 | delete statement | gz_sign_item_set_tx | 12-18 | killed | test_sv_set_tx_refused_empties |
| 15 | signing.c:454 | `\|\|` → `&&` | check_def | 12-21,12-24 | killed | test_signing_wb test_sv_definition: 1 and 0 participants refused before the position is set |
| 16 | signing.c:455 | `\|\|` → `&&` | check_def | 12-21,12-24 | killed | test_signing_wb test_sv_definition: 0 and MAX+1 tiers refused |
| 17 | signing.c:466 | `+ 1` → `- 1` | check_def | 12-21 | killed | test_signing_wb test_sv_definition: a contribution key equal to the next participant's factory key refused |
| 18 | signing.c:494 | `>=` → `>` | check_def | 12-21,12-24 | killed (r1; was equivalent) | test_signing_wb test_sv_definition_tier_first (wb_survivors_review.h:74): check_def(e, &d, &scratch) == GZ_SIGN_WHY_INVALID_ROUND |
| 19 | signing.c:497 | `\|\|` → `&&` | check_def | 12-18 | memory-tested: killed under ASan+UBSan only | test_signing_wb test_sv_definition under ASan+UBSan: an item of 66 signers is refused before its signer list is read past its array |
| 20 | signing.c:499 | `>=` → `>` | check_def | 12-21 | memory-tested: killed under ASan+UBSan only | test_signing_wb test_sv_signer_ceiling under ASan+UBSan: a signer index of 65 is refused before it indexes the participants |
| 21 | signing.c:516 | `\|\|` → `&&` | check_def | 12-21,12-24 | killed | test_signing_wb test_sv_definition: a spent or funding script whose second byte is not 0x20 refused |
| 22 | signing.c:528 | `<` → `<=` | check_def | 12-18 | killed | test_sv_parent_past_count (parent moved past the count, its id still cached) |
| 23 | signing.c:529 | `\|\|` → `&&` | check_def | 12-21 | equivalent (r1: proof rewritten) | signing.c:529 parses as (j == i && !txok[j]) \|\| !same: item i parsed at 509, so j == i differs only if an item's txid equals the txid it spends (a hash cycle); for j != i a stale work_txid[j] leads only to the re-parse at 530, which fails and continues. |
| 24 | signing.c:543 | `\|\|` → `&&` | check_def | 12-18 | killed | test_signing_wb test_sv_definition: a definition with a tier holding no item is refused |
| 25 | signing.c:568 | delete statement | hash_items | 12-21,12-24 | killed | test_signing_wb test_sv_round_id_spent: an item that does not parse hashes the zero outpoint, not the item before it's |
| 26 | signing.c:631 | `>` → `>=` | keep_clock | 12-18 | equivalent (r1: proof rewritten) | signing.c:631: with m == keep_mono it adds 0. |
| 27 | signing.c:631 | `&&` → `\|\|` | keep_clock | 12-18 | killed | test_signing_wb test_sv_keep_clock_and_inputs: the keep clock's first reading is the wall time, never the monotonic clock's value |
| 28 | signing.c:633 | delete statement | keep_clock | 12-18 | killed | test_signing_wb test_sv_keep_clock_and_inputs: after the first reading the monotonic progress counts while the wall clock stands still |
| 29 | signing.c:634 | `>` → `>=` | keep_clock | 12-18 | equivalent (r1: proof rewritten) | signing.c:634: with w == keep_now the assignment changes nothing. |
| 30 | signing.c:651 | delete statement | filter_positions | 12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:651 is (void)e;: no effect. |
| 31 | signing.c:653 | `<` → `<=` | filter_positions | 12-21,12-24 | memory-tested: killed under ASan+UBSan only | test_close_round (ASan+UBSan build): runtime error: index 32 out of bounds for type 'uint8_t [32]' |
| 32 | signing.c:660 | `<` → `<=` | known_exactly | 12-18 | equivalent (r1: proof rewritten) | signing.c:660: with n_known == GZ_SIGN_MAX_KNOWN both arms give the same value. |
| 33 | signing.c:661 | `<` → `<=` | known_exactly | 12-18 | killed | test_signing_wb test_sv_ceilings: with the exact list full, an identifier equal to the bytes just past the list is not known exactly (never a false yes) |
| 34 | signing.c:682 | `<` → `<=` | add_known | 12-21,12-24 | memory-tested: killed under ASan+UBSan only | test_close_round (ASan+UBSan build): runtime error: index 10 out of bounds for type 'uint32_t [10]' |
| 35 | signing.c:689 | `\|\|` → `&&` | settled | 12-18 | killed | test_sv_evict_settled_states |
| 36 | signing.c:728 | `\|\|` → `&&` | port_open | 12-21,12-24 | killed | test_sv_port_open_answers |
| 37 | signing.c:744 | `<` → `<=` | keep_exposed_state | 12-18 | memory-tested: killed under ASan+UBSan only | test_signing_wb test_sv_loops_at_ceilings (b) under ASan+UBSan: keep_exposed_state with 4096 entries reads none past the table |
| 38 | signing.c:754 | `<` → `<=` | exposed_of | 12-18 | memory-tested: killed under ASan+UBSan only | test_signing_wb test_sv_loops_at_ceilings (b) under ASan+UBSan: exposed_of with 4096 entries reads none past the table |
| 39 | signing.c:771 | delete statement | drop_exposure | 12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:771: gz_tree_exposure_t (32+4+32, no padding) is rewritten whole by add_exposure when the place is reused, and every reader (also gz_sign_exposures, which hands out the count) stays below n_exposures. |
| 40 | signing.c:772 | delete statement | drop_exposure | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_exposure_place: a new exposure entry carries no stale save-at-resume mark |
| 41 | signing.c:778 | `<` → `<=` | evicted | 12-18,12-21,12-24 | memory-tested: killed under ASan+UBSan only | test_signing_wb test_sv_ceilings under ASan+UBSan: evicted() with 4096 exposures reads none past the table |
| 42 | signing.c:779 | `&&` → `\|\|` | evicted | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_evicted: only a settled entry of another round is evicted |
| 43 | signing.c:791 | `<` → `<=` | keep_round | 12-18 | killed | test_signing_wb test_sv_ceilings: with every kept place used, the oldest kept round is the one replaced |
| 44 | signing.c:794 | `<` → `<=` | keep_round | 12-18 | equivalent (r1: proof rewritten) | signing.c:794: kept seqs are copies of distinct round seqs (a round is kept at most once; next_seq resets only in reset_rounds, which clears kept[] too). |
| 45 | signing.c:796 | delete statement | keep_round | 12-18 | killed | test_signing_wb test_sv_ceilings: a kept round of a full round keeps its answered, acked and excused sets, tiers done and item signers |
| 46 | signing.c:803 | `<` → `<=` | keep_round | 12-18,12-21,12-24 | memory-tested: killed under ASan+UBSan only | test_signing_wb test_sv_ceilings under ASan+UBSan: keep_round of a round at every ceiling reads no entry past its array |
| 47 | signing.c:804 | `<` → `<=` | keep_round | 12-18,12-21,12-24 | memory-tested: killed under ASan+UBSan only | test_signing_wb test_sv_ceilings under ASan+UBSan: keep_round of a round at every ceiling reads no entry past its array |
| 48 | signing.c:806 | `<` → `<=` | keep_round | 12-18,12-21,12-24 | memory-tested: killed under ASan+UBSan only | test_signing_wb test_sv_ceilings under ASan+UBSan: keep_round of a round at every ceiling reads no entry past its array |
| 49 | signing.c:807 | delete statement | keep_round | 12-18 | killed | test_signing_wb test_sv_ceilings: a kept round keeps every item's tier, the last at the last tier |
| 50 | signing.c:808 | `<` → `<=` | keep_round | 12-18 | memory-tested: killed under ASan+UBSan only | test_signing_wb test_sv_ceilings under ASan+UBSan: keep_round of a round at every ceiling reads no entry past its array |
| 51 | signing.c:823 | `<` → `<=` | take_slot | 12-21 | equivalent (r1: proof rewritten) | signing.c:823: slot rounds have distinct seqs (load_round's ++next_seq, zeroed only by reset_rounds with every slot), so < and <= pick the same round. |
| 52 | signing.c:824 | delete statement | take_slot | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_take_slot: every slot running, a new round gets no slot and nothing is pushed out |
| 53 | signing.c:826 | `<` → `<=` | take_slot | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:826 is reached only on a settled() tie, and the seqs it compares are distinct (row above). |
| 54 | signing.c:836 | `==` → `!=` | take_slot | 12-21,12-24 | killed | test_signing_wb test_sv_take_slot: a host keeps an evicted round only if Complete, Done or Failed, never a running one |
| 55 | signing.c:838 | delete statement | take_slot | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_take_slot: the slot taken from an evicted round comes back cleared (Free); adopt overwrites it whole, so in the engine the memset is a defence only |
| 56 | signing.c:847 | delete statement | adopt | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:847: the copy left in pending has sg_handle 0 (port_open runs on the slot after adopt) and every reader clears pending first (load_round 1117, kept_message 2795, host_begin 2889, gz_sign_begin 3632). |
| 57 | signing.c:890 | `>` → `>=` | add_exposure | 12-21 | equivalent (r1: proof rewritten) | signing.c:890: with n_fin == GZ_SIGN_FUND_INPUTS_KEPT both arms are equal. |
| 58 | signing.c:892 | delete statement | add_exposure | 12-18,12-21,12-24 | killed (r1; was equivalent) | test_signing_wb test_sv_exposure_again_resets (wb_survivors_review.h:542): e->exposed[0].state == GZ_SIGN_ROUND_FREE |
| 59 | signing.c:893 | delete statement | add_exposure | 12-18,12-21,12-24 | killed (r1; was equivalent) | test_signing_wb test_sv_exposure_again_resets (wb_survivors_review.h:543): e->exposed[0].why == 0 && e->exposed[0].ticks == 0 |
| 60 | signing.c:901 | `<` → `<=` | exposure_meta | 12-18 | killed | test_signing_wb test_sv_slots_one_too_far: a round's lobby and time are not written to a place past the exposure count holding its identifier |
| 61 | signing.c:904 | `<` → `<=` | exposure_meta | 12-18 | equivalent (r1: proof rewritten) | signing.c:904: with since_ms == x->since_ms the assignment changes nothing. |
| 62 | signing.c:924 | `<` → `<=` | exposure_room | 12-21 | memory-tested: killed under ASan+UBSan only | test_signing_wb test_sv_loops_at_ceilings (b) under ASan+UBSan: exposure_room with 4096 entries reads none past the table |
| 63 | signing.c:934 | `<` → `<=` | unresolved | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_slots_one_too_far: the bytes past the slot array, made to read as a Complete round, are not listed unresolved |
| 64 | signing.c:939 | delete statement | unresolved | 12-18 | killed | test_signing_wb test_sv_build_inputs: each unresolved outpoint is written whole (stale bytes in the list before the call) |
| 65 | signing.c:944 | `<` → `<=` | unresolved | 12-18 | memory-tested: killed under ASan+UBSan only | test_signing_wb test_sv_loops_at_ceilings (b) under ASan+UBSan: unresolved() with 4096 entries reads none past the table |
| 66 | signing.c:958 | `<` → `<=` | nonce_deadline | 12-21 | equivalent (r1: proof rewritten) | signing.c:958: t == 1 is set to 1. |
| 67 | signing.c:960 | `>` → `>=` | nonce_deadline | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:960: t == 0xffffffff gives 0xffffffff either way. |
| 68 | signing.c:966 | delete statement | link_to | 12-18,12-21,12-24 | killed | test_sv_link_to: a link filled before holds this party's key after link_to |
| 69 | signing.c:979 | `<` → `<=` | shares_input | 12-18 | killed | test_signing_wb test_sv_keep_clock_and_inputs: H11's shared input counts only the first n inputs of the entry |
| 70 | signing.c:980 | `<` → `<=` | shares_input | 12-18 | killed | test_signing_wb test_sv_keep_clock_and_inputs: H11's shared input counts only the round's first n_fin inputs |
| 71 | signing.c:1026 | `<` → `<=` | h11_refuses | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_slots_one_too_far: the bytes past the slot array, made to read as a round of the same lobby on the same funding transaction, do not make H11 refuse (the same round in a slot does) |
| 72 | signing.c:1038 | `<` → `<=` | h11_refuses | 12-21,12-24 | killed | test_signing_wb test_sv_slots_one_too_far: the place just past the exposure count, made to read as an entry of the same lobby on the same funding transaction, does not make H11 refuse (counted, it does) |
| 73 | signing.c:1042 | `\|\|` → `&&` | h11_refuses | 12-18,12-21,12-24 | killed | test_sv_h11_dead_exposed |
| 74 | signing.c:1071 | `<` → `<=` | lobby_abandoned | 12-21 | killed | test_sv_past_items_and_slots (a): an Abandoned round of the lobby just past the slots |
| 75 | signing.c:1076 | `<` → `<=` | lobby_abandoned | 12-18,12-21,12-24 | killed | test_sv_past_items_and_slots (a): an Abandoned entry just past the count |
| 76 | signing.c:1117 | delete statement | load_round | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:1117: pending is zero at every load_round call (cleared at 847, 1790, 2817, 3158; a refusal before 2889 never writes it) but host_begin's read-back, where the fields left from 2889-2891 are the def and check_def's outputs, which load_round rewrites (the round-id check forces the same items). |
| 77 | signing.c:1156 | `==` → `!=` | load_round | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_build_inputs: the build hook gets this party's factory key at a proposal, none at a replay |
| 78 | signing.c:1156 | delete statement | load_round | 12-18 | killed | test_signing_wb test_sv_build_inputs: the build hook gets this party's factory key at a proposal |
| 79 | signing.c:1157 | delete statement | load_round | 12-18 | killed | test_signing_wb test_sv_build_inputs: the build hook gets every exposure record held |
| 80 | signing.c:1158 | delete statement | load_round | 12-18 | killed | test_signing_wb test_sv_build_inputs: the build hook gets the unresolved rounds' outpoints |
| 81 | signing.c:1159 | `&&` → `\|\|` | load_round | 12-18 | killed | test_sv_prior_close_only |
| 82 | signing.c:1163 | `<` → `<=` | load_round | 12-18 | killed | test_sv_close_prior_bounds (a) |
| 83 | signing.c:1167 | `==` → `!=` | load_round | 12-21,12-24 | killed | test_close_round test_prior_list_active: an Active attempt with partials out is handed to the builder |
| 84 | signing.c:1167 | `&&` → `\|\|` | load_round | 12-18,12-21,12-24 | killed | test_close_round test_prior_list_active: an attempt in its nonce step is not handed over |
| 85 | signing.c:1167 | remove `!` | load_round | 12-18,12-21,12-24 | killed | test_close_round test_prior_list_active: an Active attempt with partials out is handed to the builder |
| 86 | signing.c:1170 | `<` → `<=` | load_round | 12-18 | killed | test_sv_close_prior_bounds (c) |
| 87 | signing.c:1173 | `\|\|` → `&&` | load_round | 12-18 | open |  |
| 88 | signing.c:1174 | `&&` → `\|\|` | load_round | 12-18 | killed | test_sv_close_prior_bounds (b) |
| 89 | signing.c:1189 | `<` → `<=` | load_round | 12-18 | killed (r1; was equivalent) | test_signing_wb test_sv_load_counts_named_tiers (wb_survivors_review.h:329): sv_last_abort(&h, 1) == (int)gz_sign_reason(GZ_SIGN_WHY_CAPACITY, 0) |
| 90 | signing.c:1206 | `<` → `<=` | load_round | 12-18 | killed | test_sv_close_c10_slots |
| 91 | signing.c:1213 | `<` → `<=` | load_round | 12-21 | killed | test_sv_close_c10_slots: a creation entry on the close outpoint just past the count |
| 92 | signing.c:1215 | `\|\|` → `&&` | load_round | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:1215: the only extra BUSY is a close exposure, unresolved, on this outpoint, which 1173-1176 (same close && !replay && !host branch) already refused BUSY; def_from_proposal copies the same txid and vout and nothing in between changes the entries. |
| 93 | signing.c:1216 | `\|\|` → `&&` | load_round | 12-18,12-21,12-24 | killed (r1; was equivalent) | test_close_round test_sv_close_c10_outpoint_whole (test_close_round.c:1045): last_abort(&h, 1) != 6 && e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 1 |
| 94 | signing.c:1238 | `<` → `<=` | load_round | 12-18 | killed | test_sv_c7_nonce_step_rounds (b) |
| 95 | signing.c:1240 | `\|\|` → `&&` | load_round | 12-18 | killed | test_sv_c7_nonce_step_rounds (a) |
| 96 | signing.c:1244 | remove `!` | load_round | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_supersede_other_tree: a newer attempt with another tree supersedes a nonce-step round |
| 97 | signing.c:1274 | `return 0;` → `return 1;` | make_nonce | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_nonce_needs_keys: no nonce without this party's keys |
| 98 | signing.c:1313 | delete statement | make_nonce | 12-21 | killed (r1; was equivalent) | test_signing_ctime (signing_ctime, valgrind memcheck on the Debug build): with the mark deleted, the branch on nonce_gen's result is reported as depending on secret data (it is the ctime job, which the mutation tool does not run) |
| 99 | signing.c:1318 | `return 0;` → `return 1;` | make_nonce | 12-18,12-21,12-24 | unreachable | keypair_sec, musig_nonce_gen and pubnonce_serialize fail only on arguments the engine never passes (a keypair take_keys checked with keypair_pub, the round's keyagg cache, a fresh pubnonce); keep: the checklist requires checking the library's results |
| 100 | signing.c:1340 | `return 0;` → `return 1;` | make_session | 12-18,12-21,12-24 | unreachable | musig_nonce_agg and musig_nonce_process fail only on illegal arguments (every nonce parsed above, the round's keyagg cache); keep: the library's results are checked by rule |
| 101 | signing.c:1397 | `<` → `<=` | held_digest | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:1397: held_digest gets member_complete's r->me or host_message's j, both >= 1; signers[0] == 0 and signers rise (check_def 497), so position 0 is never theirs. |
| 102 | signing.c:1425 | `<` → `<=` | build_abort | 12-18,12-21,12-24 | killed | test_sv_past_items_and_slots (b): the per-item abort list with the buffer ending where it ends (a write past the buffer; dies in Release too) |
| 103 | signing.c:1426 | `>=` → `>` | build_abort | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:1426 runs for tier >= 0 only from member paths (1707 member_fail, 1736 member_answer_known), where me >= 1 is never at position 0; the host passes tier -1 or r NULL. |
| 104 | signing.c:1437 | `<` → `<=` | build_all_nonces | 12-18 | killed | test_signing_wb test_sv_loops_at_ceilings (a): round_all_nonces of a 512-item round, the bytes past the item array looking like an item of the tier: the same bytes as for item 0 alone |
| 105 | signing.c:1443 | `<` → `<=` | build_all_nonces | 12-18 | memory-tested: killed under ASan+UBSan only | test_signing_wb test_sv_loops_at_ceilings (a) under ASan: the entry for the look-alike item past the array is written past the exactly sized message (heap-buffer-overflow) |
| 106 | signing.c:1445 | `<` → `<=` | build_all_nonces | 12-18,12-21 | equivalent (r1: proof rewritten) | signing.c:1445: build_all_nonces runs only from host_distribute, whose callers loop j from 1 (2577, 3018-3020): position 0 is never a member's. |
| 107 | signing.c:1463 | `return 0;` → `return 1;` | build_result | 12-18 | equivalent (r1: proof rewritten) | signing.c:1463: its callers pass a tier with j's items (2350 and 2481 test count_items, 3025 uses last_tier_of), so n > 0, and 68 n <= 68 x 32 always fits the scratch: the return is never reached. |
| 108 | signing.c:1535 | `&&` → `\|\|` | hold_keys | 12-18,12-21,12-24 | killed (r1; was equivalent) | test_signing_wb test_sv_hold_keys_held (wb_survivors_review.h:385): hold_keys(e0, r, 0, &took) == 1 && took == 1 && sv_key_calls == 4 && e0->keys_held == KEYS_CONTRIBUTION |
| 109 | signing.c:1535 | `\|\|` → `&&` | hold_keys | 12-18,12-21,12-24 | killed (r1; was equivalent) | test_signing_wb test_sv_hold_keys_held (wb_survivors_review.h:377): hold_keys(e0, r, 1, &took) == 1 && took == 0 |
| 110 | signing.c:1535 | remove `!` | hold_keys | 12-18 | killed (r1; was equivalent) | test_signing_wb test_sv_hold_keys_held (wb_survivors_review.h:380): hold_keys(e0, r, 0, &took) == 1 && took == 0 && sv_key_calls == 2 && e0->keys_held == KEYS_CONTRIBUTION |
| 111 | signing.c:1561 | `<` → `<=` | skip_empty_tiers | 12-18 | equivalent (r1: proof rewritten) | signing.c:1561: skip_empty_tiers' only caller (member_begin_tier) passes t < n_tiers (1820, and 2091 and 3408 guarded) and the loop returns at t + 1 == n_tiers, so the condition never runs at t == n_tiers. |
| 112 | signing.c:1562 | delete statement | skip_empty_tiers | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_skip_empty_tiers: an empty tier is marked done |
| 113 | signing.c:1563 | `==` → `!=` | skip_empty_tiers | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_skip_empty_tiers: skips exactly the tiers with none of the member's items |
| 114 | signing.c:1563 | `+ 1` → `- 1` | skip_empty_tiers | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_skip_empty_tiers: from tier 1 lands on tier 2 |
| 115 | signing.c:1564 | delete statement | skip_empty_tiers | 12-18,12-21 | killed | test_signing_wb test_sv_skip_empty_tiers: the search moves past an empty tier |
| 116 | signing.c:1586 | delete statement | started_record | 12-18 | equivalent (r1: proof rewritten) | signing.c:1586 is (void)e;: no effect. |
| 117 | signing.c:1618 | delete statement | member_begin_tier | 12-18 | killed | test_signing_wb test_sv_begin_tier: em.st == GZ_OK && r->tier == 1 && r->tier_state[0] == GZ_SIGN_TIER_DONE |
| 118 | signing.c:1634 | `<` → `<=` | member_begin_tier | 12-18,12-21 | killed | test_sv_past_items_and_slots (c): an own item just past the items gets no nonce |
| 119 | signing.c:1636 | `<` → `<=` | member_begin_tier | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:1636: member_begin_tier runs on member paths only (1820, 2091, 3408 under !host), me >= 1, so s is never 0. |
| 120 | signing.c:1637 | delete statement | member_begin_tier | 12-21 | killed | test_signing_wb test_sv_begin_tier: em.st == GZ_ERR_ARGUMENT && r->state == GZ_SIGN_ROUND_ACTIVE |
| 121 | signing.c:1647 | delete statement | member_begin_tier | 12-18 | equivalent (r1: proof rewritten) | signing.c:1647: took is 1 only via 2091 (member_result), after which control returns through member_message to gz_sign_handle's arm_timer and drop_keys (3613), or via resume 3408, where an action or an error always follows and the loop ends in drop_keys (3420) or fail_engine; at 1820 keys are held since 1782 (took 0). |
| 122 | signing.c:1706 | delete statement | member_fail | 12-18 | equivalent (r1: proof rewritten) | signing.c:1706: in a member no_key is 0 here: cleared at every entry (3384, 3594), and every failed signing goes through emit_send (which clears it), 2193 (clears) or an error. |
| 123 | signing.c:1718 | delete statement | send_abort_for | 12-18 | equivalent (r1: proof rewritten) | signing.c:1718: send_abort_for runs only from member_propose, where nothing signs before it and no_key was cleared at the call's start. |
| 124 | signing.c:1735 | delete statement | member_answer_known | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:1735: member_answer_known's only caller is member_propose's known-round branch (1768), right after 3594 cleared no_key; nothing on the way signs. |
| 125 | signing.c:1764 | `\|\|` → `&&` | member_propose | 12-21,12-24 | killed | test_signing_wb test_sv_evidence_same_len: other proposal bytes of the same length under the host's signature are evidence (S6) |
| 126 | signing.c:1765 | remove `!` | member_propose | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_evidence_once: other proposal bytes under the host's signature are counted as evidence |
| 127 | signing.c:1766 | delete statement | member_propose | 12-18,12-21 | killed | test_signing_wb test_sv_evidence_once: the evidence is counted once |
| 128 | signing.c:1790 | delete statement | member_propose | 12-21 | equivalent (r1: proof rewritten) | signing.c:1790: after a refused load_round pending holds only public fields, sg_handle 0; every later reader clears it first (1117, 2795, 2889). |
| 129 | signing.c:1796 | delete statement | member_propose | 12-18,12-21 | equivalent (r1: proof rewritten) | signing.c:1796: member_propose then returns to gz_sign_handle, which runs only arm_timer before drop_keys (3613); the abort was signed before 1796. |
| 130 | signing.c:1817 | `<` → `<=` | member_propose | 12-18 | memory-tested: killed under ASan+UBSan only | test_signing_wb under ASan+UBSan, any round the white-box suite runs: rounds[8] is past the slot array |
| 131 | signing.c:1821 | delete statement | member_propose | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:1821: member_propose's only caller is member_message under gz_sign_handle, whose next steps are arm_timer (no keys) and drop_keys (3613). |
| 132 | signing.c:1842 | `return 0;` → `return 1;` | exposure_record | 12-18 | killed (r1; was equivalent) | test_signing_wb test_sv_release_and_exposure (wb_survivors.h:1714): em.st == GZ_ERR_ARGUMENT && list.count == 0 && e->n_exposures == n0 |
| 133 | signing.c:1848 | `<` → `<=` | exposure_record | 12-18 | memory-tested: killed under ASan+UBSan only | test_signing_wb under ASan+UBSan, any exposure record saved: the time is written into its 8 bytes only (UBSan: shift by -8) |
| 134 | signing.c:1866 | delete statement | save_exposure | 12-21 | killed | test_sv_release_and_exposure (an own item unreadable: no record, no entry) |
| 135 | signing.c:1884 | `>=` → `>` | member_all_nonces | 12-18 | memory-tested: killed under ASan+UBSan only | test_signing_wb test_sv_loops_at_ceilings (c) under ASan+UBSan: round_all_nonces for the tier past the last of a 4-tier round reads nothing |
| 136 | signing.c:1906 | `>=` → `>` | member_all_nonces | 12-18 | killed | test_sv_all_nonces_index_past (look-alike item past the count, nonces signed for its index) |
| 137 | signing.c:1909 | `<` → `<=` | member_all_nonces | 12-18 | equivalent (r1: proof rewritten) | signing.c:1909: member_all_nonces runs on members only; me >= 1 with signers[0] == 0 and rising, so pos_of is >= 1 or -1, never 0. |
| 138 | signing.c:1940 | `<` → `<=` | member_all_nonces | 12-18 | memory-tested: killed under ASan+UBSan only | test_signing_wb test_sv_loops_at_ceilings (b) under ASan+UBSan: the C7 check before the partials with all 4096 exposure places used reads none past the table |
| 139 | signing.c:1971 | `&&` → `\|\|` | member_all_nonces | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_reserve_design2_only: a round that is not design 2 signs and completes whatever the reserve hook says |
| 140 | signing.c:1984 | `<` → `<=` | member_all_nonces | 12-18 | equivalent (r1: proof rewritten) | signing.c:1984: a member path; pos_of is >= 1 or -1 (me >= 1, signers[0] == 0, rising), so < 0 and <= 0 agree. |
| 141 | signing.c:1992 | delete statement | member_all_nonces | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:1992: no_key is 0 here: a member clears it at every entry (3384, 3594) and nothing between member_message and 1992 signs; a failing msg_end_signed sets it itself and leads to NO_SPACE. |
| 142 | signing.c:1994 | delete statement | member_all_nonces | 12-18 | equivalent (r1: proof rewritten) | signing.c:1994: the keys stay held until gz_sign_handle's drop (3613); in between run only save_exposure, the gate diagnostic, send_host_r and arm_timer: no signature, no key-hook call. |
| 143 | signing.c:2012 | `>=` → `>` | check_result | 12-18,12-21 | equivalent (r1: proof rewritten) | signing.c:2012: with m->tier == n_tiers no item is in that tier (check_def 494), count_items is 0 and record 6 holds 1..256 entries (m->n >= 1): returns 0 either way, nothing read by tier first. |
| 144 | signing.c:2015 | `>=` → `>` | check_result | 12-18,12-21 | killed | test_sv_result_index_past: a host-signed result naming index n_items for an own item's final signature |
| 145 | signing.c:2015 | `<` → `<=` | check_result | 12-18 | equivalent (r1: proof rewritten) | signing.c:2015: check_result runs on members only (2066; replay 3223 under !host), so pos_of is never 0. |
| 146 | signing.c:2040 | `>=` → `>` | save_signed | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:2040: a host short-circuits on e->cfg.host; a member's me >= 1 is never at position 0. |
| 147 | signing.c:2056 | `<` → `<=` | member_result | 12-18,12-21,12-24 | memory-tested: killed under ASan+UBSan only (r1; was equivalent) | test_signing_wb test_sv_member_result_tier_past, under ASan+UBSan: index 4 out of bounds for type 'uint8_t [4]' |
| 148 | signing.c:2056 | `>` → `>=` | member_result | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:2056 (r->tier >= t): r->tier == t would need tier_state[t] DONE and NONCES at once in the same condition. |
| 149 | signing.c:2057 | `&&` → `\|\|` | member_result | 12-18 | killed | test_signing_wb test_sv_ack_checks (c): a result for the tier a member is collecting nonces in makes no nonce resend |
| 150 | signing.c:2066 | `>` → `>=` | member_result | 12-18 | killed | test_signing_wb test_sv_result_size: a host-signed result of exactly GZ_SIGN_MAX_LIST68_MSG bytes is taken |
| 151 | signing.c:2110 | delete statement | member_refuse_ack | 12-18,12-21 | killed | test_signing_wb test_sv_tick_cancel_refuse: h.builder.m_n_outcomes[1] == m0 + 1 && h.builder.m_outcomes[1][m0] == GZ_SIGN_OUTCOME_RETRY |
| 152 | signing.c:2141 | `>` → `>=` | member_complete | 12-18,12-21 | killed | test_signing_wb test_sv_complete_gate: a host-signed round_complete of exactly GZ_SIGN_MAX_SMALL_MSG bytes is acked |
| 153 | signing.c:2141 | `\|\|` → `&&` | member_complete | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_complete_gate: a round Unfinished after its last result does not ack a later round_complete |
| 154 | signing.c:2179 | `&&` → `\|\|` | member_complete | 12-21 | equivalent (r1: proof rewritten) | signing.c:2179: port_open returns 1 exactly when it set sg_handle != 0 (or one was set), so both operands agree and && and \|\| give the same value with the same single port_open call. |
| 155 | signing.c:2187 | delete statement | member_complete | 12-18 | killed | test_signing_wb test_sv_ack_checks (a): keys that change under the scope before the ack is signed give no ack (the ack's expected key) |
| 156 | signing.c:2190 | delete statement | member_complete | 12-18,12-21 | equivalent (r1: proof rewritten) | signing.c:2190: only a member reaches it, and a member's no_key is 0 here (every earlier failure in the call was consumed by its zero-length send); a failure at 2191 is cleared at 2193. |
| 157 | signing.c:2198 | `<` → `<=` | member_complete | 12-18,12-21 | killed | test_signing_wb test_sv_ack_checks (b): a depth of GZ_TREE_MAX_DEPTH is saved as no depth (fails closed) |
| 158 | signing.c:2278 | `\|\|` → `&&` | member_message | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:2278: every decoder but FUNDED requires record 2 (round_id set) and gz_rmsg_funded_decode never sets it: !round_id <=> kind == FUNDED, so \|\| and && agree. |
| 159 | signing.c:2298 | `<=` → `<` | member_message | 12-18,12-21 | killed | test_signing_wb test_sv_gave_up_size: a host abort of exactly GZ_SIGN_MAX_SMALL_MSG bytes to a Complete member is taken |
| 160 | signing.c:2300 | delete statement | member_message | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:2300: the deleted break falls into default: break;, which does nothing. |
| 161 | signing.c:2316 | delete statement | host_begin_tier | 12-18 | equivalent (r1: proof rewritten) | signing.c:2316: host_begin_tier's callers hold KEYS_BOTH already (host_begin's take at 2875, host_combine_held under hold_keys), so hold_keys gives took 0 and put_keys(e, 0) does nothing. |
| 162 | signing.c:2327 | `<` → `<=` | members_missing | 12-18 | killed | test_signing_wb test_sv_blame_and_missing: gz_pset_empty(&miss) |
| 163 | signing.c:2331 | `<` → `<=` | members_missing | 12-18,12-21 | killed | test_sv_walks_past_count: members_missing with a member named just past an item's signers |
| 164 | signing.c:2348 | `<` → `<=` | host_send_results | 12-18,12-21,12-24 | memory-tested: killed under ASan+UBSan only (r1; was equivalent) | test_signing_wb test_sv_kept_at_ceilings, under ASan+UBSan: index 4 out of bounds for type 'uint8_t [4]' |
| 165 | signing.c:2376 | `<` → `<=` | may_have_released | 12-18 | killed | test_sv_release_and_exposure (a signed state past the last tier) |
| 166 | signing.c:2386 | delete statement | host_aborts | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:2386: a stale no_key = 1 can reach a host (a begin refused at 2900), but a host reads no_key only in emit_send on a zero-length message, and each such message comes from a fresh signing failure that sets it. |
| 167 | signing.c:2443 | `\|\|` → `&&` | host_combine_held | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:2443: at host_combine every member's slot of the tier is full (none_missing) and the host's own (s = 0) is filled only by sign_item, once a tier: slots_full(i) holds exactly when sign_item succeeds. |
| 168 | signing.c:2461 | delete statement | host_combine_held | 12-21 | equivalent (r1: proof rewritten) | signing.c:2461: host_combine_held runs only under host_combine's successful hold_keys (KEYS_BOTH), so msg_end_signed's sign_env has own == 0 and never reads the purpose (403 is its only reader). |
| 169 | signing.c:2512 | delete statement | host_combine | 12-18,12-21,12-24 | killed (r1; was equivalent) | test_signing_wb test_sv_combine_drops_keys (wb_survivors_review.h:416): sv_work_clear(e0) |
| 170 | signing.c:2520 | `<` → `<=` | exact_items | 12-18,12-21,12-24 | killed | test_sv_walks_past_count: exact_items with an item of j just past the items |
| 171 | signing.c:2521 | `<` → `<=` | exact_items | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:2521: exact_items gets host_message's j >= 1 only (2549, 2589). |
| 172 | signing.c:2533 | `<` → `<=` | early_nonces | 12-18 | killed | test_signing_wb test_sv_early_nonces: a tier past the last is never early (its nonces are ignored, nothing fails) |
| 173 | signing.c:2572 | `return 0;` → `return 1;` | host_nonces_complete | 12-18,12-21 | dead-code | host_nonces_complete's result is read by no one (both callers, 2490 and 2567, cast it to void); a follow-up can make it void |
| 174 | signing.c:2577 | `<` → `<=` | host_nonces_complete | 12-18 | equivalent (r1: proof rewritten) | signing.c:2577: the extra q = n_participants (<= 65) is never a signer (check_def), count_items reads no array by q, so host_distribute returns at once. |
| 175 | signing.c:2578 | `return 1;` → `return 0;` | host_nonces_complete | 12-18 | dead-code | as 2572: the result is never read |
| 176 | signing.c:2643 | `<` → `<=` | holds_nonces_of | 12-18,12-21,12-24 | killed | test_sv_walks_past_count: holds_nonces_of with an item of j without a nonce just past the items |
| 177 | signing.c:2645 | `<` → `<=` | holds_nonces_of | 12-18 | equivalent (r1: proof rewritten) | signing.c:2645: holds_nonces_of runs only from abort_blame (2676), from host_message after its j == 0 return: s is never 0. |
| 178 | signing.c:2660 | `\|\|` → `&&` | excused_before | 12-18 | killed | test_signing_wb test_sv_excused_before: the round's own excusal is not one before |
| 179 | signing.c:2661 | `<` → `<=` | excused_before | 12-18 | killed | test_sv_walks_past_count: excused_before with the key excused just past a held round's participants |
| 180 | signing.c:2662 | `&&` → `\|\|` | excused_before | 12-18,12-21 | killed | test_signing_wb test_sv_excused_before: another participant excused in a round of the scope does not count |
| 181 | signing.c:2666 | `\|\|` → `&&` | excused_before | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_excused_before: a kept entry of another scope does not count |
| 182 | signing.c:2666 | remove `!` | excused_before | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_excused_before: a kept entry of the scope with the key excused counts |
| 183 | signing.c:2667 | `<` → `<=` | excused_before | 12-18,12-21 | killed | test_sv_walks_past_count: excused_before with the key excused just past a kept round's keys |
| 184 | signing.c:2668 | `&&` → `\|\|` | excused_before | 12-18 | killed | test_signing_wb test_sv_excused_before: another participant excused in a kept entry of the scope does not count |
| 185 | signing.c:2683 | `<` → `<=` | abort_blame | 12-18 | killed | test_signing_wb test_sv_blame_and_missing: gz_pset_has(&b, 1) |
| 186 | signing.c:2691 | `&&` → `\|\|` | abort_blame | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_blame_and_missing: gz_pset_has(&b, 1) |
| 187 | signing.c:2728 | `\|\|` → `&&` | host_message | 12-18 | killed | test_signing_wb test_sv_kept_answers: em.st == GZ_OK && list.count == 0 |
| 188 | signing.c:2733 | `&&` → `\|\|` | host_message | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_kept_answers: em.st == GZ_OK && list.count == 0 |
| 189 | signing.c:2737 | `<` → `<=` | host_message | 12-18,12-21 | killed | test_sv_walks_past_count: a status from a party whose key lies just past the participants is unanswered (control: member 3 is answered) |
| 190 | signing.c:2773 | `&&` → `\|\|` | host_message | 12-18 | killed | test_signing_wb test_sv_host_abort_signed: hr->state == GZ_SIGN_ROUND_ACTIVE |
| 191 | signing.c:2790 | `<` → `<=` | kept_message | 12-18,12-21 | killed | test_sv_walks_past_count: kept_message does not answer a link whose key lies just past the kept round's keys |
| 192 | signing.c:2795 | delete statement | kept_message | 12-18 | equivalent (r1: proof rewritten) | signing.c:2795: pending is zero whenever kept_message starts (after adopt, 1790, 2817, 3158, 3632), so the clear is a no-op. |
| 193 | signing.c:2799 | `<` → `<=` | kept_message | 12-18,12-21,12-24 | memory-tested: killed under ASan+UBSan only (r1; was equivalent) | test_signing_wb test_sv_kept_at_ceilings, under ASan+UBSan: index 65 out of bounds for type 'gz_tree_participant_t [65]' |
| 194 | signing.c:2800 | `<` → `<=` | kept_message | 12-18,12-21,12-24 | memory-tested: killed under ASan+UBSan only (r1; was open) | test_signing_wb test_sv_kept_at_ceilings, under ASan+UBSan: index 512 out of bounds for type 'uint8_t [512]' |
| 195 | signing.c:2802 | delete statement | kept_message | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_kept_answers: em.st == GZ_OK && list.count == 4 |
| 196 | signing.c:2803 | `<` → `<=` | kept_message | 12-18,12-21,12-24 | open | proposed for the owner (see the PR body) |
| 197 | signing.c:2807 | `<` → `<=` | kept_message | 12-18 | memory-tested: killed under ASan+UBSan only | test_signing_wb test_sv_kept_answers under the Debug ASan+UBSan build: index 4 out of bounds for type uint8_t [4] in kept_message (a tier bit past the count; tier_state[4] is the round id's first byte, which the Release build does not show) |
| 198 | signing.c:2813 | delete statement | kept_message | 12-18 | equivalent (r1: proof rewritten) | signing.c:2813: kept_message runs from host_message right after gz_sign_handle cleared no_key (3594), nothing signed between. |
| 199 | signing.c:2815 | delete statement | kept_message | 12-18 | killed | test_signing_wb test_sv_walks_past_count: the kept_message control (one kept message listed, em.st GZ_OK) |
| 200 | signing.c:2817 | delete statement | kept_message | 12-18,12-21,12-24 | killed (r1; was equivalent) | test_signing_wb test_sv_kept_at_ceilings (wb_survivors_review.h:227): all_zero(&e0->pending, sizeof e0->pending) |
| 201 | signing.c:2834 | `\|\|` → `&&` | host_begin | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_host_abort_signed: hr->state == GZ_SIGN_ROUND_FAILED && !h.p[0].e->failed |
| 202 | signing.c:2848 | delete statement | host_begin | 12-18 | killed | test_signing_wb test_sv_begin_refusals: e0->counters[GZ_SIGN_COUNT_IGNORED] == ign + 1 |
| 203 | signing.c:2852 | `\|\|` → `&&` | host_begin | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_begin_refusals: e0->attempt_counter == ac0 |
| 204 | signing.c:2854 | `<` → `<=` | host_begin | 12-18,12-21 | killed | test_signing_wb test_sv_nonces_due_one_tick: nonces due in exactly one tick begin |
| 205 | signing.c:2877 | delete statement | host_begin | 12-18,12-21 | killed (r1; was equivalent) | test_signing_wb test_sv_host_build_inputs (wb_survivors_review.h:120): sv_hin.clean == sv_hin.calls |
| 206 | signing.c:2885 | delete statement | host_begin | 12-18 | memory-tested: killed under clang MSan only (r1; was equivalent) | test_signing_wb test_sv_host_build_inputs (wb_survivors_review.h:120) under clang MSan (mutation build): the build hook's inputs are read uninitialised; in a Release build the same check fails only if the stack bytes are not zero |
| 207 | signing.c:2889 | delete statement | host_begin | 12-18,12-21 | equivalent (r1: proof rewritten) | signing.c:2889: pending is zero at every host_begin (rows 3632, 2909); 2890 and check_def write the fields they read, and load_round clears r again before anything else reads it. |
| 208 | signing.c:2909 | delete statement | host_begin | 12-18,12-21,12-24 | killed (r1; was equivalent) | test_signing_wb test_sv_host_begin_readback_refused (wb_survivors_review.h:438): gz_sign_latest(e0) == NULL && all_zero(&e0->pending, sizeof e0->pending) |
| 209 | signing.c:2910 | delete statement | host_begin | 12-18,12-21,12-24 | killed (r1; was equivalent) | test_signing_wb test_sv_host_begin_readback_refused (wb_survivors_review.h:437): sv_work_clear(e0) |
| 210 | signing.c:2936 | `<` → `<=` | report_of | 12-18,12-21,12-24 | killed | test_sv_walks_past_count: a Retry outcome blames none named just past the participants |
| 211 | signing.c:2938 | delete statement | report_of | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:2938: report_of assigns all eight fields of gz_sign_outcome_t (signing_outcome.h 33-44) before the hook; only padding bytes differ. |
| 212 | signing.c:2971 | `return 0;` → `return 1;` | host_tick_due | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_tick_round_robin: e->rounds[0].state == GZ_SIGN_ROUND_FAILED |
| 213 | signing.c:2976 | `return 1;` → `return 0;` | host_tick_due | 12-18 | killed | test_signing_wb test_sv_tick_round_robin: e->rounds[1].state == GZ_SIGN_ROUND_ACTIVE |
| 214 | signing.c:3024 | delete statement | host_tick_resend | 12-21 | equivalent (r1: proof rewritten) | signing.c:3024: earlier work in the same tick leaves no_key 0 (host_combine's sends clear it; host_fail_as ends with host_aborts, which clears before each build at 2386; host_send_results clears per build); the tick starts after 3594. |
| 215 | signing.c:3059 | `<` → `<=` | reset_rounds | 12-21 | killed | test_sv_walks_past_count: gz_sign_load_begin closes no signer round for the bytes just past the slots |
| 216 | signing.c:3062 | delete statement | reset_rounds | 12-18 | killed | test_signing_wb test_sv_load_begin_resets: a load that begins forgets the life before (pending, known and filter, kept, sequence, attempts, saved proposal, resume point, keys) |
| 217 | signing.c:3063 | delete statement | reset_rounds | 12-18 | killed | test_signing_wb test_sv_load_begin_resets: a load that begins forgets the life before (pending, known and filter, kept, sequence, attempts, saved proposal, resume point, keys) |
| 218 | signing.c:3064 | delete statement | reset_rounds | 12-18 | killed | test_signing_wb test_sv_load_begin_resets: a load that begins forgets the life before (pending, known and filter, kept, sequence, attempts, saved proposal, resume point, keys) |
| 219 | signing.c:3070 | delete statement | reset_rounds | 12-21 | killed | test_signing_wb test_sv_load_begin_resets: a load that begins forgets the life before (pending, known and filter, kept, sequence, attempts, saved proposal, resume point, keys) |
| 220 | signing.c:3071 | delete statement | reset_rounds | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_load_begin_resets: a load that begins forgets the life before (pending, known and filter, kept, sequence, attempts, saved proposal, resume point, keys) |
| 221 | signing.c:3072 | delete statement | reset_rounds | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_load_begin_resets: a load that begins forgets the life before (pending, known and filter, kept, sequence, attempts, saved proposal, resume point, keys) |
| 222 | signing.c:3073 | delete statement | reset_rounds | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_load_begin_resets: a load that begins forgets the life before (pending, known and filter, kept, sequence, attempts, saved proposal, resume point, keys) |
| 223 | signing.c:3074 | delete statement | reset_rounds | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_load_begin_resets: a load that begins forgets the life before (pending, known and filter, kept, sequence, attempts, saved proposal, resume point, keys) |
| 224 | signing.c:3075 | delete statement | reset_rounds | 12-18,12-21 | killed | test_signing_wb test_sv_load_begin_resets: a load that begins forgets the life before (pending, known and filter, kept, sequence, attempts, saved proposal, resume point, keys) |
| 225 | signing.c:3076 | delete statement | reset_rounds | 12-18 | killed | test_signing_wb test_sv_load_begin_resets: a load that begins forgets the life before (pending, known and filter, kept, sequence, attempts, saved proposal, resume point, keys) |
| 226 | signing.c:3086 | delete statement | fail_engine | 12-18 | killed (r1; was equivalent) | test_signing_wb test_sv_resume_checks (wb_survivors.h:2644): sv_work_clear(e) |
| 227 | signing.c:3124 | `\|\|` → `&&` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 1, mp, sv_rb[0], n, h.p[1].n_recs) != GZ_OK |
| 228 | signing.c:3124 | `return 0;` → `return 1;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: sv_restart_edit(&h, 1, mp, h.p[1].recs[mp].b, h.p[1].recs[mp].len - 1, (size_t)mp + 1) != GZ_OK |
| 229 | signing.c:3145 | delete statement | replay | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_load_drops_keys: no key is left after a load call that refuses an earlier epoch's round |
| 230 | signing.c:3154 | `return 0;` → `return 1;` | replay | 12-18,12-21 | killed (r1; was equivalent) | test_signing_wb test_sv_replay_other_started_same_batch (wb_survivors_review.h:34): sv_restart_with(&h, 1, l, k) == GZ_ERR_CORRUPT |
| 231 | signing.c:3156 | delete statement | replay | 12-18 | killed | test_signing_wb test_sv_load_drops_keys: no key is left after a load call that takes a saved round up |
| 232 | signing.c:3157 | `\|\|` → `&&` | replay | 12-18 | killed (r1; was equivalent) | test_signing_wb test_sv_replay_zero_id (wb_survivors_review.h:488): sv_restart_with(&h, 1, l, (size_t)ms0 + 1) == GZ_ERR_CORRUPT |
| 233 | signing.c:3171 | `&&` → `\|\|` | replay | 12-18,12-21,12-24 | memory-tested: killed under ASan+UBSan only | test_signing_wb under the Debug ASan+UBSan build: index 9 out of bounds for type 'gz_sign_round_t [8]' in replay (GZ_SIGN_MAX_ROUNDS=8 build) |
| 234 | signing.c:3176 | `>=` → `>` | replay | 12-18 | equivalent (r1: proof rewritten) | signing.c:3176: only t == n_tiers differs; count_items(r, me, n_tiers) is 0 (check_def keeps tiers below n_tiers) while T_STARTED's list has >= 1 entry, so 3178 returns 0 with nothing written between. |
| 235 | signing.c:3176 | `\|\|` → `&&` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 1, ms0, sv_rb[0], n, h.p[1].n_recs) != GZ_OK |
| 236 | signing.c:3176 | `return 0;` → `return 1;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 1, ms0, sv_rb[0], n, h.p[1].n_recs) != GZ_OK |
| 237 | signing.c:3187 | `>` → `>=` | replay | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:3187: k >= 0 ? k : 0 differs from k > 0 only at k == 0, where both give 0. |
| 238 | signing.c:3194 | `>` → `>=` | replay | 12-18 | equivalent (r1: proof rewritten) | signing.c:3194: at at == keep_now the assignment stores the value already held. |
| 239 | signing.c:3201 | `&&` → `\|\|` | replay | 12-18 | killed | test_signing_wb test_sv_replay_exposure_full: st == GZ_OK && h.p[1].e->exposures_lost && h.p[1].e->n_exposures == GZ_SIGN_MAX_EXPOSURES |
| 240 | signing.c:3214 | `return 0;` → `return 1;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: sv_restart_edit(&h, 1, msg0, h.p[1].recs[msg0].b, h.p[1].recs[msg0].len - 1, (size_t)msg0 + 1) != GZ_OK |
| 241 | signing.c:3218 | `\|\|` → `&&` | replay | 12-21 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 0, hsg0, sv_rb[0], n, (size_t)hsg0 + 1) != GZ_OK |
| 242 | signing.c:3218 | `return 0;` → `return 1;` | replay | 12-21,12-24 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 0, hsg0, sv_rb[0], n, (size_t)hsg0 + 1) != GZ_OK |
| 243 | signing.c:3219 | `>=` → `>` | replay | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:3219: a host short-circuits; a member's r->me (check_def in load_round) is >= 1. |
| 244 | signing.c:3220 | `return 0;` → `return 1;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 0, hsg0, sv_rb[0], n, (size_t)hsg0 + 1) != GZ_OK |
| 245 | signing.c:3222 | `>` → `>=` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 1, msg0, sv_rb[0], n, h.p[1].n_recs) == GZ_OK |
| 246 | signing.c:3224 | delete statement | replay | 12-21,12-24 | killed | test_signing_wb test_sv_replay_round_records: memcmp(h_find(&h, 1, id)->result_msg[0], res, rl) == 0) |
| 247 | signing.c:3230 | `>=` → `>` | replay | 12-18,12-21 | memory-tested: killed under ASan+UBSan only (r1; was equivalent) | test_signing_wb test_sv_replay_signed_index_past, under ASan+UBSan: index 512 out of bounds for type 'gz_sign_item_t [512]' |
| 248 | signing.c:3230 | `\|\|` → `&&` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 0, hsg0, sv_rb[0], n, (size_t)hsg0 + 1) != GZ_OK |
| 249 | signing.c:3230 | `return 0;` → `return 1;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 0, hsg0, sv_rb[0], n, (size_t)hsg0 + 1) != GZ_OK |
| 250 | signing.c:3232 | `return 0;` → `return 1;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 0, hsg0, sv_rb[0], n, (size_t)hsg0 + 1) != GZ_OK |
| 251 | signing.c:3240 | `&&` → `\|\|` | replay | 12-18,12-21,12-24 | killed (r1; was equivalent) | test_signing_wb test_sv_replay_signed_after_complete (wb_survivors_review.h:521): h_find(&h, 1, id) && h_find(&h, 1, id)->state == GZ_SIGN_ROUND_COMPLETE |
| 252 | signing.c:3251 | `return 0;` → `return 1;` | replay | 12-21 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 1, mc, sv_rb[0], n, h.p[1].n_recs) != GZ_OK |
| 253 | signing.c:3255 | delete statement | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: evicted(h.p[1].e, id) && evicted(h.p[1].e, id)->has_ack_depth == 1 |
| 254 | signing.c:3256 | delete statement | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: evicted(h.p[1].e, id) && evicted(h.p[1].e, id)->ack_depth == 2 |
| 255 | signing.c:3260 | `\|\|` → `&&` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 0, hc, sv_rb[0], n, h.p[0].n_recs) != GZ_OK |
| 256 | signing.c:3260 | `return 0;` → `return 1;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 0, hc, sv_rb[0], n, h.p[0].n_recs) != GZ_OK |
| 257 | signing.c:3265 | `return 0;` → `return 1;` | replay | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 1, mc, sv_rb[0], n, (size_t)mc + 1) != GZ_OK |
| 258 | signing.c:3294 | `return 0;` → `return 1;` | replay | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_replay_ended: sv_restart_edit(&h, 1, me, h.p[1].recs[me].b, h.p[1].recs[me].len - 1, (size_t)me + 1) != GZ_OK |
| 259 | signing.c:3309 | `\|\|` → `&&` | replay | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_replay_ended: n && sv_restart_edit(&h, 0, he, sv_rb[0], n, (size_t)he + 1) != GZ_OK |
| 260 | signing.c:3317 | `>` → `>=` | replay | 12-18 | killed | test_signing_wb test_sv_replay_ended: n && sv_restart_edit(&h, 1, me, sv_rb[0], n, h.p[1].n_recs) == GZ_OK |
| 261 | signing.c:3317 | `\|\|` → `&&` | replay | 12-18 | killed | test_signing_wb test_sv_replay_ended: n && sv_restart_edit(&h, 1, me, sv_rb[0], n, (size_t)me + 1) != GZ_OK |
| 262 | signing.c:3325 | `return 0;` → `return 1;` | replay | 12-18,12-21 | killed | test_signing_wb test_sv_replay_ended: n && sv_restart_edit(&h, 1, me, sv_rb[0], n, (size_t)me + 1) != GZ_OK |
| 263 | signing.c:3332 | `!=` → `==` | replay | 12-18 | killed | test_signing_wb test_sv_replay_archived: h_restart(&h, 1) == GZ_OK && gz_sign_archived(h.p[1].e, id) == 1 |
| 264 | signing.c:3332 | `\|\|` → `&&` | replay | 12-18 | killed | test_signing_wb test_sv_replay_archived: sv_restart_with(&h, 0, l, h.p[0].n_recs + 1) != GZ_OK |
| 265 | signing.c:3332 | `return 0;` → `return 1;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_archived: sv_restart_edit(&h, 1, ka, h.p[1].recs[ka].b, h.p[1].recs[ka].len - 1, (size_t)ka + 1) != GZ_OK |
| 266 | signing.c:3333 | `<` → `<=` | replay | 12-18 | killed | test_signing_wb test_sv_replay_archived: replay(h.p[1].e, &rec, &pp, &pl) == 1 && gz_sign_archived(h.p[1].e, id) == 0 |
| 267 | signing.c:3334 | `!=` → `==` | replay | 12-18 | killed | test_signing_wb test_sv_replay_archived: h_restart(&h, 1) == GZ_OK && gz_sign_archived(h.p[1].e, id) == 1 |
| 268 | signing.c:3334 | `&&` → `\|\|` | replay | 12-18 | killed | test_signing_wb test_sv_replay_archived: n && sv_restart_edit(&h, 1, ka, sv_rb[0], n, h.p[1].n_recs) == GZ_OK && gz_sign_archived(h.p[1].e, id) == 0 |
| 269 | signing.c:3335 | `return 1;` → `return 0;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_archived: h_restart(&h, 1) == GZ_OK && gz_sign_archived(h.p[1].e, id) == 1 |
| 270 | signing.c:3355 | `\|\|` → `&&` | gz_sign_load | 12-21 | killed | test_signing_wb test_sv_arguments: gz_sign_load with no record |
| 271 | signing.c:3358 | `\|\|` → `&&` | gz_sign_load | 12-18 | killed | test_signing_wb test_sv_replay_round_records: sv_restart_with(&h, 1, l, h.p[1].n_recs) != GZ_OK |
| 272 | signing.c:3360 | delete statement | gz_sign_load | 12-18 | memory-tested: killed under clang MSan only | test_signing_wb under clang MSan (mutation build): use-of-uninitialized-value in replay (signing.c:3138), the unset proposal pointer read |
| 273 | signing.c:3361 | delete statement | gz_sign_load | 12-18 | memory-tested: killed under clang MSan only | test_signing_wb under clang MSan (mutation build): use-of-uninitialized-value in replay (signing.c:3140), the unset proposal length read |
| 274 | signing.c:3380 | `\|\|` → `&&` | gz_sign_resume | 12-21 | killed | test_signing_wb test_sv_arguments: gz_sign_resume with no list |
| 275 | signing.c:3382 | delete statement | gz_sign_resume | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_error_keeps_list: a failed start leaves the list as it was |
| 276 | signing.c:3384 | delete statement | gz_sign_resume | 12-18,12-21 | killed | test_signing_wb test_sv_resume_checks: sv_start_from(&h, 1, h.p[1].recs, (size_t)sg0 + 1, 0) == GZ_OK |
| 277 | signing.c:3387 | `<` → `<=` | gz_sign_resume | 12-18 | killed | test_signing_wb test_sv_resume_checks: count_recs(&h, 1, GZ_SIGN_REC_ROUND_ENDED) == ended + 2 |
| 278 | signing.c:3389 | delete statement | gz_sign_resume | 12-18 | killed | test_signing_wb test_sv_resume_checks: !same(got[0], got[1], 32) |
| 279 | signing.c:3393 | delete statement | gz_sign_resume | 12-18 | killed | test_signing_wb test_sv_resume_checks: count_recs(&h, 1, GZ_SIGN_REC_ROUND_ENDED) == ended + 1 + (size_t)call |
| 280 | signing.c:3420 | delete statement | gz_sign_resume | 12-21 | killed | test_signing_wb test_sv_resume_checks: sv_work_clear(e) |
| 281 | signing.c:3428 | `\|\|` → `&&` | gz_sign_start | 12-21,12-24 | killed | test_signing_wb test_sv_arguments: gz_sign_start with no reader |
| 282 | signing.c:3476 | `<` → `<=` | unfinished_due | 12-18 | killed | test_signing_wb test_sv_unfinished_due: unfinished_due(e, 0, q) == 0 |
| 283 | signing.c:3476 | `&&` → `\|\|` | unfinished_due | 12-18 | killed | test_signing_wb test_sv_unfinished_due: unfinished_due(e, 0, q) == 0 |
| 284 | signing.c:3478 | `\|\|` → `&&` | unfinished_due | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_unfinished_due: unfinished_due(e, 0, q) == 0 |
| 285 | signing.c:3480 | `>=` → `>` | unfinished_due | 12-18 | killed | test_signing_wb test_sv_unfinished_due: unfinished_due(e, 0, z->round_id) == 1 |
| 286 | signing.c:3496 | delete statement | funding_deadline | 12-21,12-24 | killed | test_signing_wb test_sv_handle_events (c): past the funding deadline a Complete round's signer round is closed and its secret nonces wiped (a secret wipe) |
| 287 | signing.c:3499 | delete statement | funding_deadline | 12-18 | killed | test_signing_wb test_sv_ended_per_step: e->exposed[n0].state == GZ_SIGN_ROUND_COMPLETE |
| 288 | signing.c:3507 | delete statement | funding_deadline | 12-18,12-21 | killed | test_signing_wb test_sv_ended_per_step: count_recs(&h, 1, GZ_SIGN_REC_ROUND_ENDED) == ended + GZ_SIGN_MAX_ROUNDS |
| 289 | signing.c:3518 | `<` → `<=` | tick | 12-18,12-21,12-24 | killed | test_sv_walks_past_count: the tick changes nothing just past the slots |
| 290 | signing.c:3530 | `+ 1` → `- 1` | tick | 12-18 | killed | test_signing_wb test_sv_tick_round_robin: e->rounds[2].tier_state[0] == GZ_SIGN_TIER_DONE && e->rounds[0].tier_state[0] == GZ_SIGN_TIER_SIGNED |
| 291 | signing.c:3530 | delete statement | tick | 12-18,12-21 | killed | test_signing_wb test_sv_tick_round_robin: e->rounds[0].tier_state[0] == GZ_SIGN_TIER_SIGNED && e->rounds[2].tier_state[0] == GZ_SIGN_TIER_SIGNED |
| 292 | signing.c:3532 | `+ 1` → `- 1` | tick | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_tick_round_robin: e->rounds[2].state == GZ_SIGN_ROUND_FAILED && e->rounds[0].state == GZ_SIGN_ROUND_ACTIVE |
| 293 | signing.c:3540 | `+ 1` → `- 1` | tick | 12-18 | killed | test_signing_wb test_sv_tick_round_robin: e->rounds[2].state == GZ_SIGN_ROUND_ABORTED && e->rounds[0].state == GZ_SIGN_ROUND_ACTIVE |
| 294 | signing.c:3540 | delete statement | tick | 12-18 | killed | test_signing_wb test_sv_tick_round_robin: e->rounds[0].state == GZ_SIGN_ROUND_ACTIVE && e->rounds[2].state == GZ_SIGN_ROUND_ACTIVE |
| 295 | signing.c:3554 | `+ 1` → `- 1` | tick | 12-18 | killed | test_signing_wb test_sv_tick_round_robin: e->rounds[2].state == GZ_SIGN_ROUND_ABANDONED && e->rounds[0].state == GZ_SIGN_ROUND_UNFINISHED |
| 296 | signing.c:3554 | delete statement | tick | 12-18 | killed | test_signing_wb test_sv_tick_round_robin: e->rounds[0].state == GZ_SIGN_ROUND_UNFINISHED && e->rounds[2].state == GZ_SIGN_ROUND_UNFINISHED |
| 297 | signing.c:3562 | `<` → `<=` | tick | 12-18,12-21 | killed | test_sv_walks_past_count: an Unfinished entry just past the count is not ended by the tick (control: counted, it is) |
| 298 | signing.c:3569 | delete statement | tick | 12-18,12-21 | killed | test_signing_wb test_sv_ended_per_step: count_recs(&h, 1, GZ_SIGN_REC_ROUND_ENDED) == ended + GZ_SIGN_MAX_ROUNDS |
| 299 | signing.c:3571 | delete statement | tick | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:3571: tick's only caller is gz_sign_handle (3602), whose next statement is arm_timer (3612); arm_timer is idempotent (timer_on), so the same SET_TIMER lands at the same place in the list. |
| 300 | signing.c:3579 | `>` → `>=` | envelope_of | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_handle_events (a'): a status padded to exactly GZ_SIGN_MAX_MSG bytes is read, one byte more is refused |
| 301 | signing.c:3579 | `\|\|` → `&&` | envelope_of | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_handle_events (a): a received message with its records missing but a length given is refused and counted, never read |
| 302 | signing.c:3579 | `return 0;` → `return 1;` | envelope_of | 12-18,12-21 | equivalent (r1: proof rewritten) | signing.c:3579: gz_sign_decode(b, 1) fails at gz_rmsg_open's len < GZ_RMSG_HEADER before reading anything; the message is counted REJECTED as with 0. |
| 303 | signing.c:3594 | delete statement | gz_sign_handle | 12-18 | equivalent (r1: proof rewritten) | signing.c:3594: members never end a call with no_key = 1; a host may (a 2900 refusal), but it reads no_key only on zero-length sends, each caused by a fresh failure that sets it; 1638 is member-only. Premise: a zero-length message comes only from a failed signature (the writers cannot overflow: row 107). |
| 304 | signing.c:3601 | `&&` → `\|\|` | gz_sign_handle | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_handle_events (d): a timer of another module (an id other than the engine's) is not the engine's tick |
| 305 | signing.c:3603 | `&&` → `\|\|` | gz_sign_handle | 12-18 | killed | test_signing_wb test_sv_handle_events (c): an event of another kind whose bytes read as a chain tip past the funding deadline ends nothing |
| 306 | signing.c:3608 | `<` → `<=` | gz_sign_handle | 12-18 | memory-tested: killed under ASan+UBSan only | test_signing_wb test_sv_handle_events (b) under ASan+UBSan: the reconnect step reads no slot past the array |
| 307 | signing.c:3609 | `&&` → `\|\|` | gz_sign_handle | 12-18 | killed | test_signing_wb test_sv_handle_events (b): a connection on a link no round is held on resends nothing; the host's link resends the partials |
| 308 | signing.c:3613 | delete statement | gz_sign_handle | 12-18,12-21,12-24 | killed | test_sv_handle_wipes (keys planted before each event kind; every exit path checked) |
| 309 | signing.c:3623 | `\|\|` → `&&` | gz_sign_begin | 12-18,12-21 | killed | test_signing_wb test_sv_arguments: gz_sign_begin with no list |
| 310 | signing.c:3632 | delete statement | gz_sign_begin | 12-18 | equivalent (r1: proof rewritten) | signing.c:3632: pending is zero at every refusal that reaches 3632: zero at entry (adopt, 3158, kept_message and reset clear it), untouched by refusals before 2889, and each refusal after 2889 clears it or goes through adopt. |
| 311 | signing.c:3633 | delete statement | gz_sign_begin | 12-18 | equivalent (r1: proof rewritten) | signing.c:3633: host_begin appends no action before any REFUSED return (actions start at host_begin_tier, after which it returns GZ_OK), so count and used already hold those values. |
| 312 | signing.c:3660 | delete statement | gz_sign_cancel | 12-18 | killed | test_signing_wb test_sv_cancel_checks: list.count == c0 && list.used == u0 |
| 313 | signing.c:3662 | delete statement | gz_sign_cancel | 12-18 | equivalent (r1: proof rewritten) | signing.c:3662: a refused begin can leave no_key 1, but cancel's host path reads it only through host_aborts' emit_send after its own clear (2386), the member path sends nothing, and every later host call that sends clears it first. Premise: a zero-length message comes only from a failed signature (the writers cannot overflow: row 107). |
| 314 | signing.c:3669 | `<` → `<=` | gz_sign_cancel | 12-18,12-21,12-24 | killed | test_sv_walks_past_count: gz_sign_cancel closes no signer round for the bytes just past the slots |
| 315 | signing.c:3670 | `&&` → `\|\|` | gz_sign_cancel | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_tick_cancel_refuse: e->rounds[1].nonces_len == n1 && !e->rounds[1].reported |
| 316 | signing.c:3672 | delete statement | gz_sign_cancel | 12-18 | killed | test_signing_wb test_sv_cancel_checks: r->nonces_len == 0 |
| 317 | signing.c:3691 | `<` → `<=` | gz_sign_member_left | 12-18 | killed | test_signing_wb test_sv_member_left_past: r->state == GZ_SIGN_ROUND_FAILED && gz_pset_has(&r->blamed, 1) |
| 318 | signing.c:3697 | delete statement | gz_sign_member_left | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_error_keeps_list: member_left's error leaves the list as it was |
| 319 | signing.c:3699 | delete statement | gz_sign_member_left | 12-18 | equivalent (r1: proof rewritten) | signing.c:3699: as 3662: in host_fail_as nothing reads no_key before host_aborts' per-member clear (2386). Premise: a zero-length message comes only from a failed signature (the writers cannot overflow: row 107). |
| 320 | signing.c:3714 | delete statement | gz_sign_commit0_stored | 12-18 | killed | test_signing_wb test_sv_commit0_wipes: list.count == c0 && list.used == u0 && sv_work_clear(h.p[0].e) |
| 321 | signing.c:3716 | delete statement | gz_sign_commit0_stored | 12-18 | equivalent (r1: proof rewritten) | signing.c:3716: no_key may be 1 on entry (after a begin refused at 2900), but this call is host-only and a host reads no_key only on zero-length sends, each from a fresh failure that sets it. Premise: a zero-length message comes only from a failed signature (the writers cannot overflow: row 107). |
| 322 | signing.c:3718 | delete statement | gz_sign_commit0_stored | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_commit0_wipes: sv_work_clear(h.p[0].e) |
| 323 | signing.c:3725 | `\|\|` → `&&` | gz_sign_forget_scope | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_arguments: gz_sign_forget_scope with no scope |
| 324 | signing.c:3726 | `<` → `<=` | gz_sign_forget_scope | 12-18 | killed | test_signing_wb test_sv_scope_calls: pk->used == 1 && same(pk->scope, s9, 32) |
| 325 | signing.c:3747 | `<` → `<=` | gz_sign_drop_scope | 12-18 | killed | test_signing_wb test_sv_scope_calls: pr->state == GZ_SIGN_ROUND_ACTIVE && same(pr->def.outer_digest, s9, 32) |
| 326 | signing.c:3749 | `\|\|` → `&&` | gz_sign_drop_scope | 12-18 | killed | test_signing_wb test_sv_scope_calls: h_find(&h, 1, ia) == NULL && h_find(&h, 1, ib) != NULL |
| 327 | signing.c:3754 | delete statement | gz_sign_drop_scope | 12-21,12-24 | killed | test_signing_wb test_sv_scope_calls: h_find(&h, 1, ib) == NULL && sv_n_closed == 1 && sv_closed[0] == 0x55 |
| 328 | signing.c:3756 | delete statement | gz_sign_drop_scope | 12-18 | killed (r1; was equivalent) | test_signing_wb test_sv_drop_scope_close_only (wb_survivors_review.h:571): e->exposed[0].state == GZ_SIGN_ROUND_UNFINISHED |
| 329 | signing.c:3775 | `<` → `<=` | gz_sign_drop_scope | 12-18 | killed | test_signing_wb test_sv_scope_calls: x->state == GZ_SIGN_ROUND_UNFINISHED && !x->save_abandoned |
| 330 | signing.c:3778 | `\|\|` → `&&` | gz_sign_drop_scope | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_scope_calls: x->state == GZ_SIGN_ROUND_ABANDONED && x->save_abandoned |
| 331 | signing.c:3779 | delete statement | gz_sign_drop_scope | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_scope_calls: x->state == GZ_SIGN_ROUND_ABANDONED && x->save_abandoned |
| 332 | signing.c:3785 | `\|\|` → `&&` | gz_sign_forget_kept_unless | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_arguments: gz_sign_forget_kept_unless with no test function |
| 333 | signing.c:3786 | `<` → `<=` | gz_sign_forget_kept_unless | 12-18 | killed | test_signing_wb test_sv_scope_calls: pk->used == 1 && same(pk->scope, s9, 32) |
| 334 | signing.c:3804 | `<` → `<=` | gz_sign_partials_out | 12-18 | killed | test_signing_wb test_sv_scope_calls: gz_sign_partials_out(e, s9) == GZ_SIGN_OUT_NONE |
| 335 | signing.c:3830 | `\|\|` → `&&` | gz_sign_holds_scope | 12-18 | killed | test_signing_wb test_sv_scope_calls: gz_sign_holds_scope(NULL, sa) == 0 && gz_sign_holds_scope(e, NULL) == 0 |
| 336 | signing.c:3830 | `return 0;` → `return 1;` | gz_sign_holds_scope | 12-18 | killed | test_signing_wb test_sv_scope_calls: gz_sign_holds_scope(NULL, sa) == 0 && gz_sign_holds_scope(e, NULL) == 0 |
| 337 | signing.c:3830 | remove `!` | gz_sign_holds_scope | 12-18,12-21 | killed | test_signing_wb test_sv_holds_scope |
| 338 | signing.c:3831 | `<` → `<=` | gz_sign_holds_scope | 12-18,12-21,12-24 | killed | test_sv_holds_scope and test_sv_walks_past_count: an Active round of the scope just past the slots |
| 339 | signing.c:3832 | `!=` → `==` | gz_sign_holds_scope | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_holds_scope |
| 340 | signing.c:3832 | `&&` → `\|\|` | gz_sign_holds_scope | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_holds_scope: 0 for another scope |
| 341 | signing.c:3832 | `return 1;` → `return 0;` | gz_sign_holds_scope | 12-18,12-21 | killed | test_signing_wb test_sv_holds_scope: 1 for a held round's scope |
| 342 | signing.c:3833 | `<` → `<=` | gz_sign_holds_scope | 12-18 | killed | test_signing_wb test_sv_scope_calls: gz_sign_holds_scope(e, s9) == 0 |
| 343 | signing.c:3869 | delete statement | gz_sign_resolve | 12-18 | killed | test_signing_wb test_sv_list_back: list.count == c0 && list.used == u0 |
| 344 | signing.c:3895 | `\|\|` → `&&` | gz_sign_archive_scope | 12-18 | killed | test_signing_wb test_sv_scope_calls: gz_sign_archive_scope(NULL, sa, &list) == GZ_ERR_ARGUMENT && list.count == 0 |
| 345 | signing.c:3906 | delete statement | gz_sign_archive_scope | 12-18 | killed | test_signing_wb test_sv_replay_archived: h_restart(&h, 1) == GZ_OK && gz_sign_archived(h.p[1].e, id) == 1 |
| 346 | signing.c:3910 | delete statement | gz_sign_archive_scope | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_list_back: list.count == c0 && list.used == u0 |
| 347 | signing.c:3939 | delete statement | gz_sign_wipe | 12-18 | killed | test_signing_wb test_sv_wipe_clears: sv_work_clear(e) |
| 348 | signing.c:3940 | delete statement | gz_sign_wipe | 12-18 | killed | test_signing_wb test_sv_wipe_clears: all_zero(e->work_sk, sizeof e->work_sk) |
| 349 | sign_tx.c:22 | `<` → `<=` | block | 12-18,12-21,12-24 | memory-tested: killed under ASan+UBSan only | test_round_msg (ASan+UBSan build): ERROR: AddressSanitizer: stack-buffer-overflow |
| 350 | sign_tx.c:24 | `<` → `<=` | block | 12-18,12-21 | memory-tested: killed under ASan+UBSan only | test_round_msg (ASan+UBSan build): runtime error: index 64 out of bounds for type 'uint32_t [64]' |
| 351 | sign_tx.c:51 | `<` → `<=` | gz_sign_sha256_write | 12-18,12-21 | equivalent (r1: proof rewritten) | sign_tx.c:51: when 64 - at == len both arms give take = len. |
| 352 | sign_tx.c:63 | `<` → `<=` | gz_sign_sha256_done | 12-18,12-21 | memory-tested: killed under ASan+UBSan only | test_round_msg (ASan+UBSan build): runtime error: shift exponent -8 is negative |
| 353 | sign_tx.c:85 | `>=` → `>` | varint | here | killed | test_round_msg test_tx_reader_survivors: a cut at a compact size with crafted bytes after it is refused |
| 354 | sign_tx.c:85 | `return 0;` → `return 1;` | varint | here | memory-tested: killed under clang MSan only | test_round_msg under clang MSan (mutation build): use-of-uninitialized-value in tx_scan (sign_tx.c:233), the unset count read at a compact size that ends the buffer |
| 355 | sign_tx.c:89 | `<` → `<=` | varint | 12-18 | equivalent (r1: proof rewritten) | sign_tx.c:89: only a multi-byte compact size ending exactly at len is refused in addition; such a value is >= 0xfd and every caller refuses it anyway (it cannot be 0 or 1 at 108/110/123, nor fit in the bytes left at 118/124/211/233/244, and each count needs bytes after it at 113/228/238). |
| 356 | sign_tx.c:89 | `return 0;` → `return 1;` | varint | 12-18 | killed | test_round_msg test_tx_reader_survivors: the last script length opened as ff with only the lock time after it refused by parse, find_output and inputs |
| 357 | sign_tx.c:101 | `<` → `<=` | gz_sign_tx_parse | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | sign_tx.c:101: only len == 10 differs; after the input count at most 5 bytes are left, so 108 (len - at < 41) refuses either way. Only the reader's output struct differs after a 0 return, which signing.h leaves unspecified and no caller reads. |
| 358 | sign_tx.c:108 | `<` → `<=` | gz_sign_tx_parse | 12-18 | equivalent (r1: proof rewritten) | sign_tx.c:108: with exactly 41 left: the outpoint, a 1-byte script length that must be 0, 4 bytes of sequence, then the output count's varint at at == len refuses (85); a longer script length is refused at 110. |
| 359 | sign_tx.c:108 | `+ 1` → `- 1` | gz_sign_tx_parse | 12-18,12-21 | equivalent (r1: proof rewritten) | sign_tx.c:108: with 39 or 40 bytes left the mutant skips 36 and 110 refuses (2 or 3 bytes < 4); every read stays in bounds; only the output struct after a 0 return differs (unspecified, never read). |
| 360 | sign_tx.c:110 | `<` → `<=` | gz_sign_tx_parse | 12-18,12-21 | equivalent (r1: proof rewritten) | sign_tx.c:110: with exactly 4 bytes left the original reads the sequence and the varint at 113 fails at at == len: 0 either way; only the unread tx->sequence differs. |
| 361 | sign_tx.c:116 | `<` → `<=` | gz_sign_tx_parse | 12-18,12-21 | equivalent (r1: proof rewritten) | sign_tx.c:116: with exactly 8 bytes left the original's varint at 118 fails at at == len: 0 either way, no output field differs. |
| 362 | sign_tx.c:118 | `>` → `>=` | gz_sign_tx_parse | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | sign_tx.c:118: v == len - at leaves at == len and 116, 123 or 128 refuses (no lock time left): 0 either way; only the unread outputs_end differs. |
| 363 | sign_tx.c:123 | `\|\|` → `&&` | gz_sign_tx_parse | here | killed | test_round_msg test_tx_reader_survivors: a witness count other than 1 is refused |
| 364 | sign_tx.c:124 | `>` → `>=` | gz_sign_tx_parse | 12-18 | equivalent (r1: proof rewritten) | sign_tx.c:124: a witness item of v == len - at leaves at == len and 128 (4 bytes of lock time) refuses: 0 either way. The mutant refuses before 125, so witness_item and witness_len stay unset on that 0 return; no caller in core/ or signer/ reads the struct after a 0. |
| 365 | sign_tx.c:124 | `\|\|` → `&&` | gz_sign_tx_parse | 12-18 | killed | test_round_msg test_tx_reader_survivors: a non-minimal witness item length (fd 2000) refused |
| 366 | sign_tx.c:159 | `<` → `<=` | gz_sign_tx_sighash | here | memory-tested: killed under ASan+UBSan only | test_round_msg under ASan+UBSan: "shift exponent 64 is too large" at sign_tx.c:159 (every sighash computes it) |
| 367 | sign_tx.c:196 | `\|\|` → `&&` | gz_sign_tx_verify | here | killed | test_round_msg test_signed_tx_survivors: a signed spend with a byte before its lock time is refused |
| 368 | sign_tx.c:197 | `\|\|` → `&&` | gz_sign_tx_verify | 12-18 | killed | test_round_msg test_signed_tx_survivors: a spend signed over a digest committing to a script of another witness version or push length is not verified |
| 369 | sign_tx.c:197 | `return 0;` → `return 1;` | gz_sign_tx_verify | 12-18 | killed | test_round_msg test_signed_tx_survivors: a spend signed over a digest committing to a script of another witness version or push length is not verified |
| 370 | sign_tx.c:207 | `>=` → `>` | gz_sign_tx_output | 12-18,12-21 | equivalent (r1: proof rewritten) | sign_tx.c:207: at at == outputs_end the second clause (0 < 9) still returns 0. |
| 371 | sign_tx.c:207 | `<` → `<=` | gz_sign_tx_output | 12-18,12-21,12-24 | killed | test_round_msg test_tx_reader_survivors: last output of an empty script (9 bytes) is read |
| 372 | sign_tx.c:207 | `\|\|` → `&&` | gz_sign_tx_output | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | sign_tx.c:207: both callers (signing.c 532, signer/rebuild.c 280) pass a fresh gz_sign_tx_parse result whose outputs end exactly at outputs_end, where both clauses hold together. |
| 373 | sign_tx.c:209 | `<` → `<=` | gz_sign_tx_output | 12-18,12-21 | memory-tested: killed under ASan+UBSan only | test_round_msg (ASan+UBSan build): runtime error: shift exponent 64 is too large for 64-bit type 'long unsigned int' |
| 374 | sign_tx.c:211 | `\|\|` → `&&` | gz_sign_tx_output | here | equivalent (r1: proof rewritten) | sign_tx.c:211: both callers pass a fresh parse result; the parse read the same canonical sizes and bounded each script inside outputs_end, so the varint never fails here and v <= outputs_end - at. |
| 375 | sign_tx.c:211 | `return 0;` → `return 1;` | gz_sign_tx_output | here | equivalent (r1: proof rewritten) | sign_tx.c:211: for a parse result the guarded condition is never true (row above), so the return is never reached. |
| 376 | sign_tx.c:227 | `<` → `<=` | tx_scan | 12-18 | equivalent (r1: proof rewritten) | sign_tx.c:227: only len == 10 is refused in addition, and after the input count at most 5 bytes are left, so the original refuses it at 230 (len - at < 36). |
| 377 | sign_tx.c:227 | `>` → `>=` | tx_scan | 12-18 | killed | test_round_msg: a legacy transaction of exactly 100,000 bytes is read (test_tx_reader_survivors, test_tx_scan_survivors) |
| 378 | sign_tx.c:227 | `\|\|` → `&&` | tx_scan | 12-18,12-21 | killed | test_round_msg test_tx_reader_survivors: 100,001-byte transaction refused, 100,000 read |
| 379 | sign_tx.c:227 | `return 0;` → `return 1;` | tx_scan | 12-18,12-21,12-24 | killed | test_round_msg test_tx_reader_survivors: a witness-serialised funding transaction is refused |
| 380 | sign_tx.c:228 | `>` → `>=` | tx_scan | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | sign_tx.c:228: n == len inputs need 41n > len bytes, so tx_scan returns 0 either way; only the caller's ins buffer after -1 differs, which no caller reads (1145 checks the same bytes first, 3186 then has n_fin 0, signer/round.c refuses). |
| 381 | sign_tx.c:228 | `\|\|` → `&&` | tx_scan | 12-18,12-21 | killed | test_round_msg test_tx_reader_survivors: non-minimal input count refused |
| 382 | sign_tx.c:228 | `return 0;` → `return 1;` | tx_scan | here | killed | test_round_msg test_tx_reader_survivors: non-minimal input count refused |
| 383 | sign_tx.c:230 | `<` → `<=` | tx_scan | here | equivalent (r1: proof rewritten) | sign_tx.c:230: with exactly 36 left the original copies the outpoint and the varint at the end refuses (85): same -1; only an in-bounds write of ins[] on a -1 return differs (unspecified; no caller reads it). |
| 384 | sign_tx.c:230 | `return 0;` → `return 1;` | tx_scan | here | killed | test_round_msg test_tx_scan_survivors: every proper prefix refused by both legacy readers |
| 385 | sign_tx.c:233 | `>` → `>=` | tx_scan | 12-18 | equivalent (r1: proof rewritten) | sign_tx.c:233: v == len - at leaves at == len, so 235 (len - at < 4) refuses; nothing happens between the two checks. |
| 386 | sign_tx.c:233 | `\|\|` → `&&` | tx_scan | 12-18 | killed | test_round_msg test_tx_scan_survivors: an input script length as a non-minimal compact size is refused |
| 387 | sign_tx.c:233 | `return 0;` → `return 1;` | tx_scan | 12-18 | killed | test_round_msg test_tx_scan_survivors: every proper prefix refused |
| 388 | sign_tx.c:234 | delete statement | tx_scan | 12-18,12-21,12-24 | killed | test_round_msg test_tx_reader_survivors: an input with a script (legacy spend) read past whole |
| 389 | sign_tx.c:235 | `<` → `<=` | tx_scan | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | sign_tx.c:235: with exactly 4 bytes left the original sets at = len and 230 or 238 refuses before any write: same 0, ins untouched. |
| 390 | sign_tx.c:235 | `return 0;` → `return 1;` | tx_scan | 12-18,12-21,12-24 | killed | test_round_msg test_tx_reader_survivors: cut after an input's script refused |
| 391 | sign_tx.c:241 | `return 0;` → `return 1;` | tx_scan | 12-18 | killed | test_round_msg test_tx_scan_survivors: a cut inside an output's amount is refused |
| 392 | sign_tx.c:242 | `<` → `<=` | tx_scan | 12-18 | memory-tested: killed under ASan+UBSan only | test_round_msg under ASan+UBSan: "shift exponent 64 is too large" at sign_tx.c:242 |
| 393 | sign_tx.c:244 | `>` → `>=` | tx_scan | 12-18 | equivalent (r1: proof rewritten) | sign_tx.c:244: v == len - at leaves at == len, so 248 (or the next output's 241) refuses; only *amount, *script and *script_len written on a 0 return differ (unspecified; the only caller, 1142, returns at once). |
| 394 | sign_tx.c:244 | `\|\|` → `&&` | tx_scan | 12-18,12-21 | killed | test_round_msg test_tx_reader_survivors: non-minimal script length refused |
| 395 | sign_tx.c:244 | `return 0;` → `return 1;` | tx_scan | 12-18,12-21,12-24 | killed | test_round_msg test_tx_reader_survivors: non-minimal / overlong script length refused |
| 396 | sign_tx.c:307 | `<` → `<=` | gz_sign_decode | 12-18,12-21 | memory-tested: killed under ASan+UBSan only | test_round_msg, the 256-entry nonce list under ASan+UBSan: the decoder's entry table is not written past its 256 places |
| 397 | sign_tx.c:311 | `==` → `!=` | gz_sign_decode | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | sign_tx.c:311 only swaps two decoders that are the same function (return list68(...), round_msg.c 411-412). |
| 398 | round_msg.c:31 | `return 0;` → `return 1;` | gz_rmsg_header | 12-18,12-21 | killed | test_round_msg test_codec_survivors: header writer one byte short returns 0 |
| 399 | round_msg.c:62 | `<=` → `<` | bigsize_read | 12-18 | killed | test_round_msg test_rmsg_edge_survivors: 0xffff in the five-byte BigSize refused (E_BIGSIZE), 0x10001 read |
| 400 | round_msg.c:73 | delete statement | bigsize_put | 12-18 | killed | test_round_msg test_rmsg_edge_survivors: a type of 2^32 written as ff + eight bytes big-endian |
| 401 | round_msg.c:82 | `<=` → `<` | gz_rmsg_reserve | 12-18 | killed | test_round_msg test_rmsg_edge_survivors: the writer refuses a type equal to the last |
| 402 | round_msg.c:85 | `<` → `<=` | gz_rmsg_reserve | 12-18,12-21 | killed | test_round_msg test_codec_survivors: empty record filling the room exactly fits |
| 403 | round_msg.c:191 | `return 0;` → `return 1;` | distribution_ok | 12-18 | killed | test_round_msg test_rmsg_edge_survivors: a distribution with 8 bytes after its one output refused by the encoder |
| 404 | round_msg.c:197 | `>` → `>=` | distribution_ok | 12-18,12-21,12-24 | killed | test_round_msg test_codec_survivors: encoder refuses a distribution with no output |
| 405 | round_msg.c:259 | delete statement | gz_rmsg_propose_decode | 12-18,12-21,12-24 | killed | test_round_msg test_codec_survivors: decoded proposal carries the distribution (p.distribution) |
| 406 | round_msg.c:260 | delete statement | gz_rmsg_propose_decode | 12-18,12-21 | equivalent (r1: proof rewritten) | round_msg.c:260 (p->placement = 0): m was zeroed at 205 before any return, and p is &m->p. |
| 407 | round_msg.c:293 | `\|\|` → `&&` | gz_rmsg_propose_encode | 12-18 | killed | test_round_msg test_rmsg_edge_survivors: encode(NULL) answers 0 (the mutant reads through NULL and crashes) |
| 408 | round_msg.c:293 | `return 0;` → `return 1;` | gz_rmsg_propose_encode | 12-18 | killed | test_round_msg test_rmsg_edge_survivors: each missing argument encodes nothing (0) |
| 409 | round_msg.c:297 | `>` → `>=` | gz_rmsg_propose_encode | 12-18,12-21,12-24 | killed | test_round_msg test_codec_survivors: 1,000 close amounts encode, 1,001 do not |
| 410 | round_msg.c:297 | `\|\|` → `&&` | gz_rmsg_propose_encode | 12-18,12-21 | killed | test_round_msg test_codec_survivors: zero close amounts refused |
| 411 | round_msg.c:298 | `>` → `>=` | gz_rmsg_propose_encode | 12-18 | killed | test_round_msg test_rmsg_edge_survivors: close answers of exactly 1,000,000 bytes encoded, 1,000,001 not |
| 412 | round_msg.c:298 | `\|\|` → `&&` | gz_rmsg_propose_encode | 12-18 | killed | test_round_msg test_rmsg_edge_survivors: close answers length without bytes refused (the mutant copies from NULL and crashes) |
| 413 | round_msg.c:301 | `>` → `>=` | gz_rmsg_propose_encode | 12-21,12-24 | equivalent (r1: proof rewritten) | round_msg.c:301: N is fixed at 64 (sign_ceiling.h), so a value of 1000 or more was already refused by line 300 (> GZ_RMSG_MAX_PARTICIPANTS - 1). |
| 414 | round_msg.c:322 | `<` → `<=` | gz_rmsg_propose_encode | 12-18 | killed | test_round_msg test_rmsg_edge_survivors: with the room ending after the participants record, nothing is written past the room |
| 415 | round_msg.c:327 | `<` → `<=` | gz_rmsg_propose_encode | 12-18,12-21,12-24 | memory-tested: killed under ASan+UBSan only | test_round_msg (ASan+UBSan build): runtime error: index 8 out of bounds for type 'uint32_t [8]' |
| 416 | round_msg.c:366 | delete statement | gz_rmsg_nonces_decode | 12-18,12-21 | killed | test_round_msg test_codec_survivors: a refused round_nonces leaves an empty view |
| 417 | round_msg.c:387 | `>` → `>=` | gz_rmsg_all_nonces_decode | 12-18,12-21 | killed | test_round_msg test_codec_survivors: an item of 1,001 signers is read |
| 418 | round_msg.c:387 | `\|\|` → `&&` | gz_rmsg_all_nonces_decode | 12-18,12-21,12-24 | killed | test_round_msg test_codec_survivors: a last item of no signers is refused |
| 419 | round_msg.c:434 | delete statement | gz_rmsg_ack_decode | 12-18,12-21,12-24 | killed | test_round_msg test_codec_survivors: round_ack view keeps nothing of an earlier factory_funded |
| 420 | round_msg.c:474 | `>` → `>=` | gz_rmsg_abort_decode | 12-18,12-21,12-24 | killed | test_round_msg test_codec_survivors: '~' (0x7e) is printable, 0x7f is not |

## The 153 of the nights of 2026-12-27 and 12-29

Written 2027-01-01 (job sigsurv, second part). #469 maps the two nights' survivors to main d9a4f6e0 and names 153 that have no row in the table above. `core/signing` is the same on main f6cecc52, where this section's line numbers stand. `take_slot` has since learned to keep a round the embedding still reads (`cfg.keep`, #462), so the lines after 730 stand a few lines further on; the proofs that speak of a round leaving memory (825, 828, 849, 3227) were read again against it, and 3227 now names the kept rounds too. #462 adds eight mutants in `take_slot`, beyond the 153: the tests kill seven, and the eighth (`<` to `<=` between two kept rounds) is proven as its neighbours are. The review of this work (rev470a) found one more survivor outside the 153, `sign_tx.c:238` `>` to `>=`, harmless and now proven.

**Against the table above, by the line's text and its place.** None of the 153 is a mutant of the table: each is another line, or another mutation of one. 32 share their text and their mutation with a row (`drop_keys(e);`, `e->no_key = 0;`, `memset(m, 0, sizeof *m);`), but of a statement elsewhere, and that row's proof speaks of that place alone. So no proof was carried over, and the tool's list (below) keys a proof by the function too. The other way round, every proof of the table above still stands on today's lines: 92 of its 93 lines are unchanged and their premises were read again against the engine's changes since (the C7 closing of an output, the saved result of design 2). Row 167's line changed (`return;` became `return 0;` when its function was split): its proof was argued again, at 2480.

**Where they stand.** 128 are killed: 75 by tests already on main (the safety suite's `wb_safety.h`, its codec checks, `test_signing.c`), 53 by new ones (`wb_survivors_nights.h`, `test_round_msg.c`). 25 are proven to change no outcome. The 75 were reported by the first night alone: its commit 95134a9d is older than those tests (merged on 12-28). The second night's (9156f5ed) has them, and killed each of the 75 it ran, 48; its stopped shards did not reach the others.

**No hole was found in the product code.** Each survivor was first read as one: what the changed line lets a host or a member gain or lose is the third column. "Nothing" stands only beside a proof, which is in `tools/signing-mutants.d/proven.txt`.

| Mutant | Function | What it breaks | Killed by, or proven |
|---|---|---|---|
| `round_msg.c:20` `<` to `<=` | `gz_rmsg_open` | a message of its header alone is refused as too short | killed: `test_safety_edges` (test_round_msg.c) |
| `round_msg.c:58` `return 0;` to `return 1;` | `bigsize_read` | a size cut off at the end is read past the message | killed: `test_safety_edges` (test_round_msg.c) |
| `round_msg.c:71` `<=` to `<` | `bigsize_put` | 65535 is written in five bytes, which no reader takes (not the shortest form) | killed: `test_safety_edges` (test_round_msg.c) |
| `round_msg.c:72` `<=` to `<` | `bigsize_put` | 4294967295 is written in nine bytes, which no reader takes | killed: `test_safety_edges` (test_round_msg.c) |
| `round_msg.c:212` `\|\|` to `&&` | `gz_rmsg_propose_decode` | a close proposal carrying one field of a creation is decoded | killed: `test_safety_edges` (test_round_msg.c) |
| `round_msg.c:296` `<` to `<=` | `gz_rmsg_propose_encode` | a proposal whose funding transaction is exactly 60 bytes is not encoded | killed: `test_safety_edges` (test_round_msg.c) |
| `round_msg.c:296` `>` to `>=` | `gz_rmsg_propose_encode` | a proposal whose funding transaction is exactly 100000 bytes is not encoded | killed: `test_safety_edges` (test_round_msg.c) |
| `round_msg.c:302` `>` to `>=` | `gz_rmsg_propose_encode` | a proposal of exactly 1001 participants is not encoded | killed: `test_safety_edges` (test_round_msg.c) |
| `round_msg.c:380` deleted | `gz_rmsg_all_nonces_decode` | a refused nonce set leaves entries of an earlier message in the caller's view | killed: `test_safety_edges` (test_round_msg.c) |
| `round_msg.c:385` `<` to `<=` | `gz_rmsg_all_nonces_decode` | nothing | proven |
| `round_msg.c:404` deleted | `list68` | a refused signature list leaves an earlier message's entries in the view | killed: `test_safety_edges` (test_round_msg.c) |
| `round_msg.c:456` deleted | `gz_rmsg_funded_decode` | a refused funding hint leaves an earlier one's fields in the view | killed: `test_safety_edges` (test_round_msg.c) |
| `sign_tx.c:231` `<` to `<=` | `tx_scan` | one input more than asked for is written past the caller's array | killed: `test_safety_edges` (test_round_msg.c) |
| `sign_tx.c:238` `\|\|` to `&&` | `tx_scan` | a transaction that claims no outputs is scanned as a valid one | killed: `test_safety_edges` (test_round_msg.c) |
| `sign_tx.c:241` `<` to `<=` | `tx_scan` | nothing | proven |
| `sign_tx.c:301` `<` to `<=` | `gz_sign_decode` | one nonce entry past the message's count is filled in | killed: `test_safety_edges` (test_round_msg.c) |
| `sign_tx.c:314` `<` to `<=` | `gz_sign_decode` | one signature entry past the message's count is filled in | killed: `test_safety_edges` (test_round_msg.c) |
| `sign_tx.c:334` deleted | `gz_sign_decode` | a refused message leaves decoded fields for its caller | killed: `test_safety_edges` (test_round_msg.c) |
| `signing.c:183` `&&` to `\|\|` | `emit_send_r` | every lost message passes as "no key", and a step that lost one is released | killed: `test_sn_lost_message_fails_the_step` (wb_survivors_nights.h) |
| `signing.c:185` deleted | `emit_send_r` | a message not sent for want of a key is not counted | killed: `test_sf_b_member_small_rules` (wb_safety.h) |
| `signing.c:213` `return 1;` to `return 0;` | `needs_tick` | a host holding only kept rounds stops its timer, and never forgets or answers them | killed: `test_sn_kept_round_ticks` (wb_survivors_nights.h) |
| `signing.c:214` `<` to `<=` | `needs_tick` | the timer runs for an exposure that is not there | killed: `test_sf_b_member_small_rules` (wb_safety.h) |
| `signing.c:249` `==` to `!=` | `rec_of` | a record that did not fit is not an error: the step's messages leave without it | killed: `test_sn_lost_message_fails_the_step` (wb_survivors_nights.h) |
| `signing.c:249` `return 0;` to `return 1;` | `rec_of` | a record that did not fit is appended, cut short, and released | killed: `test_sn_lost_message_fails_the_step` (wb_survivors_nights.h) |
| `signing.c:324` deleted | `take_keys` | nothing | proven |
| `signing.c:771` deleted | `drop_exposure` | when a dead round leaves the C7 set another one's outpoint leaves in its place | killed: `sf_dead_leaves_tree` (wb_safety.h) |
| `signing.c:887` deleted | `add_exposure` | a new exposure inherits the lobby and the times of the one that held its place | killed: `test_sn_new_entry_is_clean` (wb_survivors_nights.h) |
| `signing.c:888` deleted | `add_exposure` | a new exposure inherits the depth another ack was judged with | killed: `test_sn_new_entry_is_clean` (wb_survivors_nights.h) |
| `signing.c:889` deleted | `add_exposure` | a new exposure starts archived: H11 and the lobby's count pass over it | killed: `test_sn_new_entry_is_clean` (wb_survivors_nights.h) |
| `signing.c:1279` `\|\|` to `&&` | `load_round` | two creations whose outputs differ only in their index refuse each other | killed: `test_sn_nonce_step_asks_for_both` (wb_survivors_nights.h) |
| `signing.c:1318` `>` to `>=` | `make_nonce` | nothing | proven |
| `signing.c:1326` deleted | `make_nonce` | a nonce the signer returned and the engine refused stays in the slot | killed: `test_sn_port_nonce_refused` (wb_survivors_nights.h) |
| `signing.c:1346` deleted | `make_nonce` | nothing | proven |
| `signing.c:1373` `return 0;` to `return 1;` | `make_session` | a nonce that does not parse counts as combined: the host's fault becomes the signer's | killed: `test_sf_a_unparsable_nonce` (wb_safety.h) |
| `signing.c:1394` deleted | `sign_item` | nothing | proven |
| `signing.c:1403` `<=` to `<` | `sign_item` | nothing | proven |
| `signing.c:1458` `<` to `<=` | `build_abort` | an abort names a tier the round does not have | killed: `test_sn_abort_names_its_tier` (wb_survivors_nights.h) |
| `signing.c:1458` `>` to `>=` | `build_abort` | a one-tier round's abort names a tier, which its readers refuse | killed: `test_sn_abort_names_its_tier` (wb_survivors_nights.h) |
| `signing.c:1458` `>=` to `>` | `build_abort` | an abort in the first of two tiers does not name it | killed: `test_sn_abort_names_its_tier` (wb_survivors_nights.h) |
| `signing.c:1475` `>=` to `>` | `build_all_nonces` | nothing | proven |
| `signing.c:1479` `return 0;` to `return 1;` | `build_all_nonces` | a member with no item in the tier is sent a message of no nonces | killed: `test_sn_writers_stop_at_the_items` (wb_survivors_nights.h) |
| `signing.c:1501` `<` to `<=` | `build_result` | a result takes an entry from past the last item | killed: `test_sn_writers_stop_at_the_items` (wb_survivors_nights.h) |
| `signing.c:1502` `>=` to `>` | `build_result` | nothing | proven |
| `signing.c:1553` `>` to `>=` | `gate_ran` | the last safety rule's check is not counted in its gate's record | killed: `sn_retry` (wb_survivors_nights.h) |
| `signing.c:1553` `\|\|` to `&&` | `gate_ran` | a rule outside the safety range writes past the gate's bits | killed: `sn_retry` (wb_survivors_nights.h) |
| `signing.c:1561` `<=` to `<` | `gate_count` | nothing | proven |
| `signing.c:1562` `&&` to `\|\|` | `gate_count` | the gate's record counts checks that did not run | killed: `test_sf_b_gate_explained` (wb_safety.h) |
| `signing.c:1660` deleted | `member_begin_tier` | the nonce gate's record has no step to belong to | killed: `sn_visits` (wb_survivors_nights.h) |
| `signing.c:1661` `==` to `!=` | `member_begin_tier` | the nonce gate's record leaves out that the round was accepted | killed: `sn_visits` (wb_survivors_nights.h) |
| `signing.c:1662` deleted | `member_begin_tier` | the nonce gate's record leaves out that the key is held | killed: `sn_visits` (wb_survivors_nights.h) |
| `signing.c:1667` deleted | `member_begin_tier` | nothing | proven |
| `signing.c:1678` deleted | `member_begin_tier` | keys stay in memory after the signer refused a nonce | killed: `test_sn_port_nonce_refused` (wb_survivors_nights.h) |
| `signing.c:1725` deleted | `member_fail` | a failed round's refusal has no step to belong to | killed: `test_sn_steps_explained` (wb_survivors_nights.h) |
| `signing.c:1726` deleted | `member_fail` | a failed round leaves no record of its reason | killed: `test_sn_steps_explained` (wb_survivors_nights.h) |
| `signing.c:1734` deleted | `member_fail` | a message of the step lost for want of room, after the abort, passes as "no key": the step is released without it | killed: `test_sn_lost_message_fails_the_step` (wb_survivors_nights.h) |
| `signing.c:1808` deleted | `member_propose` | a proposal's checks have no step to belong to | killed: `test_sn_gate_range` (wb_survivors_nights.h) |
| `signing.c:1838` deleted | `member_propose` | a member with no free slot refuses in silence; the host waits out the step | killed: `test_sf_b_proposal_answers` (wb_safety.h) |
| `signing.c:1839` deleted | `member_propose` | after a proposal refused for want of a slot, keys stay in memory until the public call returns | killed: `test_sn_keys_let_go` (wb_survivors_nights.h) |
| `signing.c:1848` deleted | `member_propose` | a proposal the signer refused is not counted | killed: `test_port_refused` (test_signing.c) |
| `signing.c:1877` `<` to `<=` | `exposure_record` | the exposure record takes an entry from past the last item | killed: `test_sn_exposure_record_items` (wb_survivors_nights.h) |
| `signing.c:1878` `<` to `<=` | `exposure_record` | nothing | proven |
| `signing.c:1930` `\|\|` to `&&` | `member_all_nonces` | a nonce set for a round that is over, or for another tier, is signed | killed: `test_sf_a_ended_round_never_signs` (wb_safety.h) |
| `signing.c:1934` deleted | `member_all_nonces` | the signing gate's record has no step to belong to | killed: `test_sf_b_gate_explained` (wb_safety.h) |
| `signing.c:1977` deleted | `member_all_nonces` | the signing gate's record leaves out the C7 check | killed: `test_sf_b_gate_explained` (wb_safety.h) |
| `signing.c:1994` deleted | `member_all_nonces` | the signing gate's record leaves out the watch-budget check | killed: `test_sf_b_gate_explained` (wb_safety.h) |
| `signing.c:2000` deleted | `member_all_nonces` | the signing gate's record leaves out the key check | killed: `test_sf_b_gate_explained` (wb_safety.h) |
| `signing.c:2004` deleted | `member_all_nonces` | the signing gate's record leaves out the channel reservation | killed: `test_sf_b_gate_explained` (wb_safety.h) |
| `signing.c:2014` deleted | `member_all_nonces` | the partial signatures are signed under a key that is not the member's entry | killed: `test_sn_member_signs_its_items` (wb_survivors_nights.h) |
| `signing.c:2018` `<` to `<=` | `member_all_nonces` | a member signs an entry from past the last item | killed: `test_sn_member_signs_its_items` (wb_survivors_nights.h) |
| `signing.c:2020` deleted | `member_all_nonces` | an earlier refusal of the signer's hides that the host's nonces were bad | killed: `test_sf_a_unparsable_nonce` (wb_safety.h) |
| `signing.c:2080` `<` to `<=` | `save_signed` | the saved result takes an entry from past the last item | killed: `test_sn_writers_stop_at_the_items` (wb_survivors_nights.h) |
| `signing.c:2081` `>=` to `>` | `save_signed` | nothing | proven |
| `signing.c:2099` `>=` to `>` | `member_result` | a result naming a tier past the last is judged against memory past the tiers | killed: `test_sf_b_member_small_rules` (wb_safety.h) |
| `signing.c:2148` deleted | `member_refuse_ack` | a round whose ack was refused is given up at once: its deadline counts from before | killed: `test_sf_b_member_small_rules` (wb_safety.h) |
| `signing.c:2221` `>=` to `>` | `member_complete` | nothing | proven |
| `signing.c:2241` deleted | `member_complete` | an acked round's first resend comes early | killed: `test_sf_b_member_small_rules` (wb_safety.h) |
| `signing.c:2390` deleted | `host_send_results` | a message of the step lost for want of room, after the results, passes as "no key": the step is released without it | killed: `test_sn_lost_message_fails_the_step` (wb_survivors_nights.h) |
| `signing.c:2540` `==` to `!=` | `host_release_held` | early nonces of the next tier are not taken up, and the round waits for a resend | killed: `test_sf_b_host_nonce_lists` (wb_safety.h) |
| `signing.c:2574` `>=` to `>` | `exact_items` | a list one entry short is read past its end | killed: `test_sf_b_host_nonce_lists` (wb_safety.h) |
| `signing.c:2626` `return 0;` to `return 1;` | `host_nonces_complete` | nothing | proven |
| `signing.c:2718` `<` to `<=` | `excused_before` | memory past the last round is read as a round | killed: `test_sf_b_kept_answers_paced` (wb_safety.h) |
| `signing.c:2803` deleted | `host_message` | a message of the step lost for want of room, after the abort, passes as "no key": the step is released without it | killed: `test_sn_lost_message_fails_the_step` (wb_survivors_nights.h) |
| `signing.c:2854` `&&` to `\|\|` | `kept_message` | a kept round answers nobody, or everybody, whatever the time | killed: `test_sf_b_kept_answers_paced` (wb_safety.h) |
| `signing.c:2854` `<` to `<=` | `kept_message` | a kept round's second answer comes a tick late | killed: `test_sf_b_kept_answers_paced` (wb_safety.h) |
| `signing.c:2854` `+ 1` to `- 1` | `kept_message` | a kept round answers again two ticks late | killed: `test_sf_b_kept_answers_paced` (wb_safety.h) |
| `signing.c:2870` deleted | `kept_message` | a kept failure is answered without its reason and its blamed members | killed: `test_sf_b_kept_answers_paced` (wb_safety.h) |
| `signing.c:2871` `+ 1` to `- 1` | `kept_message` | a kept round's last answer is dated two ticks back: a member can ask for it at every tick | killed: `test_sf_b_kept_answers_paced` (wb_safety.h) |
| `signing.c:2871` deleted | `kept_message` | a kept round answers every message: one member draws a whole result for each | killed: `test_sf_b_kept_answers_paced` (wb_safety.h) |
| `signing.c:2917` `>` to `>=` | `host_begin` | a funding transaction of exactly the ceiling is refused | killed: `test_sf_b_begin_bounds` (wb_safety.h) |
| `signing.c:2917` `\|\|` to `&&` | `host_begin` | one past the ceiling is taken, and every member refuses it | killed: `test_sf_b_begin_bounds` (wb_safety.h) |
| `signing.c:2918` `>=` to `>` | `host_begin` | an attempt is begun at the very end of its budget | killed: `test_sf_b_begin_bounds` (wb_safety.h) |
| `signing.c:2940` deleted | `host_begin` | the host's builder is not told the attempt | killed: `test_sf_b_begin_bounds` (wb_safety.h) |
| `signing.c:2944` deleted | `host_begin` | the definition of an earlier build shows through | killed: `test_sf_b_begin_bounds` (wb_safety.h) |
| `signing.c:2961` deleted | `host_begin` | nothing | proven |
| `signing.c:2964` `==` to `!=` | `host_begin` | nothing | proven |
| `signing.c:2978` deleted | `host_begin` | a round the host's signer refused is not counted | killed: `test_port_refused` (test_signing.c) |
| `signing.c:2984` deleted | `host_begin` | the host's keys stay in memory after its begin until the public call returns | killed: `test_sn_keys_let_go` (wb_survivors_nights.h) |
| `signing.c:3019` deleted | `host_retry` | the retry hook is handed what was on the stack | killed: `test_sf_b_begin_bounds` (wb_safety.h) |
| `signing.c:3021` `==` to `!=` | `host_retry` | a retry that began is reported as not begun (a second outcome), one that did not as begun (none) | killed: `test_sn_saved_finals_are_the_results` (wb_survivors_nights.h) |
| `signing.c:3042` `return 1;` to `return 0;` | `host_tick_due` | a round past its deadline is failed, and the same tick then resends for it | killed: `test_sf_b_one_round_a_step` (wb_safety.h) |
| `signing.c:3079` `<` to `<=` | `host_tick_resend` | nothing | proven |
| `signing.c:3126` deleted | `reset_rounds` | a second start keeps the identifiers of the first | killed: `test_sn_start_forgets` (wb_survivors_nights.h) |
| `signing.c:3127` deleted | `reset_rounds` | a second start keeps the outpoints of the first | killed: `test_sn_start_forgets` (wb_survivors_nights.h) |
| `signing.c:3128` deleted | `reset_rounds` | a second start keeps the states of the first's exposures | killed: `test_sf_a_second_start_marks_nobody` (wb_safety.h) |
| `signing.c:3130` deleted | `reset_rounds` | a second start says records are lost when none are: nothing is ever signed | killed: `test_sn_start_forgets` (wb_survivors_nights.h) |
| `signing.c:3145` `<` to `<=` | `fail_engine` | memory past the last round is wiped as a round | killed: `test_sf_b_walks_past_count` (wb_safety.h) |
| `signing.c:3146` deleted | `fail_engine` | the round being loaded keeps its secrets after an error | killed: `test_sn_pending_wiped` (wb_survivors_nights.h) |
| `signing.c:3148` deleted | `fail_engine` | after an error and a new start no timer is asked for | killed: `test_sn_pending_wiped` (wb_survivors_nights.h) |
| `signing.c:3219` deleted | `replay` | a proposal refused at the start leaves its fields to the next one | killed: `test_sn_replay_fields` (wb_survivors_nights.h) |
| `signing.c:3227` `return 0;` to `return 1;` | `replay` | nothing | proven |
| `signing.c:3239` `return 0;` to `return 1;` | `replay` | a saved start that lists other items than the member's is taken, and the rest of it skipped | killed: `test_sf_a_journal_not_the_round` (wb_safety.h) |
| `signing.c:3266` `>` to `>=` | `replay` | a saved message of exactly the largest size stops the start | killed: `test_sn_replay_fields` (wb_survivors_nights.h) |
| `signing.c:3266` `>=` to `>` | `replay` | a saved exposure of a tier past the last writes past the tiers | killed: `test_sf_a_journal_not_the_round` (wb_safety.h) |
| `signing.c:3266` `\|\|` to `&&` | `replay` | a damaged exposure record is loaded | killed: `test_sf_a_journal_not_the_round` (wb_safety.h) |
| `signing.c:3279` `>=` to `>` | `replay` | nothing | proven |
| `signing.c:3284` `return 0;` to `return 1;` | `replay` | a saved result that does not verify stops the record half read, and the start goes on | killed: `test_sf_a_journal_not_the_round` (wb_safety.h) |
| `signing.c:3294` `return 0;` to `return 1;` | `replay` | a saved signature other than the result's own is passed over | killed: `test_sn_saved_finals_are_the_results` (wb_survivors_nights.h) |
| `signing.c:3323` `<` to `<=` | `replay` | a round of four tiers is refused at the start, or memory past them is read | killed: `test_sn_completed_tiers` (wb_survivors_nights.h) |
| `signing.c:3323` `return 0;` to `return 1;` | `replay` | a round completed with a tier missing loads, half read | killed: `test_sn_completed_tiers` (wb_survivors_nights.h) |
| `signing.c:3337` `\|\|` to `&&` | `replay` | a host's record holding a member's field loads | killed: `test_sn_replay_fields` (wb_survivors_nights.h) |
| `signing.c:3337` `return 0;` to `return 1;` | `replay` | the same, half read | killed: `test_sn_replay_fields` (wb_survivors_nights.h) |
| `signing.c:3346` `<` to `<=` | `replay` | an ack of a participant past the last is taken | killed: `test_sn_replay_fields` (wb_survivors_nights.h) |
| `signing.c:3363` `return 0;` to `return 1;` | `replay` | an unknown end of a round is taken for an end | killed: `test_sf_b_unknown_end_refused` (wb_safety.h) |
| `signing.c:3489` `!=` to `==` | `gz_sign_resume` | the start stops after a round that did nothing, and runs on past one that filled the list | killed: `test_sf_b_one_round_a_step` (wb_safety.h) |
| `signing.c:3525` `\|\|` to `&&` | `gz_sign_init` | a signer given in part, with the key hook, is taken: the half is never used | killed: `test_sf_b_arguments` (wb_safety.h) |
| `signing.c:3526` `\|\|` to `&&` | `gz_sign_init` | missing arguments are followed instead of refused | killed: `test_sf_b_arguments` (wb_safety.h) |
| `signing.c:3537` deleted | `gz_sign_init` | nothing | proven |
| `signing.c:3567` `\|\|` to `&&` | `funding_deadline` | a host, or a member with the deadline off, abandons acked rounds | killed: `test_sf_a_deadline_gives_up_only_unfunded` (wb_safety.h) |
| `signing.c:3577` `<` to `<=` | `funding_deadline` | memory past the last exposure is read as one | killed: `test_sf_b_walks_past_count` (wb_safety.h) |
| `signing.c:3579` `\|\|` to `&&` | `funding_deadline` | every exposure, whatever its state, is abandoned past the tip | killed: `test_sf_a_deadline_gives_up_only_unfunded` (wb_safety.h) |
| `signing.c:3624` deleted | `tick` | one tick abandons or fails several rounds: its records can outgrow the step | killed: `test_sf_b_one_round_a_step` (wb_safety.h) |
| `signing.c:3641` `<` to `<=` | `tick` | nothing | proven |
| `signing.c:3668` deleted | `gz_sign_handle` | after an error the list's length is what was on the stack | killed: `test_sf_a_failed_step_hands_out_nothing` (wb_safety.h) |
| `signing.c:3703` deleted | `gz_sign_begin` | nothing | proven |
| `signing.c:3705` deleted | `gz_sign_begin` | the host's keys stay in memory after a begin | killed: `test_sn_keys_let_go` (wb_survivors_nights.h) |
| `signing.c:3734` `\|\|` to `&&` | `gz_sign_cancel` | a missing argument is followed instead of refused | killed: `test_sf_b_arguments` (wb_safety.h) |
| `signing.c:3752` deleted | `gz_sign_cancel` | keys stay in memory after a cancel | killed: `test_sn_keys_let_go` (wb_survivors_nights.h) |
| `signing.c:3764` `\|\|` to `&&` | `gz_sign_member_left` | a missing argument is followed instead of refused | killed: `test_sf_b_arguments` (wb_safety.h) |
| `signing.c:3777` deleted | `gz_sign_member_left` | keys stay in memory after a member left | killed: `test_sn_keys_let_go` (wb_survivors_nights.h) |
| `signing.c:3787` `\|\|` to `&&` | `gz_sign_commit0_stored` | a missing argument is followed instead of refused | killed: `test_sf_b_arguments` (wb_safety.h) |
| `signing.c:3789` `\|\|` to `&&` | `gz_sign_commit0_stored` | no active round is followed instead of passed over | killed: `test_sf_b_arguments` (wb_safety.h) |
| `signing.c:3852` deleted | `abandon_stale` | an abandoned exposure is saved without its reason | killed: `test_sf_b_walks_past_count` (wb_safety.h) |
| `signing.c:3853` deleted | `abandon_stale` | nothing | proven |
| `signing.c:3859` `\|\|` to `&&` | `gz_sign_drop_scope` | a host's rounds are dropped with a member's stale scope | killed: `test_sf_b_arguments` (wb_safety.h) |
| `signing.c:3880` `\|\|` to `&&` | `gz_sign_drop_scope` | a dropped running round's exposure stays running for ever | killed: `test_sn_dropped_round_abandoned` (wb_survivors_nights.h) |
| `signing.c:3881` `<` to `<=` | `gz_sign_drop_scope` | memory past the last exposure is read as one | killed: `test_sf_b_walks_past_count` (wb_safety.h) |
| `signing.c:3886` deleted | `gz_sign_drop_scope` | the dropped round's nonces are cleared without the signer being told | killed: `test_sf_a_dropped_round_closed_in_signer` (wb_safety.h) |
| `signing.c:3961` `\|\|` to `&&` | `gz_sign_resolve` | a missing argument is followed instead of refused | killed: `test_sf_b_arguments` (wb_safety.h) |
| `signing.c:4013` `<` to `<=` | `gz_sign_archive_scope` | memory past the last exposure is read as one | killed: `test_sf_b_walks_past_count` (wb_safety.h) |
| `signing.c:4016` `\|\|` to `&&` | `gz_sign_archive_scope` | an exposure of another lobby, or archived already, is archived | killed: `test_sf_b_walks_past_count` (wb_safety.h) |
| `signing.c:4047` `>` to `>=` | `gz_sign_latest` | nothing | proven |
| `signing.c:4053` `<` to `<=` | `gz_sign_wipe` | memory past the last round is wiped as a round | killed: `test_sf_b_walks_past_count` (wb_safety.h) |
| `signing.c:4054` deleted | `gz_sign_wipe` | the round being loaded keeps its secrets after the engine is wiped | killed: `test_sn_pending_wiped` (wb_survivors_nights.h) |

The tool prints a proven survivor as `TRIAGED`, by a key that holds while the line's code does (`docs/TESTING.md`, "Guarded triage"). Three of its proofs are of `GZ_SIGN_DECLASSIFY` marks (324, 1346 and the earlier 1350), which are no code outside the constant-time build, and the tool does not build that one. Each was run there too: without 1350 `test_signing_ctime` fails; without 324 or 1346 it passes, for the reasons in their proofs. The rows **memory-tested** and **memory-only** of the table above are not in the tool's list: they still print `SURVIVOR`.
