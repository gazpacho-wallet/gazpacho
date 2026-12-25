# The signing tool's surviving mutants on main

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.

Written 2026-12-25 (job sigsurv); every equivalent re-checked in the fix round on reviews a and b (below). Names, lines and line numbers are as on main 2a71ea87 (the PR's base); lines move when the engine changes. Sources: the nightly deep checks' signing shards on main, runs 50285336584 (2026-12-18, commit b27df777, the shards that finished), 50807331109 (2026-12-21, 384761d7) and 51585885193 (2026-12-24, d9cbcc75), plus this job's own runs of the tool on today's main (`tools/signing-mutants.py mutants --names`).

## The night of 2026-12-24

The run's summary counts 116 survivors (96 in `signing.c`, 12 in `sign_tx.c`, 8 in `round_msg.c`). Those are the SURVIVOR lines of the three signing shards that finished: 10, 11 and 12 of 16, with 32, 41 and 43 survivors in 236, 283 and 326 minutes. Shards 13 and 14 hit the run's deadline after 118 and 79 minutes. Before they stopped they printed 33 more survivors (24 and 9), which the summary does not count. That makes 149 in all (129, 12, 8), and every one is listed below under its name on main. The other 11 signing shards did not run that night.

## Mapping to main

The 2026-12-24 nightly ran before #211 (DG-2, the explanation records) was merged. #211 changed 147 lines of `signing.c`, so the nightly's `signing.c` line numbers do not name today's mutants. `sign_tx.c` and `round_msg.c` are unchanged. Each night's mutant was mapped to today's mutant with the same line text and the same mutation (difflib over the file's lines). One old survivor's line changed under #211 (old 1670, `&&` → `||`), so it has no mutant on main. #211's new lines give 51 mutants that no night ran. No mutant has a killed verdict in one night and a survived verdict in another.

On main the tool makes 2781 mutants: `signing.c` 2271, `round_msg.c` 291, `sign_tx.c` 219. 955 of them were never run by any night (shards that timed out), and this job runs them in batches (see "Still to run").

## #211's explanation records

None of the nightly's `signing.c` survivors (the summary's 96, or all 129) lies in a line #211 added or changed. #211 merged after the run, and on main no survivor's line holds a rule code, a trace or a diagnostic call. One survivor is in a reason-code line: 892 (`exposed[i].why = 0` deleted, when a slot is freed). It is listed below under its class. So there is nothing to split between API-contract reasons and cosmetic ones: the reason codes the tests below assert (`GZ_SIGN_WHY_*` from `check_def`) are API contract, and no survivor was triaged as cosmetic.

## Classes

- **killed**: a test added here kills it (named: test, function). Each was checked by building the mutant (`GZ_MUTATION_BUILD`) and running the named test, and each assertion carries `/* Kills NAME. */`.
- **equivalent**: no input can tell the mutant from the original (return code, reason code, bytes sent or saved, state a caller reads, what a hook is passed, memory safety). Each proof names its line. In the fix round every equivalent was run again as a mutant against the branch's signing tests (Release, and ASan+UBSan) and its proof re-read by two independent reads; the rows that moved are listed under "Fix round 1".
- **memory-only** (D-sigsurv-3): the mutant reads or writes one entry past a count (or past an array at its ceiling) and changes no outcome. The entry past the count is zero, because definitions and tables are cleared before use, and the loop body skips a zero entry. Only ASan or valgrind sees it, and the mutation build runs neither. These are not claimed equivalent.
- **memory-tested**: a memory-only mutant now killed by a test run under ASan+UBSan (`GZ_SANITIZE=ON`), or for an uninitialised read under clang MSan; the sanitizer's report is named. The mutation build itself runs no sanitizer, so these need the ASan subset (D-sigsurv-8).
- **open**: not classified. The only open rows are the three proposed for the owner (see below and the PR body).
- **unreachable**: the line checks a library result that fails only on arguments the engine never passes. Keep it: the checklist requires checking the library's results.
- **dead code**: the mutated value is never read. A follow-up can delete it.
- No survivor so far shows a defect in the original code.
- `gz_sign_handle`'s final key wipe (3605): every exit path wipes; the delete is killed by `test_sv_handle_wipes`, which puts real keys in the work area before each event and reads it back after the call.
- Rows left **open** with "proposed for the owner" are listed with their reasons in the PR body; they are not triaged.
- `gz_sign_holds_scope` (D-sigsurv-5): the code is right; its header comment is corrected and the behaviour pinned (`test_sv_holds_scope`).

A name is the tool's own (`FILE:LINE OP`). The tool's triage list has no form for these names yet (D-sigsurv-1), so the proofs live here, and no runner reads this file.


## Fix round 1 (reviews a and b of the PR)

The reviews found "equivalent" verdicts that were wrong. Every one of the 119 was then run again as a mutant against the branch's signing tests (`test_signing_wb` survivors and main sections, `test_round_msg`, `test_close_round`, `test_signing` g2), in Release and under ASan+UBSan, and every proof re-read against the code by two independent reads. Rows marked **(r1)** in the table moved in this round; their old class is given in brackets.

**30 of the 119 equivalents moved** (26 to killed, 4 to memory-tested); also 1 open to memory-tested; the proofs of the other 89 were rewritten (each names its line).

- `signing.c:3146 return 0;->return 1;` (was equivalent, now **killed**): test_signing_wb test_sv_replay_other_started_same_batch (wb_survivors_review.h:34): sv_restart_with(&h, 1, l, k) == GZ_ERR_CORRUPT
- `signing.c:493 >=->>` (was equivalent, now **killed**): test_signing_wb test_sv_definition_tier_first (wb_survivors_review.h:74): check_def(e, &d, &scratch) == GZ_SIGN_WHY_INVALID_ROUND
- `signing.c:213 !(?=[a-z(])->` (was equivalent, now **killed**): test_signing_wb test_sv_needs_tick (wb_survivors.h:552): needs_tick(e) == 1
- `signing.c:2877 delete` (was equivalent, now **killed**): test_signing_wb test_sv_host_build_inputs (wb_survivors_review.h:120): sv_hin.clean == sv_hin.calls
- `signing.c:2869 delete` (was equivalent, now **killed**): test_signing_wb test_sv_host_build_inputs (wb_survivors_review.h:120): sv_hin.clean == sv_hin.calls
- `signing.c:3078 delete` (was equivalent, now **killed**): test_signing_wb test_sv_resume_checks (wb_survivors.h:2644): sv_work_clear(e)
- `signing.c:2791 (?<![<>=!-])<(?![<=])-><=` (was equivalent, now **memory-tested**): test_signing_wb test_sv_kept_at_ceilings, under ASan+UBSan: index 65 out of bounds for type 'gz_tree_participant_t [65]'
- `signing.c:2340 (?<![<>=!-])<(?![<=])-><=` (was equivalent, now **memory-tested**): test_signing_wb test_sv_kept_at_ceilings, under ASan+UBSan: index 4 out of bounds for type 'uint8_t [4]'
- `signing.c:2048 (?<![<>=!-])<(?![<=])-><=` (was equivalent, now **memory-tested**): test_signing_wb test_sv_member_result_tier_past, under ASan+UBSan: index 4 out of bounds for type 'uint8_t [4]'
- `signing.c:3222 >=->>` (was equivalent, now **memory-tested**): test_signing_wb test_sv_replay_signed_index_past, under ASan+UBSan: index 512 out of bounds for type 'gz_sign_item_t [512]'
- `signing.c:2792 (?<![<>=!-])<(?![<=])-><=` (was open, now **memory-tested**): test_signing_wb test_sv_kept_at_ceilings, under ASan+UBSan: index 512 out of bounds for type 'uint8_t [512]'
- `signing.c:293 delete` (was equivalent, now **killed**): test_signing_wb test_sv_handle_wipes (wb_survivors.h:1515): r != NULL && sv_work_clear(e0) && sv_work_clear(e1)
- `signing.c:294 delete` (was equivalent, now **killed**): test_signing_wb test_sv_handle_wipes (wb_survivors.h:1515): r != NULL && sv_work_clear(e0) && sv_work_clear(e1)
- `signing.c:295 delete` (was equivalent, now **killed**): test_signing_wb test_sv_load_begin_resets (wb_survivors.h:960): sv_keys_clear(e) && all_zero(e->work_ckey, 33)
- `signing.c:309 delete` (was equivalent, now **killed**): test_signing_wb test_sv_take_keys_fresh (wb_survivors_review.h:348): e0->keys_port == 0
- `signing.c:1312 delete` (was equivalent, now **killed**): test_signing_ctime (signing_ctime, valgrind memcheck on the Debug build): with the mark deleted, the branch on nonce_gen's result is reported as depending on secret data (it is the ctime job, which the mutation tool does not run)
- `signing.c:1527 &&->||` (was equivalent, now **killed**): test_signing_wb test_sv_hold_keys_held (wb_survivors_review.h:385): hold_keys(e0, r, 0, &took) == 1 && took == 1 && sv_key_calls == 4 && e0->keys_held == KEYS_CONTRIBUTION
- `signing.c:1527 \|\|->&&` (was equivalent, now **killed**): test_signing_wb test_sv_hold_keys_held (wb_survivors_review.h:377): hold_keys(e0, r, 1, &took) == 1 && took == 0
- `signing.c:1527 !(?=[a-z(])->` (was equivalent, now **killed**): test_signing_wb test_sv_hold_keys_held (wb_survivors_review.h:380): hold_keys(e0, r, 0, &took) == 1 && took == 0 && sv_key_calls == 2 && e0->keys_held == KEYS_CONTRIBUTION
- `signing.c:2504 delete` (was equivalent, now **killed**): test_signing_wb test_sv_combine_drops_keys (wb_survivors_review.h:412): sv_work_clear(e0)
- `signing.c:2809 delete` (was equivalent, now **killed**): test_signing_wb test_sv_kept_at_ceilings (wb_survivors_review.h:227): all_zero(&e0->pending, sizeof e0->pending)
- `signing.c:891 delete` (was equivalent, now **killed**): test_signing_wb test_sv_exposure_again_resets (wb_survivors_review.h:542): e->exposed[0].state == GZ_SIGN_ROUND_FREE
- `signing.c:892 delete` (was equivalent, now **killed**): test_signing_wb test_sv_exposure_again_resets (wb_survivors_review.h:543): e->exposed[0].why == 0 && e->exposed[0].ticks == 0
- `signing.c:1834 return 0;->return 1;` (was equivalent, now **killed**): test_signing_wb test_sv_release_and_exposure (wb_survivors.h:1714): em.st == GZ_ERR_ARGUMENT && list.count == 0 && e->n_exposures == n0
- `signing.c:1188 (?<![<>=!-])<(?![<=])-><=` (was equivalent, now **killed**): test_signing_wb test_sv_load_counts_named_tiers (wb_survivors_review.h:329): sv_last_abort(&h, 1) == (int)gz_sign_reason(GZ_SIGN_WHY_CAPACITY, 0)
- `signing.c:1215 \|\|->&&` (was equivalent, now **killed**): test_close_round test_sv_close_c10_outpoint_whole (test_close_round.c:1045): last_abort(&h, 1) != 6 && e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 1
- `signing.c:2902 delete` (was equivalent, now **killed**): test_signing_wb test_sv_host_begin_readback_refused (wb_survivors_review.h:437): sv_work_clear(e0)
- `signing.c:3149 \|\|->&&` (was equivalent, now **killed**): test_signing_wb test_sv_replay_zero_id (wb_survivors_review.h:488): sv_restart_with(&h, 1, l, (size_t)ms0 + 1) == GZ_ERR_CORRUPT
- `signing.c:3232 &&->||` (was equivalent, now **killed**): test_signing_wb test_sv_replay_signed_after_complete (wb_survivors_review.h:521): h_find(&h, 1, id) && h_find(&h, 1, id)->state == GZ_SIGN_ROUND_COMPLETE
- `signing.c:2901 delete` (was equivalent, now **killed**): test_signing_wb test_sv_host_begin_readback_refused (wb_survivors_review.h:438): gz_sign_latest(e0) == NULL && all_zero(&e0->pending, sizeof e0->pending)
- `signing.c:3748 delete` (was equivalent, now **killed**): test_signing_wb test_sv_drop_scope_close_only (wb_survivors_review.h:571): e->exposed[0].state == GZ_SIGN_ROUND_UNFINISHED

## Totals

420 survivors on main; dead-code 2, equivalent 89, killed 288, memory-tested 37, open 2, unreachable 2

## Still to run

- 902 of the 955 mutants no night ran have not been run on main yet (this job ran 53).
- 185 of the 185 survivors seen only on 2026-12-18 (older code) have not been rerun on main yet; until then they are listed above as survivors.
- Both lists go to GitHub's runners with `tools/signing-mutants.py mutants --names FILE` (D-sigsurv-6).

## One-past reads inside the same struct (D-sigsurv-8 (d)): every site

A loop one entry past its count, where the entry past it is still inside the engine's struct, so no sanitizer sees it. Each is tested by making the bytes past the count read as a matching entry (with a control that counts it), so the wrong read changes the outcome:

- `signing.c:660` (add_known / the known table's walk): the place past n_known made to read as the identifier; (batch 1).
- `signing.c:1429` (round_all_nonces over items[]): items[n_items] made to read as an item; (batch 1).
- `signing.c:900` (exposure_meta over exposed[]): the place past n_exposures holding the round's identifier; test_sv_slots_one_too_far.
- `signing.c:933` (unresolved over rounds[]): rounds[GZ_SIGN_MAX_ROUNDS] (the host's kept area) as a Complete round; test_sv_slots_one_too_far.
- `signing.c:1025` (h11_refuses over rounds[]): rounds[GZ_SIGN_MAX_ROUNDS] as a Complete round of the lobby; test_sv_slots_one_too_far.
- `signing.c:1037` (h11_refuses over exposed[]): the place past n_exposures as an entry of the lobby; test_sv_slots_one_too_far.
- `signing.c:527` (check_def's parent search over items[] and its txid cache): items[n_items] holding a real parent, its id still cached; test_sv_parent_past_count.
- `signing.c:1898` (member_all_nonces over items[]): items[n_items] as a copy of an own item, its nonces signed for that index; test_sv_all_nonces_index_past.
- `signing.c:2368` (may_have_released over tier_state[]): tier_state[n_tiers] as "signed"; test_sv_release_and_exposure.
- `signing.c:1162` (load_round's close prior list over rounds[]): rounds[GZ_SIGN_MAX_ROUNDS] as an earlier close attempt; test_sv_close_prior_bounds.
- `signing.c:1169` (load_round's unheld close attempts over exposed[]): the place past n_exposures as an unheld attempt; test_sv_close_prior_bounds.
- `signing.c:1205` (load_round's close C10 guard over rounds[]): rounds[GZ_SIGN_MAX_ROUNDS] as an Unfinished creation on the close's outpoint; test_sv_close_c10_slots.
- `signing.c:1237` (load_round's C7 nonce-step check over rounds[]): rounds[GZ_SIGN_MAX_ROUNDS] as an Active round with another tree; test_sv_c7_nonce_step_rounds.
- `signing.c:1070` (lobby_abandoned over rounds[]): rounds[GZ_SIGN_MAX_ROUNDS] as an Abandoned round of the lobby; test_sv_past_items_and_slots.
- `signing.c:1075` (lobby_abandoned over exposed[]): the place past n_exposures as an Abandoned entry of the lobby; test_sv_past_items_and_slots.
- `signing.c:1212` (load_round's close C10 guard over exposed[]): the place past n_exposures as an Unfinished creation entry on the close's outpoint; test_sv_close_c10_slots.
- `signing.c:1417` (build_abort's per-item list over items[]): items[n_items] as an own item of the tier, the buffer ending where the list ends; test_sv_past_items_and_slots.
- `signing.c:1626` (member_begin_tier's nonces over items[]): items[n_items] as an own item of the next tier; test_sv_past_items_and_slots.
- `signing.c:2007` (check_result over items[]): items[n_items] as a copy of an own item, the result re-signed by the host; test_sv_result_index_past.
- `signing.c:3379` (gz_sign_resume over exposed[]): the place past n_exposures marked as a held round's entry; test_sv_resume_checks.
- `signing.c:3468` (unfinished_due over exposed[]): the place past n_exposures read as a due Unfinished entry; test_sv_unfinished_due.
- `signing.c:3739` (gz_sign_drop_scope over rounds[]): rounds[MAX] (the kept area) read as an Active round of the scope; test_sv_scope_calls.
- `signing.c:3767` (gz_sign_drop_scope over exposed[]): the place past n_exposures read as an entry of the dropped scope; test_sv_scope_calls.
- `signing.c:3796` (gz_sign_partials_out over exposed[]): the place past n_exposures read as an entry with partials out; test_sv_scope_calls.
- `signing.c:3718` (gz_sign_forget_scope over kept[]): kept[MAX] (the known table) read as a kept round of the scope; test_sv_scope_calls.
- `signing.c:3778` (gz_sign_forget_kept_unless over kept[]): kept[MAX] (the known table) read as a kept round; test_sv_scope_calls.
- `signing.c:3825` (gz_sign_holds_scope over kept[]): kept[MAX] (the known table) read as a kept round of the scope; test_sv_scope_calls.
- `signing.c:3325` (replay of round_archived): the 32 bytes past the record's last identifier read as the round's; test_sv_replay_archived.
- `signing.c:2799` (kept_message over tier_state[]): a tier past n_tiers marked done in the kept entry; test_sv_kept_answers.
- `signing.c:2319` (members_missing over items[]): items[n_items] made to read as an item of member 1 with an empty slot; test_sv_blame_and_missing.
- `signing.c:2675` (abort_blame over rounds[]): rounds[MAX] (the kept area) read as a round of the same funding output left at a host restart; test_sv_blame_and_missing.
- `signing.c:3683` (gz_sign_member_left over participants[]): participants[n_participants] holding member 1's key; test_sv_member_left_past.

## The table

"survived in": the nights (12-18, 12-21, 12-24) and this job's run on main ("here") whose run of the mutant survived.

| # | file:line | mutation | function | survived in | class | killing test, or proof |
|---|---|---|---|---|---|---|
| 1 | signing.c:187 | `<` → `<=` | emit_send_r | 12-18,12-21 | equivalent (r1: proof rewritten) | signing.c:187: every length that reaches it is 0 or a message the engine encoded or restored through saved_msg, each carrying at least its 34-byte round-id record after the 38-byte header: len == 38 never occurs. |
| 2 | signing.c:213 | remove `!` | needs_tick | 12-18,12-21,12-24 | killed (r1; was equivalent) | test_signing_wb test_sv_needs_tick (wb_survivors.h:552): needs_tick(e) == 1 |
| 3 | signing.c:214 | `==` → `!=` | needs_tick | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_needs_tick: 1 with a member exposure unsettled, 0 when none |
| 4 | signing.c:214 | `return 1;` → `return 0;` | needs_tick | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_needs_tick: 1 with a member exposure unsettled |
| 5 | signing.c:293 | delete statement | drop_keys | 12-18 | killed (r1; was equivalent) | test_signing_wb test_sv_handle_wipes (wb_survivors.h:1515): r != NULL && sv_work_clear(e0) && sv_work_clear(e1) |
| 6 | signing.c:294 | delete statement | drop_keys | 12-18 | killed (r1; was equivalent) | test_signing_wb test_sv_handle_wipes (wb_survivors.h:1515): r != NULL && sv_work_clear(e0) && sv_work_clear(e1) |
| 7 | signing.c:295 | delete statement | drop_keys | 12-18 | killed (r1; was equivalent) | test_signing_wb test_sv_load_begin_resets (wb_survivors.h:960): sv_keys_clear(e) && all_zero(e->work_ckey, 33) |
| 8 | signing.c:309 | delete statement | take_keys | 12-18,12-21 | killed (r1; was equivalent) | test_signing_wb test_sv_take_keys_fresh (wb_survivors_review.h:348): e0->keys_port == 0 |
| 9 | signing.c:358 | `return 0;` → `return 1;` | signed_by | 12-18 | killed | test_signing_wb test_sv_signed_envelope: a message without record 240 is signed by no one |
| 10 | signing.c:385 | `return 0;` → `return 1;` | sign_env | 12-21,12-24 | killed | test_signing_wb test_sv_signed_envelope: no key from the hook: no signature, nothing to send |
| 11 | signing.c:401 | `return 0;` → `return 1;` | msg_end_signed | 12-18 | killed | test_signing_wb test_sv_signed_envelope: a message the writer could not hold: nothing to send |
| 12 | signing.c:419 | `>=` → `>` | gz_sign_item_set_tx | 12-21,12-24 | killed | test_signing_wb test_sv_round_id_spent: gz_sign_item_set_tx refuses an index past the items, nothing written |
| 13 | signing.c:422 | delete statement | gz_sign_item_set_tx | 12-18 | killed | test_sv_set_tx_refused_empties |
| 14 | signing.c:423 | delete statement | gz_sign_item_set_tx | 12-18 | killed | test_sv_set_tx_refused_empties |
| 15 | signing.c:453 | `\|\|` → `&&` | check_def | 12-21,12-24 | killed | test_signing_wb test_sv_definition: 1 and 0 participants refused before the position is set |
| 16 | signing.c:454 | `\|\|` → `&&` | check_def | 12-21,12-24 | killed | test_signing_wb test_sv_definition: 0 and MAX+1 tiers refused |
| 17 | signing.c:465 | `+ 1` → `- 1` | check_def | 12-21 | killed | test_signing_wb test_sv_definition: a contribution key equal to the next participant's factory key refused |
| 18 | signing.c:493 | `>=` → `>` | check_def | 12-21,12-24 | killed (r1; was equivalent) | test_signing_wb test_sv_definition_tier_first (wb_survivors_review.h:74): check_def(e, &d, &scratch) == GZ_SIGN_WHY_INVALID_ROUND |
| 19 | signing.c:496 | `\|\|` → `&&` | check_def | 12-18 | memory-tested | test_signing_wb test_sv_definition under ASan+UBSan: an item of 66 signers is refused before its signer list is read past its array |
| 20 | signing.c:498 | `>=` → `>` | check_def | 12-21 | memory-tested | test_signing_wb test_sv_signer_ceiling under ASan+UBSan: a signer index of 65 is refused before it indexes the participants |
| 21 | signing.c:515 | `\|\|` → `&&` | check_def | 12-21,12-24 | killed | test_signing_wb test_sv_definition: a spent or funding script whose second byte is not 0x20 refused |
| 22 | signing.c:527 | `<` → `<=` | check_def | 12-18 | killed | test_sv_parent_past_count (parent moved past the count, its id still cached) |
| 23 | signing.c:528 | `\|\|` → `&&` | check_def | 12-21 | equivalent (r1: proof rewritten) | signing.c:528 parses as (j == i && !txok[j]) \|\| !same: item i parsed at 508, so j == i differs only if an item's txid equals the txid it spends (a hash cycle); for j != i a stale work_txid[j] leads only to the re-parse at 529, which fails and continues. |
| 24 | signing.c:542 | `\|\|` → `&&` | check_def | 12-18 | killed | test_signing_wb test_sv_definition: a definition with a tier holding no item is refused |
| 25 | signing.c:567 | delete statement | hash_items | 12-21,12-24 | killed | test_signing_wb test_sv_round_id_spent: an item that does not parse hashes the zero outpoint, not the item before it's |
| 26 | signing.c:630 | `>` → `>=` | keep_clock | 12-18 | equivalent (r1: proof rewritten) | signing.c:630: with m == keep_mono it adds 0. |
| 27 | signing.c:630 | `&&` → `\|\|` | keep_clock | 12-18 | killed | test_signing_wb test_sv_keep_clock_and_inputs: the keep clock's first reading is the wall time, never the monotonic clock's value |
| 28 | signing.c:632 | delete statement | keep_clock | 12-18 | killed | test_signing_wb test_sv_keep_clock_and_inputs: after the first reading the monotonic progress counts while the wall clock stands still |
| 29 | signing.c:633 | `>` → `>=` | keep_clock | 12-18 | equivalent (r1: proof rewritten) | signing.c:633: with w == keep_now the assignment changes nothing. |
| 30 | signing.c:650 | delete statement | filter_positions | 12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:650 is (void)e;: no effect. |
| 31 | signing.c:652 | `<` → `<=` | filter_positions | 12-21,12-24 | memory-tested | test_close_round (ASan+UBSan build): runtime error: index 32 out of bounds for type 'uint8_t [32]' |
| 32 | signing.c:659 | `<` → `<=` | known_exactly | 12-18 | equivalent (r1: proof rewritten) | signing.c:659: with n_known == GZ_SIGN_MAX_KNOWN both arms give the same value. |
| 33 | signing.c:660 | `<` → `<=` | known_exactly | 12-18 | killed | test_signing_wb test_sv_ceilings: with the exact list full, an identifier equal to the bytes just past the list is not known exactly (never a false yes) |
| 34 | signing.c:681 | `<` → `<=` | add_known | 12-21,12-24 | memory-tested | test_close_round (ASan+UBSan build): runtime error: index 10 out of bounds for type 'uint32_t [10]' |
| 35 | signing.c:688 | `\|\|` → `&&` | settled | 12-18 | killed | test_sv_evict_settled_states |
| 36 | signing.c:727 | `\|\|` → `&&` | port_open | 12-21,12-24 | killed | test_sv_port_open_answers |
| 37 | signing.c:743 | `<` → `<=` | keep_exposed_state | 12-18 | memory-tested | test_signing_wb test_sv_loops_at_ceilings (b) under ASan+UBSan: keep_exposed_state with 4096 entries reads none past the table |
| 38 | signing.c:753 | `<` → `<=` | exposed_of | 12-18 | memory-tested | test_signing_wb test_sv_loops_at_ceilings (b) under ASan+UBSan: exposed_of with 4096 entries reads none past the table |
| 39 | signing.c:770 | delete statement | drop_exposure | 12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:770: gz_tree_exposure_t (32+4+32, no padding) is rewritten whole by add_exposure when the place is reused, and every reader (also gz_sign_exposures, which hands out the count) stays below n_exposures. |
| 40 | signing.c:771 | delete statement | drop_exposure | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_exposure_place: a new exposure entry carries no stale save-at-resume mark |
| 41 | signing.c:777 | `<` → `<=` | evicted | 12-18,12-21,12-24 | memory-tested | test_signing_wb test_sv_ceilings under ASan+UBSan: evicted() with 4096 exposures reads none past the table |
| 42 | signing.c:778 | `&&` → `\|\|` | evicted | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_evicted: only a settled entry of another round is evicted |
| 43 | signing.c:790 | `<` → `<=` | keep_round | 12-18 | killed | test_signing_wb test_sv_ceilings: with every kept place used, the oldest kept round is the one replaced |
| 44 | signing.c:793 | `<` → `<=` | keep_round | 12-18 | equivalent (r1: proof rewritten) | signing.c:793: kept seqs are copies of distinct round seqs (a round is kept at most once; next_seq resets only in reset_rounds, which clears kept[] too). |
| 45 | signing.c:795 | delete statement | keep_round | 12-18 | killed | test_signing_wb test_sv_ceilings: a kept round of a full round keeps its answered, acked and excused sets, tiers done and item signers |
| 46 | signing.c:802 | `<` → `<=` | keep_round | 12-18,12-21,12-24 | memory-tested | test_signing_wb test_sv_ceilings under ASan+UBSan: keep_round of a round at every ceiling reads no entry past its array |
| 47 | signing.c:803 | `<` → `<=` | keep_round | 12-18,12-21,12-24 | memory-tested | test_signing_wb test_sv_ceilings under ASan+UBSan: keep_round of a round at every ceiling reads no entry past its array |
| 48 | signing.c:805 | `<` → `<=` | keep_round | 12-18,12-21,12-24 | memory-tested | test_signing_wb test_sv_ceilings under ASan+UBSan: keep_round of a round at every ceiling reads no entry past its array |
| 49 | signing.c:806 | delete statement | keep_round | 12-18 | killed | test_signing_wb test_sv_ceilings: a kept round keeps every item's tier, the last at the last tier |
| 50 | signing.c:807 | `<` → `<=` | keep_round | 12-18 | memory-tested | test_signing_wb test_sv_ceilings under ASan+UBSan: keep_round of a round at every ceiling reads no entry past its array |
| 51 | signing.c:822 | `<` → `<=` | take_slot | 12-21 | equivalent (r1: proof rewritten) | signing.c:822: slot rounds have distinct seqs (load_round's ++next_seq, zeroed only by reset_rounds with every slot), so < and <= pick the same round. |
| 52 | signing.c:823 | delete statement | take_slot | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_take_slot: every slot running, a new round gets no slot and nothing is pushed out |
| 53 | signing.c:825 | `<` → `<=` | take_slot | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:825 is reached only on a settled() tie, and the seqs it compares are distinct (row above). |
| 54 | signing.c:835 | `==` → `!=` | take_slot | 12-21,12-24 | killed | test_signing_wb test_sv_take_slot: a host keeps an evicted round only if Complete, Done or Failed, never a running one |
| 55 | signing.c:837 | delete statement | take_slot | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_take_slot: the slot taken from an evicted round comes back cleared (Free); adopt overwrites it whole, so in the engine the memset is a defence only |
| 56 | signing.c:846 | delete statement | adopt | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:846: the copy left in pending has sg_handle 0 (port_open runs on the slot after adopt) and every reader clears pending first (load_round 1116, kept_message 2787, host_begin 2881, gz_sign_begin 3624). |
| 57 | signing.c:889 | `>` → `>=` | add_exposure | 12-21 | equivalent (r1: proof rewritten) | signing.c:889: with n_fin == GZ_SIGN_FUND_INPUTS_KEPT both arms are equal. |
| 58 | signing.c:891 | delete statement | add_exposure | 12-18,12-21,12-24 | killed (r1; was equivalent) | test_signing_wb test_sv_exposure_again_resets (wb_survivors_review.h:542): e->exposed[0].state == GZ_SIGN_ROUND_FREE |
| 59 | signing.c:892 | delete statement | add_exposure | 12-18,12-21,12-24 | killed (r1; was equivalent) | test_signing_wb test_sv_exposure_again_resets (wb_survivors_review.h:543): e->exposed[0].why == 0 && e->exposed[0].ticks == 0 |
| 60 | signing.c:900 | `<` → `<=` | exposure_meta | 12-18 | killed | test_signing_wb test_sv_slots_one_too_far: a round's lobby and time are not written to a place past the exposure count holding its identifier |
| 61 | signing.c:903 | `<` → `<=` | exposure_meta | 12-18 | equivalent (r1: proof rewritten) | signing.c:903: with since_ms == x->since_ms the assignment changes nothing. |
| 62 | signing.c:923 | `<` → `<=` | exposure_room | 12-21 | memory-tested | test_signing_wb test_sv_loops_at_ceilings (b) under ASan+UBSan: exposure_room with 4096 entries reads none past the table |
| 63 | signing.c:933 | `<` → `<=` | unresolved | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_slots_one_too_far: the bytes past the slot array, made to read as a Complete round, are not listed unresolved |
| 64 | signing.c:938 | delete statement | unresolved | 12-18 | killed | test_signing_wb test_sv_build_inputs: each unresolved outpoint is written whole (stale bytes in the list before the call) |
| 65 | signing.c:943 | `<` → `<=` | unresolved | 12-18 | memory-tested | test_signing_wb test_sv_loops_at_ceilings (b) under ASan+UBSan: unresolved() with 4096 entries reads none past the table |
| 66 | signing.c:957 | `<` → `<=` | nonce_deadline | 12-21 | equivalent (r1: proof rewritten) | signing.c:957: t == 1 is set to 1. |
| 67 | signing.c:959 | `>` → `>=` | nonce_deadline | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:959: t == 0xffffffff gives 0xffffffff either way. |
| 68 | signing.c:965 | delete statement | link_to | 12-18,12-21,12-24 | killed | test_sv_link_to: a link filled before holds this party's key after link_to |
| 69 | signing.c:978 | `<` → `<=` | shares_input | 12-18 | killed | test_signing_wb test_sv_keep_clock_and_inputs: H11's shared input counts only the first n inputs of the entry |
| 70 | signing.c:979 | `<` → `<=` | shares_input | 12-18 | killed | test_signing_wb test_sv_keep_clock_and_inputs: H11's shared input counts only the round's first n_fin inputs |
| 71 | signing.c:1025 | `<` → `<=` | h11_refuses | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_slots_one_too_far: the bytes past the slot array, made to read as a round of the same lobby on the same funding transaction, do not make H11 refuse (the same round in a slot does) |
| 72 | signing.c:1037 | `<` → `<=` | h11_refuses | 12-21,12-24 | killed | test_signing_wb test_sv_slots_one_too_far: the place just past the exposure count, made to read as an entry of the same lobby on the same funding transaction, does not make H11 refuse (counted, it does) |
| 73 | signing.c:1041 | `\|\|` → `&&` | h11_refuses | 12-18,12-21,12-24 | killed | test_sv_h11_dead_exposed |
| 74 | signing.c:1070 | `<` → `<=` | lobby_abandoned | 12-21 | killed | test_sv_past_items_and_slots (a): an Abandoned round of the lobby just past the slots |
| 75 | signing.c:1075 | `<` → `<=` | lobby_abandoned | 12-18,12-21,12-24 | killed | test_sv_past_items_and_slots (a): an Abandoned entry just past the count |
| 76 | signing.c:1116 | delete statement | load_round | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:1116: pending is zero at every load_round call (cleared at 846, 1782, 2809, 3150; a refusal before 2881 never writes it) but host_begin's read-back, where the fields left from 2881-2883 are the def and check_def's outputs, which load_round rewrites (the round-id check forces the same items). |
| 77 | signing.c:1155 | `==` → `!=` | load_round | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_build_inputs: the build hook gets this party's factory key at a proposal, none at a replay |
| 78 | signing.c:1155 | delete statement | load_round | 12-18 | killed | test_signing_wb test_sv_build_inputs: the build hook gets this party's factory key at a proposal |
| 79 | signing.c:1156 | delete statement | load_round | 12-18 | killed | test_signing_wb test_sv_build_inputs: the build hook gets every exposure record held |
| 80 | signing.c:1157 | delete statement | load_round | 12-18 | killed | test_signing_wb test_sv_build_inputs: the build hook gets the unresolved rounds' outpoints |
| 81 | signing.c:1158 | `&&` → `\|\|` | load_round | 12-18 | killed | test_sv_prior_close_only |
| 82 | signing.c:1162 | `<` → `<=` | load_round | 12-18 | killed | test_sv_close_prior_bounds (a) |
| 83 | signing.c:1166 | `==` → `!=` | load_round | 12-21,12-24 | killed | test_close_round test_prior_list_active: an Active attempt with partials out is handed to the builder |
| 84 | signing.c:1166 | `&&` → `\|\|` | load_round | 12-18,12-21,12-24 | killed | test_close_round test_prior_list_active: an attempt in its nonce step is not handed over |
| 85 | signing.c:1166 | remove `!` | load_round | 12-18,12-21,12-24 | killed | test_close_round test_prior_list_active: an Active attempt with partials out is handed to the builder |
| 86 | signing.c:1169 | `<` → `<=` | load_round | 12-18 | killed | test_sv_close_prior_bounds (c) |
| 87 | signing.c:1172 | `\|\|` → `&&` | load_round | 12-18 | open |  |
| 88 | signing.c:1173 | `&&` → `\|\|` | load_round | 12-18 | killed | test_sv_close_prior_bounds (b) |
| 89 | signing.c:1188 | `<` → `<=` | load_round | 12-18 | killed (r1; was equivalent) | test_signing_wb test_sv_load_counts_named_tiers (wb_survivors_review.h:329): sv_last_abort(&h, 1) == (int)gz_sign_reason(GZ_SIGN_WHY_CAPACITY, 0) |
| 90 | signing.c:1205 | `<` → `<=` | load_round | 12-18 | killed | test_sv_close_c10_slots |
| 91 | signing.c:1212 | `<` → `<=` | load_round | 12-21 | killed | test_sv_close_c10_slots: a creation entry on the close outpoint just past the count |
| 92 | signing.c:1214 | `\|\|` → `&&` | load_round | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:1214: the only extra BUSY is a close exposure, unresolved, on this outpoint, which 1172-1175 (same close && !replay && !host branch) already refused BUSY; def_from_proposal copies the same txid and vout and nothing in between changes the entries. |
| 93 | signing.c:1215 | `\|\|` → `&&` | load_round | 12-18,12-21,12-24 | killed (r1; was equivalent) | test_close_round test_sv_close_c10_outpoint_whole (test_close_round.c:1045): last_abort(&h, 1) != 6 && e->counters[GZ_SIGN_COUNT_PARTIALS_MADE] == 1 |
| 94 | signing.c:1237 | `<` → `<=` | load_round | 12-18 | killed | test_sv_c7_nonce_step_rounds (b) |
| 95 | signing.c:1239 | `\|\|` → `&&` | load_round | 12-18 | killed | test_sv_c7_nonce_step_rounds (a) |
| 96 | signing.c:1243 | remove `!` | load_round | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_supersede_other_tree: a newer attempt with another tree supersedes a nonce-step round |
| 97 | signing.c:1273 | `return 0;` → `return 1;` | make_nonce | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_nonce_needs_keys: no nonce without this party's keys |
| 98 | signing.c:1312 | delete statement | make_nonce | 12-21 | killed (r1; was equivalent) | test_signing_ctime (signing_ctime, valgrind memcheck on the Debug build): with the mark deleted, the branch on nonce_gen's result is reported as depending on secret data (it is the ctime job, which the mutation tool does not run) |
| 99 | signing.c:1317 | `return 0;` → `return 1;` | make_nonce | 12-18,12-21,12-24 | unreachable | keypair_sec, musig_nonce_gen and pubnonce_serialize fail only on arguments the engine never passes (a keypair take_keys checked with keypair_pub, the round's keyagg cache, a fresh pubnonce); keep: the checklist requires checking the library's results |
| 100 | signing.c:1339 | `return 0;` → `return 1;` | make_session | 12-18,12-21,12-24 | unreachable | musig_nonce_agg and musig_nonce_process fail only on illegal arguments (every nonce parsed above, the round's keyagg cache); keep: the library's results are checked by rule |
| 101 | signing.c:1389 | `<` → `<=` | held_digest | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:1389: held_digest gets member_complete's r->me or host_message's j, both >= 1; signers[0] == 0 and signers rise (check_def 496), so position 0 is never theirs. |
| 102 | signing.c:1417 | `<` → `<=` | build_abort | 12-18,12-21,12-24 | killed | test_sv_past_items_and_slots (b): the per-item abort list with the buffer ending where it ends (a write past the buffer; dies in Release too) |
| 103 | signing.c:1418 | `>=` → `>` | build_abort | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:1418 runs for tier >= 0 only from member paths (1699 member_fail, 1728 member_answer_known), where me >= 1 is never at position 0; the host passes tier -1 or r NULL. |
| 104 | signing.c:1429 | `<` → `<=` | build_all_nonces | 12-18 | killed | test_signing_wb test_sv_loops_at_ceilings (a): round_all_nonces of a 512-item round, the bytes past the item array looking like an item of the tier: the same bytes as for item 0 alone |
| 105 | signing.c:1435 | `<` → `<=` | build_all_nonces | 12-18 | memory-tested | test_signing_wb test_sv_loops_at_ceilings (a) under ASan: the entry for the look-alike item past the array is written past the exactly sized message (heap-buffer-overflow) |
| 106 | signing.c:1437 | `<` → `<=` | build_all_nonces | 12-18,12-21 | equivalent (r1: proof rewritten) | signing.c:1437: build_all_nonces runs only from host_distribute, whose callers loop j from 1 (2569, 3010-3012): position 0 is never a member's. |
| 107 | signing.c:1455 | `return 0;` → `return 1;` | build_result | 12-18 | equivalent (r1: proof rewritten) | signing.c:1455: its callers pass a tier with j's items (2342 and 2473 test count_items, 3017 uses last_tier_of), so n > 0, and 68 n <= 68 x 32 always fits the scratch: the return is never reached. |
| 108 | signing.c:1527 | `&&` → `\|\|` | hold_keys | 12-18,12-21,12-24 | killed (r1; was equivalent) | test_signing_wb test_sv_hold_keys_held (wb_survivors_review.h:385): hold_keys(e0, r, 0, &took) == 1 && took == 1 && sv_key_calls == 4 && e0->keys_held == KEYS_CONTRIBUTION |
| 109 | signing.c:1527 | `\|\|` → `&&` | hold_keys | 12-18,12-21,12-24 | killed (r1; was equivalent) | test_signing_wb test_sv_hold_keys_held (wb_survivors_review.h:377): hold_keys(e0, r, 1, &took) == 1 && took == 0 |
| 110 | signing.c:1527 | remove `!` | hold_keys | 12-18 | killed (r1; was equivalent) | test_signing_wb test_sv_hold_keys_held (wb_survivors_review.h:380): hold_keys(e0, r, 0, &took) == 1 && took == 0 && sv_key_calls == 2 && e0->keys_held == KEYS_CONTRIBUTION |
| 111 | signing.c:1553 | `<` → `<=` | skip_empty_tiers | 12-18 | equivalent (r1: proof rewritten) | signing.c:1553: skip_empty_tiers' only caller (member_begin_tier) passes t < n_tiers (1812, and 2083 and 3400 guarded) and the loop returns at t + 1 == n_tiers, so the condition never runs at t == n_tiers. |
| 112 | signing.c:1554 | delete statement | skip_empty_tiers | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_skip_empty_tiers: an empty tier is marked done |
| 113 | signing.c:1555 | `==` → `!=` | skip_empty_tiers | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_skip_empty_tiers: skips exactly the tiers with none of the member's items |
| 114 | signing.c:1555 | `+ 1` → `- 1` | skip_empty_tiers | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_skip_empty_tiers: from tier 1 lands on tier 2 |
| 115 | signing.c:1556 | delete statement | skip_empty_tiers | 12-18,12-21 | killed | test_signing_wb test_sv_skip_empty_tiers: the search moves past an empty tier |
| 116 | signing.c:1578 | delete statement | started_record | 12-18 | equivalent (r1: proof rewritten) | signing.c:1578 is (void)e;: no effect. |
| 117 | signing.c:1610 | delete statement | member_begin_tier | 12-18 | killed | test_signing_wb test_sv_begin_tier: em.st == GZ_OK && r->tier == 1 && r->tier_state[0] == GZ_SIGN_TIER_DONE |
| 118 | signing.c:1626 | `<` → `<=` | member_begin_tier | 12-18,12-21 | killed | test_sv_past_items_and_slots (c): an own item just past the items gets no nonce |
| 119 | signing.c:1628 | `<` → `<=` | member_begin_tier | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:1628: member_begin_tier runs on member paths only (1812, 2083, 3400 under !host), me >= 1, so s is never 0. |
| 120 | signing.c:1629 | delete statement | member_begin_tier | 12-21 | killed | test_signing_wb test_sv_begin_tier: em.st == GZ_ERR_ARGUMENT && r->state == GZ_SIGN_ROUND_ACTIVE |
| 121 | signing.c:1639 | delete statement | member_begin_tier | 12-18 | equivalent (r1: proof rewritten) | signing.c:1639: took is 1 only via 2083 (member_result), after which control returns through member_message to gz_sign_handle's arm_timer and drop_keys (3605), or via resume 3400, where an action or an error always follows and the loop ends in drop_keys (3412) or fail_engine; at 1812 keys are held since 1774 (took 0). |
| 122 | signing.c:1698 | delete statement | member_fail | 12-18 | equivalent (r1: proof rewritten) | signing.c:1698: in a member no_key is 0 here: cleared at every entry (3376, 3586), and every failed signing goes through emit_send (which clears it), 2185 (clears) or an error. |
| 123 | signing.c:1710 | delete statement | send_abort_for | 12-18 | equivalent (r1: proof rewritten) | signing.c:1710: send_abort_for runs only from member_propose, where nothing signs before it and no_key was cleared at the call's start. |
| 124 | signing.c:1727 | delete statement | member_answer_known | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:1727: member_answer_known's only caller is member_propose's known-round branch (1760), right after 3586 cleared no_key; nothing on the way signs. |
| 125 | signing.c:1756 | `\|\|` → `&&` | member_propose | 12-21,12-24 | killed | test_signing_wb test_sv_evidence_same_len: other proposal bytes of the same length under the host's signature are evidence (S6) |
| 126 | signing.c:1757 | remove `!` | member_propose | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_evidence_once: other proposal bytes under the host's signature are counted as evidence |
| 127 | signing.c:1758 | delete statement | member_propose | 12-18,12-21 | killed | test_signing_wb test_sv_evidence_once: the evidence is counted once |
| 128 | signing.c:1782 | delete statement | member_propose | 12-21 | equivalent (r1: proof rewritten) | signing.c:1782: after a refused load_round pending holds only public fields, sg_handle 0; every later reader clears it first (1116, 2787, 2881). |
| 129 | signing.c:1788 | delete statement | member_propose | 12-18,12-21 | equivalent (r1: proof rewritten) | signing.c:1788: member_propose then returns to gz_sign_handle, which runs only arm_timer before drop_keys (3605); the abort was signed before 1788. |
| 130 | signing.c:1809 | `<` → `<=` | member_propose | 12-18 | memory-tested | test_signing_wb under ASan+UBSan, any round the white-box suite runs: rounds[8] is past the slot array |
| 131 | signing.c:1813 | delete statement | member_propose | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:1813: member_propose's only caller is member_message under gz_sign_handle, whose next steps are arm_timer (no keys) and drop_keys (3605). |
| 132 | signing.c:1834 | `return 0;` → `return 1;` | exposure_record | 12-18 | killed (r1; was equivalent) | test_signing_wb test_sv_release_and_exposure (wb_survivors.h:1714): em.st == GZ_ERR_ARGUMENT && list.count == 0 && e->n_exposures == n0 |
| 133 | signing.c:1840 | `<` → `<=` | exposure_record | 12-18 | memory-tested | test_signing_wb under ASan+UBSan, any exposure record saved: the time is written into its 8 bytes only (UBSan: shift by -8) |
| 134 | signing.c:1858 | delete statement | save_exposure | 12-21 | killed | test_sv_release_and_exposure (an own item unreadable: no record, no entry) |
| 135 | signing.c:1876 | `>=` → `>` | member_all_nonces | 12-18 | memory-tested | test_signing_wb test_sv_loops_at_ceilings (c) under ASan+UBSan: round_all_nonces for the tier past the last of a 4-tier round reads nothing |
| 136 | signing.c:1898 | `>=` → `>` | member_all_nonces | 12-18 | killed | test_sv_all_nonces_index_past (look-alike item past the count, nonces signed for its index) |
| 137 | signing.c:1901 | `<` → `<=` | member_all_nonces | 12-18 | equivalent (r1: proof rewritten) | signing.c:1901: member_all_nonces runs on members only; me >= 1 with signers[0] == 0 and rising, so pos_of is >= 1 or -1, never 0. |
| 138 | signing.c:1932 | `<` → `<=` | member_all_nonces | 12-18 | memory-tested | test_signing_wb test_sv_loops_at_ceilings (b) under ASan+UBSan: the C7 check before the partials with all 4096 exposure places used reads none past the table |
| 139 | signing.c:1963 | `&&` → `\|\|` | member_all_nonces | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_reserve_design2_only: a round that is not design 2 signs and completes whatever the reserve hook says |
| 140 | signing.c:1976 | `<` → `<=` | member_all_nonces | 12-18 | equivalent (r1: proof rewritten) | signing.c:1976: a member path; pos_of is >= 1 or -1 (me >= 1, signers[0] == 0, rising), so < 0 and <= 0 agree. |
| 141 | signing.c:1984 | delete statement | member_all_nonces | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:1984: no_key is 0 here: a member clears it at every entry (3376, 3586) and nothing between member_message and 1984 signs; a failing msg_end_signed sets it itself and leads to NO_SPACE. |
| 142 | signing.c:1986 | delete statement | member_all_nonces | 12-18 | equivalent (r1: proof rewritten) | signing.c:1986: the keys stay held until gz_sign_handle's drop (3605); in between run only save_exposure, the gate diagnostic, send_host_r and arm_timer: no signature, no key-hook call. |
| 143 | signing.c:2004 | `>=` → `>` | check_result | 12-18,12-21 | equivalent (r1: proof rewritten) | signing.c:2004: with m->tier == n_tiers no item is in that tier (check_def 493), count_items is 0 and record 6 holds 1..256 entries (m->n >= 1): returns 0 either way, nothing read by tier first. |
| 144 | signing.c:2007 | `>=` → `>` | check_result | 12-18,12-21 | killed | test_sv_result_index_past: a host-signed result naming index n_items for an own item's final signature |
| 145 | signing.c:2007 | `<` → `<=` | check_result | 12-18 | equivalent (r1: proof rewritten) | signing.c:2007: check_result runs on members only (2058; replay 3215 under !host), so pos_of is never 0. |
| 146 | signing.c:2032 | `>=` → `>` | save_signed | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:2032: a host short-circuits on e->cfg.host; a member's me >= 1 is never at position 0. |
| 147 | signing.c:2048 | `<` → `<=` | member_result | 12-18,12-21,12-24 | memory-tested (r1; was equivalent) | test_signing_wb test_sv_member_result_tier_past, under ASan+UBSan: index 4 out of bounds for type 'uint8_t [4]' |
| 148 | signing.c:2048 | `>` → `>=` | member_result | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:2048 (r->tier >= t): r->tier == t would need tier_state[t] DONE and NONCES at once in the same condition. |
| 149 | signing.c:2049 | `&&` → `\|\|` | member_result | 12-18 | killed | test_signing_wb test_sv_ack_checks (c): a result for the tier a member is collecting nonces in makes no nonce resend |
| 150 | signing.c:2058 | `>` → `>=` | member_result | 12-18 | killed | test_signing_wb test_sv_result_size: a host-signed result of exactly GZ_SIGN_MAX_LIST68_MSG bytes is taken |
| 151 | signing.c:2102 | delete statement | member_refuse_ack | 12-18,12-21 | killed | test_signing_wb test_sv_tick_cancel_refuse: h.builder.m_n_outcomes[1] == m0 + 1 && h.builder.m_outcomes[1][m0] == GZ_SIGN_OUTCOME_RETRY |
| 152 | signing.c:2133 | `>` → `>=` | member_complete | 12-18,12-21 | killed | test_signing_wb test_sv_complete_gate: a host-signed round_complete of exactly GZ_SIGN_MAX_SMALL_MSG bytes is acked |
| 153 | signing.c:2133 | `\|\|` → `&&` | member_complete | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_complete_gate: a round Unfinished after its last result does not ack a later round_complete |
| 154 | signing.c:2171 | `&&` → `\|\|` | member_complete | 12-21 | equivalent (r1: proof rewritten) | signing.c:2171: port_open returns 1 exactly when it set sg_handle != 0 (or one was set), so both operands agree and && and \|\| give the same value with the same single port_open call. |
| 155 | signing.c:2179 | delete statement | member_complete | 12-18 | killed | test_signing_wb test_sv_ack_checks (a): keys that change under the scope before the ack is signed give no ack (the ack's expected key) |
| 156 | signing.c:2182 | delete statement | member_complete | 12-18,12-21 | equivalent (r1: proof rewritten) | signing.c:2182: only a member reaches it, and a member's no_key is 0 here (every earlier failure in the call was consumed by its zero-length send); a failure at 2183 is cleared at 2185. |
| 157 | signing.c:2190 | `<` → `<=` | member_complete | 12-18,12-21 | killed | test_signing_wb test_sv_ack_checks (b): a depth of GZ_TREE_MAX_DEPTH is saved as no depth (fails closed) |
| 158 | signing.c:2270 | `\|\|` → `&&` | member_message | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:2270: every decoder but FUNDED requires record 2 (round_id set) and gz_rmsg_funded_decode never sets it: !round_id <=> kind == FUNDED, so \|\| and && agree. |
| 159 | signing.c:2290 | `<=` → `<` | member_message | 12-18,12-21 | killed | test_signing_wb test_sv_gave_up_size: a host abort of exactly GZ_SIGN_MAX_SMALL_MSG bytes to a Complete member is taken |
| 160 | signing.c:2292 | delete statement | member_message | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:2292: the deleted break falls into default: break;, which does nothing. |
| 161 | signing.c:2308 | delete statement | host_begin_tier | 12-18 | equivalent (r1: proof rewritten) | signing.c:2308: host_begin_tier's callers hold KEYS_BOTH already (host_begin's take at 2867, host_combine_held under hold_keys), so hold_keys gives took 0 and put_keys(e, 0) does nothing. |
| 162 | signing.c:2319 | `<` → `<=` | members_missing | 12-18 | killed | test_signing_wb test_sv_blame_and_missing: gz_pset_empty(&miss) |
| 163 | signing.c:2323 | `<` → `<=` | members_missing | 12-18,12-21 | killed | test_sv_walks_past_count: members_missing with a member named just past an item's signers |
| 164 | signing.c:2340 | `<` → `<=` | host_send_results | 12-18,12-21,12-24 | memory-tested (r1; was equivalent) | test_signing_wb test_sv_kept_at_ceilings, under ASan+UBSan: index 4 out of bounds for type 'uint8_t [4]' |
| 165 | signing.c:2368 | `<` → `<=` | may_have_released | 12-18 | killed | test_sv_release_and_exposure (a signed state past the last tier) |
| 166 | signing.c:2378 | delete statement | host_aborts | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:2378: a stale no_key = 1 can reach a host (a begin refused at 2892), but a host reads no_key only in emit_send on a zero-length message, and each such message comes from a fresh signing failure that sets it. |
| 167 | signing.c:2435 | `\|\|` → `&&` | host_combine_held | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:2435: at host_combine every member's slot of the tier is full (none_missing) and the host's own (s = 0) is filled only by sign_item, once a tier: slots_full(i) holds exactly when sign_item succeeds. |
| 168 | signing.c:2453 | delete statement | host_combine_held | 12-21 | equivalent (r1: proof rewritten) | signing.c:2453: host_combine_held runs only under host_combine's successful hold_keys (KEYS_BOTH), so msg_end_signed's sign_env has own == 0 and never reads the purpose (402 is its only reader). |
| 169 | signing.c:2504 | delete statement | host_combine | 12-18,12-21,12-24 | killed (r1; was equivalent) | test_signing_wb test_sv_combine_drops_keys (wb_survivors_review.h:412): sv_work_clear(e0) |
| 170 | signing.c:2512 | `<` → `<=` | exact_items | 12-18,12-21,12-24 | killed | test_sv_walks_past_count: exact_items with an item of j just past the items |
| 171 | signing.c:2513 | `<` → `<=` | exact_items | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:2513: exact_items gets host_message's j >= 1 only (2541, 2581). |
| 172 | signing.c:2525 | `<` → `<=` | early_nonces | 12-18 | killed | test_signing_wb test_sv_early_nonces: a tier past the last is never early (its nonces are ignored, nothing fails) |
| 173 | signing.c:2564 | `return 0;` → `return 1;` | host_nonces_complete | 12-18,12-21 | dead-code | host_nonces_complete's result is read by no one (both callers, 2482 and 2559, cast it to void); a follow-up can make it void |
| 174 | signing.c:2569 | `<` → `<=` | host_nonces_complete | 12-18 | equivalent (r1: proof rewritten) | signing.c:2569: the extra q = n_participants (<= 65) is never a signer (check_def), count_items reads no array by q, so host_distribute returns at once. |
| 175 | signing.c:2570 | `return 1;` → `return 0;` | host_nonces_complete | 12-18 | dead-code | as 2564: the result is never read |
| 176 | signing.c:2635 | `<` → `<=` | holds_nonces_of | 12-18,12-21,12-24 | killed | test_sv_walks_past_count: holds_nonces_of with an item of j without a nonce just past the items |
| 177 | signing.c:2637 | `<` → `<=` | holds_nonces_of | 12-18 | equivalent (r1: proof rewritten) | signing.c:2637: holds_nonces_of runs only from abort_blame (2668), from host_message after its j == 0 return: s is never 0. |
| 178 | signing.c:2652 | `\|\|` → `&&` | excused_before | 12-18 | killed | test_signing_wb test_sv_excused_before: the round's own excusal is not one before |
| 179 | signing.c:2653 | `<` → `<=` | excused_before | 12-18 | killed | test_sv_walks_past_count: excused_before with the key excused just past a held round's participants |
| 180 | signing.c:2654 | `&&` → `\|\|` | excused_before | 12-18,12-21 | killed | test_signing_wb test_sv_excused_before: another participant excused in a round of the scope does not count |
| 181 | signing.c:2658 | `\|\|` → `&&` | excused_before | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_excused_before: a kept entry of another scope does not count |
| 182 | signing.c:2658 | remove `!` | excused_before | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_excused_before: a kept entry of the scope with the key excused counts |
| 183 | signing.c:2659 | `<` → `<=` | excused_before | 12-18,12-21 | killed | test_sv_walks_past_count: excused_before with the key excused just past a kept round's keys |
| 184 | signing.c:2660 | `&&` → `\|\|` | excused_before | 12-18 | killed | test_signing_wb test_sv_excused_before: another participant excused in a kept entry of the scope does not count |
| 185 | signing.c:2675 | `<` → `<=` | abort_blame | 12-18 | killed | test_signing_wb test_sv_blame_and_missing: gz_pset_has(&b, 1) |
| 186 | signing.c:2683 | `&&` → `\|\|` | abort_blame | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_blame_and_missing: gz_pset_has(&b, 1) |
| 187 | signing.c:2720 | `\|\|` → `&&` | host_message | 12-18 | killed | test_signing_wb test_sv_kept_answers: em.st == GZ_OK && list.count == 0 |
| 188 | signing.c:2725 | `&&` → `\|\|` | host_message | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_kept_answers: em.st == GZ_OK && list.count == 0 |
| 189 | signing.c:2729 | `<` → `<=` | host_message | 12-18,12-21 | killed | test_sv_walks_past_count: a status from a party whose key lies just past the participants is unanswered (control: member 3 is answered) |
| 190 | signing.c:2765 | `&&` → `\|\|` | host_message | 12-18 | killed | test_signing_wb test_sv_host_abort_signed: hr->state == GZ_SIGN_ROUND_ACTIVE |
| 191 | signing.c:2782 | `<` → `<=` | kept_message | 12-18,12-21 | killed | test_sv_walks_past_count: kept_message does not answer a link whose key lies just past the kept round's keys |
| 192 | signing.c:2787 | delete statement | kept_message | 12-18 | equivalent (r1: proof rewritten) | signing.c:2787: pending is zero whenever kept_message starts (after adopt, 1782, 2809, 3150, 3624), so the clear is a no-op. |
| 193 | signing.c:2791 | `<` → `<=` | kept_message | 12-18,12-21,12-24 | memory-tested (r1; was equivalent) | test_signing_wb test_sv_kept_at_ceilings, under ASan+UBSan: index 65 out of bounds for type 'gz_tree_participant_t [65]' |
| 194 | signing.c:2792 | `<` → `<=` | kept_message | 12-18,12-21,12-24 | memory-tested (r1; was open) | test_signing_wb test_sv_kept_at_ceilings, under ASan+UBSan: index 512 out of bounds for type 'uint8_t [512]' |
| 195 | signing.c:2794 | delete statement | kept_message | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_kept_answers: em.st == GZ_OK && list.count == 4 |
| 196 | signing.c:2795 | `<` → `<=` | kept_message | 12-18,12-21,12-24 | open | proposed for the owner (see the PR body) |
| 197 | signing.c:2799 | `<` → `<=` | kept_message | 12-18 | memory-tested | test_signing_wb test_sv_kept_answers under the Debug ASan+UBSan build: index 4 out of bounds for type uint8_t [4] in kept_message (a tier bit past the count; tier_state[4] is the round id's first byte, which the Release build does not show) |
| 198 | signing.c:2805 | delete statement | kept_message | 12-18 | equivalent (r1: proof rewritten) | signing.c:2805: kept_message runs from host_message right after gz_sign_handle cleared no_key (3586), nothing signed between. |
| 199 | signing.c:2807 | delete statement | kept_message | 12-18 | killed | test_signing_wb test_sv_walks_past_count: the kept_message control (one kept message listed, em.st GZ_OK) |
| 200 | signing.c:2809 | delete statement | kept_message | 12-18,12-21,12-24 | killed (r1; was equivalent) | test_signing_wb test_sv_kept_at_ceilings (wb_survivors_review.h:227): all_zero(&e0->pending, sizeof e0->pending) |
| 201 | signing.c:2826 | `\|\|` → `&&` | host_begin | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_host_abort_signed: hr->state == GZ_SIGN_ROUND_FAILED && !h.p[0].e->failed |
| 202 | signing.c:2840 | delete statement | host_begin | 12-18 | killed | test_signing_wb test_sv_begin_refusals: e0->counters[GZ_SIGN_COUNT_IGNORED] == ign + 1 |
| 203 | signing.c:2844 | `\|\|` → `&&` | host_begin | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_begin_refusals: e0->attempt_counter == ac0 |
| 204 | signing.c:2846 | `<` → `<=` | host_begin | 12-18,12-21 | killed | test_signing_wb test_sv_nonces_due_one_tick: nonces due in exactly one tick begin |
| 205 | signing.c:2869 | delete statement | host_begin | 12-18,12-21 | killed (r1; was equivalent) | test_signing_wb test_sv_host_build_inputs (wb_survivors_review.h:120): sv_hin.clean == sv_hin.calls |
| 206 | signing.c:2877 | delete statement | host_begin | 12-18 | killed (r1; was equivalent) | test_signing_wb test_sv_host_build_inputs (wb_survivors_review.h:120): sv_hin.clean == sv_hin.calls |
| 207 | signing.c:2881 | delete statement | host_begin | 12-18,12-21 | equivalent (r1: proof rewritten) | signing.c:2881: pending is zero at every host_begin (rows 3624, 2901); 2882 and check_def write the fields they read, and load_round clears r again before anything else reads it. |
| 208 | signing.c:2901 | delete statement | host_begin | 12-18,12-21,12-24 | killed (r1; was equivalent) | test_signing_wb test_sv_host_begin_readback_refused (wb_survivors_review.h:438): gz_sign_latest(e0) == NULL && all_zero(&e0->pending, sizeof e0->pending) |
| 209 | signing.c:2902 | delete statement | host_begin | 12-18,12-21,12-24 | killed (r1; was equivalent) | test_signing_wb test_sv_host_begin_readback_refused (wb_survivors_review.h:437): sv_work_clear(e0) |
| 210 | signing.c:2928 | `<` → `<=` | report_of | 12-18,12-21,12-24 | killed | test_sv_walks_past_count: a Retry outcome blames none named just past the participants |
| 211 | signing.c:2930 | delete statement | report_of | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:2930: report_of assigns all eight fields of gz_sign_outcome_t (signing_outcome.h 33-44) before the hook; only padding bytes differ. |
| 212 | signing.c:2963 | `return 0;` → `return 1;` | host_tick_due | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_tick_round_robin: e->rounds[0].state == GZ_SIGN_ROUND_FAILED |
| 213 | signing.c:2968 | `return 1;` → `return 0;` | host_tick_due | 12-18 | killed | test_signing_wb test_sv_tick_round_robin: e->rounds[1].state == GZ_SIGN_ROUND_ACTIVE |
| 214 | signing.c:3016 | delete statement | host_tick_resend | 12-21 | equivalent (r1: proof rewritten) | signing.c:3016: earlier work in the same tick leaves no_key 0 (host_combine's sends clear it; host_fail_as ends with host_aborts, which clears before each build at 2378; host_send_results clears per build); the tick starts after 3586. |
| 215 | signing.c:3051 | `<` → `<=` | reset_rounds | 12-21 | killed | test_sv_walks_past_count: gz_sign_load_begin closes no signer round for the bytes just past the slots |
| 216 | signing.c:3054 | delete statement | reset_rounds | 12-18 | killed | test_signing_wb test_sv_load_begin_resets: a load that begins forgets the life before (pending, known and filter, kept, sequence, attempts, saved proposal, resume point, keys) |
| 217 | signing.c:3055 | delete statement | reset_rounds | 12-18 | killed | test_signing_wb test_sv_load_begin_resets: a load that begins forgets the life before (pending, known and filter, kept, sequence, attempts, saved proposal, resume point, keys) |
| 218 | signing.c:3056 | delete statement | reset_rounds | 12-18 | killed | test_signing_wb test_sv_load_begin_resets: a load that begins forgets the life before (pending, known and filter, kept, sequence, attempts, saved proposal, resume point, keys) |
| 219 | signing.c:3062 | delete statement | reset_rounds | 12-21 | killed | test_signing_wb test_sv_load_begin_resets: a load that begins forgets the life before (pending, known and filter, kept, sequence, attempts, saved proposal, resume point, keys) |
| 220 | signing.c:3063 | delete statement | reset_rounds | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_load_begin_resets: a load that begins forgets the life before (pending, known and filter, kept, sequence, attempts, saved proposal, resume point, keys) |
| 221 | signing.c:3064 | delete statement | reset_rounds | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_load_begin_resets: a load that begins forgets the life before (pending, known and filter, kept, sequence, attempts, saved proposal, resume point, keys) |
| 222 | signing.c:3065 | delete statement | reset_rounds | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_load_begin_resets: a load that begins forgets the life before (pending, known and filter, kept, sequence, attempts, saved proposal, resume point, keys) |
| 223 | signing.c:3066 | delete statement | reset_rounds | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_load_begin_resets: a load that begins forgets the life before (pending, known and filter, kept, sequence, attempts, saved proposal, resume point, keys) |
| 224 | signing.c:3067 | delete statement | reset_rounds | 12-18,12-21 | killed | test_signing_wb test_sv_load_begin_resets: a load that begins forgets the life before (pending, known and filter, kept, sequence, attempts, saved proposal, resume point, keys) |
| 225 | signing.c:3068 | delete statement | reset_rounds | 12-18 | killed | test_signing_wb test_sv_load_begin_resets: a load that begins forgets the life before (pending, known and filter, kept, sequence, attempts, saved proposal, resume point, keys) |
| 226 | signing.c:3078 | delete statement | fail_engine | 12-18 | killed (r1; was equivalent) | test_signing_wb test_sv_resume_checks (wb_survivors.h:2644): sv_work_clear(e) |
| 227 | signing.c:3116 | `\|\|` → `&&` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 1, mp, sv_rb[0], n, h.p[1].n_recs) != GZ_OK |
| 228 | signing.c:3116 | `return 0;` → `return 1;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: sv_restart_edit(&h, 1, mp, h.p[1].recs[mp].b, h.p[1].recs[mp].len - 1, (size_t)mp + 1) != GZ_OK |
| 229 | signing.c:3137 | delete statement | replay | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_load_drops_keys: no key is left after a load call that refuses an earlier epoch's round |
| 230 | signing.c:3146 | `return 0;` → `return 1;` | replay | 12-18,12-21 | killed (r1; was equivalent) | test_signing_wb test_sv_replay_other_started_same_batch (wb_survivors_review.h:34): sv_restart_with(&h, 1, l, k) == GZ_ERR_CORRUPT |
| 231 | signing.c:3148 | delete statement | replay | 12-18 | killed | test_signing_wb test_sv_load_drops_keys: no key is left after a load call that takes a saved round up |
| 232 | signing.c:3149 | `\|\|` → `&&` | replay | 12-18 | killed (r1; was equivalent) | test_signing_wb test_sv_replay_zero_id (wb_survivors_review.h:488): sv_restart_with(&h, 1, l, (size_t)ms0 + 1) == GZ_ERR_CORRUPT |
| 233 | signing.c:3163 | `&&` → `\|\|` | replay | 12-18,12-21,12-24 | memory-tested | test_signing_wb under the Debug ASan+UBSan build: index 9 out of bounds for type 'gz_sign_round_t [8]' in replay (GZ_SIGN_MAX_ROUNDS=8 build) |
| 234 | signing.c:3168 | `>=` → `>` | replay | 12-18 | equivalent (r1: proof rewritten) | signing.c:3168: only t == n_tiers differs; count_items(r, me, n_tiers) is 0 (check_def keeps tiers below n_tiers) while T_STARTED's list has >= 1 entry, so 3170 returns 0 with nothing written between. |
| 235 | signing.c:3168 | `\|\|` → `&&` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 1, ms0, sv_rb[0], n, h.p[1].n_recs) != GZ_OK |
| 236 | signing.c:3168 | `return 0;` → `return 1;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 1, ms0, sv_rb[0], n, h.p[1].n_recs) != GZ_OK |
| 237 | signing.c:3179 | `>` → `>=` | replay | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:3179: k >= 0 ? k : 0 differs from k > 0 only at k == 0, where both give 0. |
| 238 | signing.c:3186 | `>` → `>=` | replay | 12-18 | equivalent (r1: proof rewritten) | signing.c:3186: at at == keep_now the assignment stores the value already held. |
| 239 | signing.c:3193 | `&&` → `\|\|` | replay | 12-18 | killed | test_signing_wb test_sv_replay_exposure_full: st == GZ_OK && h.p[1].e->exposures_lost && h.p[1].e->n_exposures == GZ_SIGN_MAX_EXPOSURES |
| 240 | signing.c:3206 | `return 0;` → `return 1;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: sv_restart_edit(&h, 1, msg0, h.p[1].recs[msg0].b, h.p[1].recs[msg0].len - 1, (size_t)msg0 + 1) != GZ_OK |
| 241 | signing.c:3210 | `\|\|` → `&&` | replay | 12-21 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 0, hsg0, sv_rb[0], n, (size_t)hsg0 + 1) != GZ_OK |
| 242 | signing.c:3210 | `return 0;` → `return 1;` | replay | 12-21,12-24 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 0, hsg0, sv_rb[0], n, (size_t)hsg0 + 1) != GZ_OK |
| 243 | signing.c:3211 | `>=` → `>` | replay | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:3211: a host short-circuits; a member's r->me (check_def in load_round) is >= 1. |
| 244 | signing.c:3212 | `return 0;` → `return 1;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 0, hsg0, sv_rb[0], n, (size_t)hsg0 + 1) != GZ_OK |
| 245 | signing.c:3214 | `>` → `>=` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 1, msg0, sv_rb[0], n, h.p[1].n_recs) == GZ_OK |
| 246 | signing.c:3216 | delete statement | replay | 12-21,12-24 | killed | test_signing_wb test_sv_replay_round_records: memcmp(h_find(&h, 1, id)->result_msg[0], res, rl) == 0) |
| 247 | signing.c:3222 | `>=` → `>` | replay | 12-18,12-21 | memory-tested (r1; was equivalent) | test_signing_wb test_sv_replay_signed_index_past, under ASan+UBSan: index 512 out of bounds for type 'gz_sign_item_t [512]' |
| 248 | signing.c:3222 | `\|\|` → `&&` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 0, hsg0, sv_rb[0], n, (size_t)hsg0 + 1) != GZ_OK |
| 249 | signing.c:3222 | `return 0;` → `return 1;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 0, hsg0, sv_rb[0], n, (size_t)hsg0 + 1) != GZ_OK |
| 250 | signing.c:3224 | `return 0;` → `return 1;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 0, hsg0, sv_rb[0], n, (size_t)hsg0 + 1) != GZ_OK |
| 251 | signing.c:3232 | `&&` → `\|\|` | replay | 12-18,12-21,12-24 | killed (r1; was equivalent) | test_signing_wb test_sv_replay_signed_after_complete (wb_survivors_review.h:521): h_find(&h, 1, id) && h_find(&h, 1, id)->state == GZ_SIGN_ROUND_COMPLETE |
| 252 | signing.c:3243 | `return 0;` → `return 1;` | replay | 12-21 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 1, mc, sv_rb[0], n, h.p[1].n_recs) != GZ_OK |
| 253 | signing.c:3247 | delete statement | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: evicted(h.p[1].e, id) && evicted(h.p[1].e, id)->has_ack_depth == 1 |
| 254 | signing.c:3248 | delete statement | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: evicted(h.p[1].e, id) && evicted(h.p[1].e, id)->ack_depth == 2 |
| 255 | signing.c:3252 | `\|\|` → `&&` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 0, hc, sv_rb[0], n, h.p[0].n_recs) != GZ_OK |
| 256 | signing.c:3252 | `return 0;` → `return 1;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 0, hc, sv_rb[0], n, h.p[0].n_recs) != GZ_OK |
| 257 | signing.c:3257 | `return 0;` → `return 1;` | replay | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 1, mc, sv_rb[0], n, (size_t)mc + 1) != GZ_OK |
| 258 | signing.c:3286 | `return 0;` → `return 1;` | replay | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_replay_ended: sv_restart_edit(&h, 1, me, h.p[1].recs[me].b, h.p[1].recs[me].len - 1, (size_t)me + 1) != GZ_OK |
| 259 | signing.c:3301 | `\|\|` → `&&` | replay | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_replay_ended: n && sv_restart_edit(&h, 0, he, sv_rb[0], n, (size_t)he + 1) != GZ_OK |
| 260 | signing.c:3309 | `>` → `>=` | replay | 12-18 | killed | test_signing_wb test_sv_replay_ended: n && sv_restart_edit(&h, 1, me, sv_rb[0], n, h.p[1].n_recs) == GZ_OK |
| 261 | signing.c:3309 | `\|\|` → `&&` | replay | 12-18 | killed | test_signing_wb test_sv_replay_ended: n && sv_restart_edit(&h, 1, me, sv_rb[0], n, (size_t)me + 1) != GZ_OK |
| 262 | signing.c:3317 | `return 0;` → `return 1;` | replay | 12-18,12-21 | killed | test_signing_wb test_sv_replay_ended: n && sv_restart_edit(&h, 1, me, sv_rb[0], n, (size_t)me + 1) != GZ_OK |
| 263 | signing.c:3324 | `!=` → `==` | replay | 12-18 | killed | test_signing_wb test_sv_replay_archived: h_restart(&h, 1) == GZ_OK && gz_sign_archived(h.p[1].e, id) == 1 |
| 264 | signing.c:3324 | `\|\|` → `&&` | replay | 12-18 | killed | test_signing_wb test_sv_replay_archived: sv_restart_with(&h, 0, l, h.p[0].n_recs + 1) != GZ_OK |
| 265 | signing.c:3324 | `return 0;` → `return 1;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_archived: sv_restart_edit(&h, 1, ka, h.p[1].recs[ka].b, h.p[1].recs[ka].len - 1, (size_t)ka + 1) != GZ_OK |
| 266 | signing.c:3325 | `<` → `<=` | replay | 12-18 | killed | test_signing_wb test_sv_replay_archived: replay(h.p[1].e, &rec, &pp, &pl) == 1 && gz_sign_archived(h.p[1].e, id) == 0 |
| 267 | signing.c:3326 | `!=` → `==` | replay | 12-18 | killed | test_signing_wb test_sv_replay_archived: h_restart(&h, 1) == GZ_OK && gz_sign_archived(h.p[1].e, id) == 1 |
| 268 | signing.c:3326 | `&&` → `\|\|` | replay | 12-18 | killed | test_signing_wb test_sv_replay_archived: n && sv_restart_edit(&h, 1, ka, sv_rb[0], n, h.p[1].n_recs) == GZ_OK && gz_sign_archived(h.p[1].e, id) == 0 |
| 269 | signing.c:3327 | `return 1;` → `return 0;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_archived: h_restart(&h, 1) == GZ_OK && gz_sign_archived(h.p[1].e, id) == 1 |
| 270 | signing.c:3347 | `\|\|` → `&&` | gz_sign_load | 12-21 | killed | test_signing_wb test_sv_arguments: gz_sign_load with no record |
| 271 | signing.c:3350 | `\|\|` → `&&` | gz_sign_load | 12-18 | killed | test_signing_wb test_sv_replay_round_records: sv_restart_with(&h, 1, l, h.p[1].n_recs) != GZ_OK |
| 272 | signing.c:3352 | delete statement | gz_sign_load | 12-18 | memory-tested | test_signing_wb under clang MSan (mutation build): use-of-uninitialized-value in replay (signing.c:3130), the unset proposal pointer read |
| 273 | signing.c:3353 | delete statement | gz_sign_load | 12-18 | memory-tested | test_signing_wb under clang MSan (mutation build): use-of-uninitialized-value in replay (signing.c:3132), the unset proposal length read |
| 274 | signing.c:3372 | `\|\|` → `&&` | gz_sign_resume | 12-21 | killed | test_signing_wb test_sv_arguments: gz_sign_resume with no list |
| 275 | signing.c:3374 | delete statement | gz_sign_resume | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_error_keeps_list: a failed start leaves the list as it was |
| 276 | signing.c:3376 | delete statement | gz_sign_resume | 12-18,12-21 | killed | test_signing_wb test_sv_resume_checks: sv_start_from(&h, 1, h.p[1].recs, (size_t)sg0 + 1, 0) == GZ_OK |
| 277 | signing.c:3379 | `<` → `<=` | gz_sign_resume | 12-18 | killed | test_signing_wb test_sv_resume_checks: count_recs(&h, 1, GZ_SIGN_REC_ROUND_ENDED) == ended + 2 |
| 278 | signing.c:3381 | delete statement | gz_sign_resume | 12-18 | killed | test_signing_wb test_sv_resume_checks: !same(got[0], got[1], 32) |
| 279 | signing.c:3385 | delete statement | gz_sign_resume | 12-18 | killed | test_signing_wb test_sv_resume_checks: count_recs(&h, 1, GZ_SIGN_REC_ROUND_ENDED) == ended + 1 + (size_t)call |
| 280 | signing.c:3412 | delete statement | gz_sign_resume | 12-21 | killed | test_signing_wb test_sv_resume_checks: sv_work_clear(e) |
| 281 | signing.c:3420 | `\|\|` → `&&` | gz_sign_start | 12-21,12-24 | killed | test_signing_wb test_sv_arguments: gz_sign_start with no reader |
| 282 | signing.c:3468 | `<` → `<=` | unfinished_due | 12-18 | killed | test_signing_wb test_sv_unfinished_due: unfinished_due(e, 0, q) == 0 |
| 283 | signing.c:3468 | `&&` → `\|\|` | unfinished_due | 12-18 | killed | test_signing_wb test_sv_unfinished_due: unfinished_due(e, 0, q) == 0 |
| 284 | signing.c:3470 | `\|\|` → `&&` | unfinished_due | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_unfinished_due: unfinished_due(e, 0, q) == 0 |
| 285 | signing.c:3472 | `>=` → `>` | unfinished_due | 12-18 | killed | test_signing_wb test_sv_unfinished_due: unfinished_due(e, 0, z->round_id) == 1 |
| 286 | signing.c:3488 | delete statement | funding_deadline | 12-21,12-24 | killed | test_signing_wb test_sv_handle_events (c): past the funding deadline a Complete round's signer round is closed and its secret nonces wiped (a secret wipe) |
| 287 | signing.c:3491 | delete statement | funding_deadline | 12-18 | killed | test_signing_wb test_sv_ended_per_step: e->exposed[n0].state == GZ_SIGN_ROUND_COMPLETE |
| 288 | signing.c:3499 | delete statement | funding_deadline | 12-18,12-21 | killed | test_signing_wb test_sv_ended_per_step: count_recs(&h, 1, GZ_SIGN_REC_ROUND_ENDED) == ended + GZ_SIGN_MAX_ROUNDS |
| 289 | signing.c:3510 | `<` → `<=` | tick | 12-18,12-21,12-24 | killed | test_sv_walks_past_count: the tick changes nothing just past the slots |
| 290 | signing.c:3522 | `+ 1` → `- 1` | tick | 12-18 | killed | test_signing_wb test_sv_tick_round_robin: e->rounds[2].tier_state[0] == GZ_SIGN_TIER_DONE && e->rounds[0].tier_state[0] == GZ_SIGN_TIER_SIGNED |
| 291 | signing.c:3522 | delete statement | tick | 12-18,12-21 | killed | test_signing_wb test_sv_tick_round_robin: e->rounds[0].tier_state[0] == GZ_SIGN_TIER_SIGNED && e->rounds[2].tier_state[0] == GZ_SIGN_TIER_SIGNED |
| 292 | signing.c:3524 | `+ 1` → `- 1` | tick | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_tick_round_robin: e->rounds[2].state == GZ_SIGN_ROUND_FAILED && e->rounds[0].state == GZ_SIGN_ROUND_ACTIVE |
| 293 | signing.c:3532 | `+ 1` → `- 1` | tick | 12-18 | killed | test_signing_wb test_sv_tick_round_robin: e->rounds[2].state == GZ_SIGN_ROUND_ABORTED && e->rounds[0].state == GZ_SIGN_ROUND_ACTIVE |
| 294 | signing.c:3532 | delete statement | tick | 12-18 | killed | test_signing_wb test_sv_tick_round_robin: e->rounds[0].state == GZ_SIGN_ROUND_ACTIVE && e->rounds[2].state == GZ_SIGN_ROUND_ACTIVE |
| 295 | signing.c:3546 | `+ 1` → `- 1` | tick | 12-18 | killed | test_signing_wb test_sv_tick_round_robin: e->rounds[2].state == GZ_SIGN_ROUND_ABANDONED && e->rounds[0].state == GZ_SIGN_ROUND_UNFINISHED |
| 296 | signing.c:3546 | delete statement | tick | 12-18 | killed | test_signing_wb test_sv_tick_round_robin: e->rounds[0].state == GZ_SIGN_ROUND_UNFINISHED && e->rounds[2].state == GZ_SIGN_ROUND_UNFINISHED |
| 297 | signing.c:3554 | `<` → `<=` | tick | 12-18,12-21 | killed | test_sv_walks_past_count: an Unfinished entry just past the count is not ended by the tick (control: counted, it is) |
| 298 | signing.c:3561 | delete statement | tick | 12-18,12-21 | killed | test_signing_wb test_sv_ended_per_step: count_recs(&h, 1, GZ_SIGN_REC_ROUND_ENDED) == ended + GZ_SIGN_MAX_ROUNDS |
| 299 | signing.c:3563 | delete statement | tick | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | signing.c:3563: tick's only caller is gz_sign_handle (3594), whose next statement is arm_timer (3604); arm_timer is idempotent (timer_on), so the same SET_TIMER lands at the same place in the list. |
| 300 | signing.c:3571 | `>` → `>=` | envelope_of | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_handle_events (a'): a status padded to exactly GZ_SIGN_MAX_MSG bytes is read, one byte more is refused |
| 301 | signing.c:3571 | `\|\|` → `&&` | envelope_of | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_handle_events (a): a received message with its records missing but a length given is refused and counted, never read |
| 302 | signing.c:3571 | `return 0;` → `return 1;` | envelope_of | 12-18,12-21 | equivalent (r1: proof rewritten) | signing.c:3571: gz_sign_decode(b, 1) fails at gz_rmsg_open's len < GZ_RMSG_HEADER before reading anything; the message is counted REJECTED as with 0. |
| 303 | signing.c:3586 | delete statement | gz_sign_handle | 12-18 | equivalent (r1: proof rewritten) | signing.c:3586: members never end a call with no_key = 1; a host may (a 2892 refusal), but it reads no_key only on zero-length sends, each caused by a fresh failure that sets it; 1630 is member-only. |
| 304 | signing.c:3593 | `&&` → `\|\|` | gz_sign_handle | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_handle_events (d): a timer of another module (an id other than the engine's) is not the engine's tick |
| 305 | signing.c:3595 | `&&` → `\|\|` | gz_sign_handle | 12-18 | killed | test_signing_wb test_sv_handle_events (c): an event of another kind whose bytes read as a chain tip past the funding deadline ends nothing |
| 306 | signing.c:3600 | `<` → `<=` | gz_sign_handle | 12-18 | memory-tested | test_signing_wb test_sv_handle_events (b) under ASan+UBSan: the reconnect step reads no slot past the array |
| 307 | signing.c:3601 | `&&` → `\|\|` | gz_sign_handle | 12-18 | killed | test_signing_wb test_sv_handle_events (b): a connection on a link no round is held on resends nothing; the host's link resends the partials |
| 308 | signing.c:3605 | delete statement | gz_sign_handle | 12-18,12-21,12-24 | killed | test_sv_handle_wipes (keys planted before each event kind; every exit path checked) |
| 309 | signing.c:3615 | `\|\|` → `&&` | gz_sign_begin | 12-18,12-21 | killed | test_signing_wb test_sv_arguments: gz_sign_begin with no list |
| 310 | signing.c:3624 | delete statement | gz_sign_begin | 12-18 | equivalent (r1: proof rewritten) | signing.c:3624: pending is zero at every refusal that reaches 3624: zero at entry (adopt, 3150, kept_message and reset clear it), untouched by refusals before 2881, and each refusal after 2881 clears it or goes through adopt. |
| 311 | signing.c:3625 | delete statement | gz_sign_begin | 12-18 | equivalent (r1: proof rewritten) | signing.c:3625: host_begin appends no action before any REFUSED return (actions start at host_begin_tier, after which it returns GZ_OK), so count and used already hold those values. |
| 312 | signing.c:3652 | delete statement | gz_sign_cancel | 12-18 | killed | test_signing_wb test_sv_cancel_checks: list.count == c0 && list.used == u0 |
| 313 | signing.c:3654 | delete statement | gz_sign_cancel | 12-18 | equivalent (r1: proof rewritten) | signing.c:3654: a refused begin can leave no_key 1, but cancel's host path reads it only through host_aborts' emit_send after its own clear (2378), the member path sends nothing, and every later host call that sends clears it first. |
| 314 | signing.c:3661 | `<` → `<=` | gz_sign_cancel | 12-18,12-21,12-24 | killed | test_sv_walks_past_count: gz_sign_cancel closes no signer round for the bytes just past the slots |
| 315 | signing.c:3662 | `&&` → `\|\|` | gz_sign_cancel | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_tick_cancel_refuse: e->rounds[1].nonces_len == n1 && !e->rounds[1].reported |
| 316 | signing.c:3664 | delete statement | gz_sign_cancel | 12-18 | killed | test_signing_wb test_sv_cancel_checks: r->nonces_len == 0 |
| 317 | signing.c:3683 | `<` → `<=` | gz_sign_member_left | 12-18 | killed | test_signing_wb test_sv_member_left_past: r->state == GZ_SIGN_ROUND_FAILED && gz_pset_has(&r->blamed, 1) |
| 318 | signing.c:3689 | delete statement | gz_sign_member_left | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_error_keeps_list: member_left's error leaves the list as it was |
| 319 | signing.c:3691 | delete statement | gz_sign_member_left | 12-18 | equivalent (r1: proof rewritten) | signing.c:3691: as 3654: in host_fail_as nothing reads no_key before host_aborts' per-member clear (2378). |
| 320 | signing.c:3706 | delete statement | gz_sign_commit0_stored | 12-18 | killed | test_signing_wb test_sv_commit0_wipes: list.count == c0 && list.used == u0 && sv_work_clear(h.p[0].e) |
| 321 | signing.c:3708 | delete statement | gz_sign_commit0_stored | 12-18 | equivalent (r1: proof rewritten) | signing.c:3708: no_key may be 1 on entry (after a begin refused at 2892), but this call is host-only and a host reads no_key only on zero-length sends, each from a fresh failure that sets it. |
| 322 | signing.c:3710 | delete statement | gz_sign_commit0_stored | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_commit0_wipes: sv_work_clear(h.p[0].e) |
| 323 | signing.c:3717 | `\|\|` → `&&` | gz_sign_forget_scope | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_arguments: gz_sign_forget_scope with no scope |
| 324 | signing.c:3718 | `<` → `<=` | gz_sign_forget_scope | 12-18 | killed | test_signing_wb test_sv_scope_calls: pk->used == 1 && same(pk->scope, s9, 32) |
| 325 | signing.c:3739 | `<` → `<=` | gz_sign_drop_scope | 12-18 | killed | test_signing_wb test_sv_scope_calls: pr->state == GZ_SIGN_ROUND_ACTIVE && same(pr->def.outer_digest, s9, 32) |
| 326 | signing.c:3741 | `\|\|` → `&&` | gz_sign_drop_scope | 12-18 | killed | test_signing_wb test_sv_scope_calls: h_find(&h, 1, ia) == NULL && h_find(&h, 1, ib) != NULL |
| 327 | signing.c:3746 | delete statement | gz_sign_drop_scope | 12-21,12-24 | killed | test_signing_wb test_sv_scope_calls: h_find(&h, 1, ib) == NULL && sv_n_closed == 1 && sv_closed[0] == 0x55 |
| 328 | signing.c:3748 | delete statement | gz_sign_drop_scope | 12-18 | killed (r1; was equivalent) | test_signing_wb test_sv_drop_scope_close_only (wb_survivors_review.h:571): e->exposed[0].state == GZ_SIGN_ROUND_UNFINISHED |
| 329 | signing.c:3767 | `<` → `<=` | gz_sign_drop_scope | 12-18 | killed | test_signing_wb test_sv_scope_calls: x->state == GZ_SIGN_ROUND_UNFINISHED && !x->save_abandoned |
| 330 | signing.c:3770 | `\|\|` → `&&` | gz_sign_drop_scope | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_scope_calls: x->state == GZ_SIGN_ROUND_ABANDONED && x->save_abandoned |
| 331 | signing.c:3771 | delete statement | gz_sign_drop_scope | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_scope_calls: x->state == GZ_SIGN_ROUND_ABANDONED && x->save_abandoned |
| 332 | signing.c:3777 | `\|\|` → `&&` | gz_sign_forget_kept_unless | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_arguments: gz_sign_forget_kept_unless with no test function |
| 333 | signing.c:3778 | `<` → `<=` | gz_sign_forget_kept_unless | 12-18 | killed | test_signing_wb test_sv_scope_calls: pk->used == 1 && same(pk->scope, s9, 32) |
| 334 | signing.c:3796 | `<` → `<=` | gz_sign_partials_out | 12-18 | killed | test_signing_wb test_sv_scope_calls: gz_sign_partials_out(e, s9) == GZ_SIGN_OUT_NONE |
| 335 | signing.c:3822 | `\|\|` → `&&` | gz_sign_holds_scope | 12-18 | killed | test_signing_wb test_sv_scope_calls: gz_sign_holds_scope(NULL, sa) == 0 && gz_sign_holds_scope(e, NULL) == 0 |
| 336 | signing.c:3822 | `return 0;` → `return 1;` | gz_sign_holds_scope | 12-18 | killed | test_signing_wb test_sv_scope_calls: gz_sign_holds_scope(NULL, sa) == 0 && gz_sign_holds_scope(e, NULL) == 0 |
| 337 | signing.c:3822 | remove `!` | gz_sign_holds_scope | 12-18,12-21 | killed | test_signing_wb test_sv_holds_scope |
| 338 | signing.c:3823 | `<` → `<=` | gz_sign_holds_scope | 12-18,12-21,12-24 | killed | test_sv_holds_scope and test_sv_walks_past_count: an Active round of the scope just past the slots |
| 339 | signing.c:3824 | `!=` → `==` | gz_sign_holds_scope | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_holds_scope |
| 340 | signing.c:3824 | `&&` → `\|\|` | gz_sign_holds_scope | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_holds_scope: 0 for another scope |
| 341 | signing.c:3824 | `return 1;` → `return 0;` | gz_sign_holds_scope | 12-18,12-21 | killed | test_signing_wb test_sv_holds_scope: 1 for a held round's scope |
| 342 | signing.c:3825 | `<` → `<=` | gz_sign_holds_scope | 12-18 | killed | test_signing_wb test_sv_scope_calls: gz_sign_holds_scope(e, s9) == 0 |
| 343 | signing.c:3861 | delete statement | gz_sign_resolve | 12-18 | killed | test_signing_wb test_sv_list_back: list.count == c0 && list.used == u0 |
| 344 | signing.c:3887 | `\|\|` → `&&` | gz_sign_archive_scope | 12-18 | killed | test_signing_wb test_sv_scope_calls: gz_sign_archive_scope(NULL, sa, &list) == GZ_ERR_ARGUMENT && list.count == 0 |
| 345 | signing.c:3898 | delete statement | gz_sign_archive_scope | 12-18 | killed | test_signing_wb test_sv_replay_archived: h_restart(&h, 1) == GZ_OK && gz_sign_archived(h.p[1].e, id) == 1 |
| 346 | signing.c:3902 | delete statement | gz_sign_archive_scope | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_list_back: list.count == c0 && list.used == u0 |
| 347 | signing.c:3931 | delete statement | gz_sign_wipe | 12-18 | killed | test_signing_wb test_sv_wipe_clears: sv_work_clear(e) |
| 348 | signing.c:3932 | delete statement | gz_sign_wipe | 12-18 | killed | test_signing_wb test_sv_wipe_clears: all_zero(e->work_sk, sizeof e->work_sk) |
| 349 | sign_tx.c:22 | `<` → `<=` | block | 12-18,12-21,12-24 | memory-tested | test_round_msg (ASan+UBSan build): ERROR: AddressSanitizer: stack-buffer-overflow |
| 350 | sign_tx.c:24 | `<` → `<=` | block | 12-18,12-21 | memory-tested | test_round_msg (ASan+UBSan build): runtime error: index 64 out of bounds for type 'uint32_t [64]' |
| 351 | sign_tx.c:51 | `<` → `<=` | gz_sign_sha256_write | 12-18,12-21 | equivalent (r1: proof rewritten) | sign_tx.c:51: when 64 - at == len both arms give take = len. |
| 352 | sign_tx.c:63 | `<` → `<=` | gz_sign_sha256_done | 12-18,12-21 | memory-tested | test_round_msg (ASan+UBSan build): runtime error: shift exponent -8 is negative |
| 353 | sign_tx.c:85 | `>=` → `>` | varint | here | killed | test_round_msg test_tx_reader_survivors: a cut at a compact size with crafted bytes after it is refused |
| 354 | sign_tx.c:85 | `return 0;` → `return 1;` | varint | here | memory-tested | test_round_msg under clang MSan (mutation build): use-of-uninitialized-value in tx_scan (sign_tx.c:233), the unset count read at a compact size that ends the buffer |
| 355 | sign_tx.c:89 | `<` → `<=` | varint | 12-18 | equivalent (r1: proof rewritten) | sign_tx.c:89: only a multi-byte compact size ending exactly at len is refused in addition; such a value is >= 0xfd and every caller refuses it anyway (it cannot be 0 or 1 at 108/110/123, nor fit in the bytes left at 118/124/211/233/244, and each count needs bytes after it at 113/228/238). |
| 356 | sign_tx.c:89 | `return 0;` → `return 1;` | varint | 12-18 | killed | test_round_msg test_tx_reader_survivors: the last script length opened as ff with only the lock time after it refused by parse, find_output and inputs |
| 357 | sign_tx.c:101 | `<` → `<=` | gz_sign_tx_parse | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | sign_tx.c:101: only len == 10 differs; after the input count at most 5 bytes are left, so 108 (len - at < 41) refuses either way. Only the reader's output struct differs after a 0 return, which signing.h leaves unspecified and no caller reads. |
| 358 | sign_tx.c:108 | `<` → `<=` | gz_sign_tx_parse | 12-18 | equivalent (r1: proof rewritten) | sign_tx.c:108: with exactly 41 left: the outpoint, a 1-byte script length that must be 0, 4 bytes of sequence, then the output count's varint at at == len refuses (85); a longer script length is refused at 110. |
| 359 | sign_tx.c:108 | `+ 1` → `- 1` | gz_sign_tx_parse | 12-18,12-21 | equivalent (r1: proof rewritten) | sign_tx.c:108: with 39 or 40 bytes left the mutant skips 36 and 110 refuses (2 or 3 bytes < 4); every read stays in bounds; only the output struct after a 0 return differs (unspecified, never read). |
| 360 | sign_tx.c:110 | `<` → `<=` | gz_sign_tx_parse | 12-18,12-21 | equivalent (r1: proof rewritten) | sign_tx.c:110: with exactly 4 bytes left the original reads the sequence and the varint at 113 fails at at == len: 0 either way; only the unread tx->sequence differs. |
| 361 | sign_tx.c:116 | `<` → `<=` | gz_sign_tx_parse | 12-18,12-21 | equivalent (r1: proof rewritten) | sign_tx.c:116: with exactly 8 bytes left the original's varint at 118 fails at at == len: 0 either way, no output field differs. |
| 362 | sign_tx.c:118 | `>` → `>=` | gz_sign_tx_parse | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | sign_tx.c:118: v == len - at leaves at == len and 116, 123 or 128 refuses (no lock time left): 0 either way; only the unread outputs_end differs. |
| 363 | sign_tx.c:123 | `\|\|` → `&&` | gz_sign_tx_parse | here | killed | test_round_msg test_tx_reader_survivors: a witness count other than 1 is refused |
| 364 | sign_tx.c:124 | `>` → `>=` | gz_sign_tx_parse | 12-18 | equivalent (r1: proof rewritten) | sign_tx.c:124: a witness item of v == len - at leaves at == len and 128 (4 bytes of lock time) refuses; nothing is written between. |
| 365 | sign_tx.c:124 | `\|\|` → `&&` | gz_sign_tx_parse | 12-18 | killed | test_round_msg test_tx_reader_survivors: a non-minimal witness item length (fd 2000) refused |
| 366 | sign_tx.c:159 | `<` → `<=` | gz_sign_tx_sighash | here | memory-tested | test_round_msg under ASan+UBSan: "shift exponent 64 is too large" at sign_tx.c:159 (every sighash computes it) |
| 367 | sign_tx.c:196 | `\|\|` → `&&` | gz_sign_tx_verify | here | killed | test_round_msg test_signed_tx_survivors: a signed spend with a byte before its lock time is refused |
| 368 | sign_tx.c:197 | `\|\|` → `&&` | gz_sign_tx_verify | 12-18 | killed | test_round_msg test_signed_tx_survivors: a spend signed over a digest committing to a script of another witness version or push length is not verified |
| 369 | sign_tx.c:197 | `return 0;` → `return 1;` | gz_sign_tx_verify | 12-18 | killed | test_round_msg test_signed_tx_survivors: a spend signed over a digest committing to a script of another witness version or push length is not verified |
| 370 | sign_tx.c:207 | `>=` → `>` | gz_sign_tx_output | 12-18,12-21 | equivalent (r1: proof rewritten) | sign_tx.c:207: at at == outputs_end the second clause (0 < 9) still returns 0. |
| 371 | sign_tx.c:207 | `<` → `<=` | gz_sign_tx_output | 12-18,12-21,12-24 | killed | test_round_msg test_tx_reader_survivors: last output of an empty script (9 bytes) is read |
| 372 | sign_tx.c:207 | `\|\|` → `&&` | gz_sign_tx_output | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | sign_tx.c:207: both callers (signing.c 531, signer/rebuild.c 278) pass a fresh gz_sign_tx_parse result whose outputs end exactly at outputs_end, where both clauses hold together. |
| 373 | sign_tx.c:209 | `<` → `<=` | gz_sign_tx_output | 12-18,12-21 | memory-tested | test_round_msg (ASan+UBSan build): runtime error: shift exponent 64 is too large for 64-bit type 'long unsigned int' |
| 374 | sign_tx.c:211 | `\|\|` → `&&` | gz_sign_tx_output | here | equivalent (r1: proof rewritten) | sign_tx.c:211: both callers pass a fresh parse result; the parse read the same canonical sizes and bounded each script inside outputs_end, so the varint never fails here and v <= outputs_end - at. |
| 375 | sign_tx.c:211 | `return 0;` → `return 1;` | gz_sign_tx_output | here | equivalent (r1: proof rewritten) | sign_tx.c:211: for a parse result the guarded condition is never true (row above), so the return is never reached. |
| 376 | sign_tx.c:227 | `<` → `<=` | tx_scan | 12-18 | equivalent (r1: proof rewritten) | sign_tx.c:227: only len == 10 is refused in addition, and after the input count at most 5 bytes are left, so the original refuses it at 230 (len - at < 36). |
| 377 | sign_tx.c:227 | `>` → `>=` | tx_scan | 12-18 | killed | test_round_msg: a legacy transaction of exactly 100,000 bytes is read (test_tx_reader_survivors, test_tx_scan_survivors) |
| 378 | sign_tx.c:227 | `\|\|` → `&&` | tx_scan | 12-18,12-21 | killed | test_round_msg test_tx_reader_survivors: 100,001-byte transaction refused, 100,000 read |
| 379 | sign_tx.c:227 | `return 0;` → `return 1;` | tx_scan | 12-18,12-21,12-24 | killed | test_round_msg test_tx_reader_survivors: a witness-serialised funding transaction is refused |
| 380 | sign_tx.c:228 | `>` → `>=` | tx_scan | 12-18,12-21,12-24 | equivalent (r1: proof rewritten) | sign_tx.c:228: n == len inputs need 41n > len bytes, so tx_scan returns 0 either way; only the caller's ins buffer after -1 differs, which no caller reads (1144 checks the same bytes first, 3178 then has n_fin 0, signer/round.c refuses). |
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
| 392 | sign_tx.c:242 | `<` → `<=` | tx_scan | 12-18 | memory-tested | test_round_msg under ASan+UBSan: "shift exponent 64 is too large" at sign_tx.c:242 |
| 393 | sign_tx.c:244 | `>` → `>=` | tx_scan | 12-18 | equivalent (r1: proof rewritten) | sign_tx.c:244: v == len - at leaves at == len, so 248 (or the next output's 241) refuses; only *amount/*script written on a 0 return differ (unspecified; the only caller, 1141, returns at once). |
| 394 | sign_tx.c:244 | `\|\|` → `&&` | tx_scan | 12-18,12-21 | killed | test_round_msg test_tx_reader_survivors: non-minimal script length refused |
| 395 | sign_tx.c:244 | `return 0;` → `return 1;` | tx_scan | 12-18,12-21,12-24 | killed | test_round_msg test_tx_reader_survivors: non-minimal / overlong script length refused |
| 396 | sign_tx.c:307 | `<` → `<=` | gz_sign_decode | 12-18,12-21 | memory-tested | test_round_msg, the 256-entry nonce list under ASan+UBSan: the decoder's entry table is not written past its 256 places |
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
| 415 | round_msg.c:327 | `<` → `<=` | gz_rmsg_propose_encode | 12-18,12-21,12-24 | memory-tested | test_round_msg (ASan+UBSan build): runtime error: index 8 out of bounds for type 'uint32_t [8]' |
| 416 | round_msg.c:366 | delete statement | gz_rmsg_nonces_decode | 12-18,12-21 | killed | test_round_msg test_codec_survivors: a refused round_nonces leaves an empty view |
| 417 | round_msg.c:387 | `>` → `>=` | gz_rmsg_all_nonces_decode | 12-18,12-21 | killed | test_round_msg test_codec_survivors: an item of 1,001 signers is read |
| 418 | round_msg.c:387 | `\|\|` → `&&` | gz_rmsg_all_nonces_decode | 12-18,12-21,12-24 | killed | test_round_msg test_codec_survivors: a last item of no signers is refused |
| 419 | round_msg.c:434 | delete statement | gz_rmsg_ack_decode | 12-18,12-21,12-24 | killed | test_round_msg test_codec_survivors: round_ack view keeps nothing of an earlier factory_funded |
| 420 | round_msg.c:474 | `>` → `>=` | gz_rmsg_abort_decode | 12-18,12-21,12-24 | killed | test_round_msg test_codec_survivors: '~' (0x7e) is printable, 0x7f is not |
