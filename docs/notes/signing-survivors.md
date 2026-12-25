# The signing tool's surviving mutants on main

Built on tentative owner decisions (2026-12-07); to be compared with the owner's final answers.

Written 2026-12-25 (job sigsurv). Sources: the nightly deep checks' signing shards on main, runs 50285336584 (2026-12-18, commit b27df777, the shards that finished), 50807331109 (2026-12-21, 384761d7) and 51585885193 (2026-12-24, d9cbcc75), plus this job's own runs of the tool on today's main (`tools/signing-mutants.py mutants --names`).

## The night of 2026-12-24

The run's summary counts 116 survivors (96 in `signing.c`, 12 in `sign_tx.c`, 8 in `round_msg.c`). Those are the SURVIVOR lines of the three signing shards that finished: 10, 11 and 12 of 16, with 32, 41 and 43 survivors in 236, 283 and 326 minutes. Shards 13 and 14 hit the run's deadline after 118 and 79 minutes. Before they stopped they printed 33 more survivors (24 and 9), which the summary does not count. That makes 149 in all (129, 12, 8), and every one is listed below under its name on main. The other 11 signing shards did not run that night.

## Mapping to main

The 2026-12-24 nightly ran before #211 (DG-2, the explanation records) was merged. #211 changed 147 lines of `signing.c`, so the nightly's `signing.c` line numbers do not name today's mutants. `sign_tx.c` and `round_msg.c` are unchanged. Each night's mutant was mapped to today's mutant with the same line text and the same mutation (difflib over the file's lines). One old survivor's line changed under #211 (old 1670, `&&` → `||`), so it has no mutant on main. #211's new lines give 51 mutants that no night ran. No mutant has a killed verdict in one night and a survived verdict in another.

On main the tool makes 2781 mutants: `signing.c` 2271, `round_msg.c` 291, `sign_tx.c` 219. 955 of them were never run by any night (shards that timed out), and this job runs them in batches (see "Still to run").

## #211's explanation records

None of the nightly's `signing.c` survivors (the summary's 96, or all 129) lies in a line #211 added or changed. #211 merged after the run, and on main no survivor's line holds a rule code, a trace or a diagnostic call. One survivor is in a reason-code line: 892 (`exposed[i].why = 0` deleted, when a slot is freed). It is listed below under its class. So there is nothing to split between API-contract reasons and cosmetic ones: the reason codes the tests below assert (`GZ_SIGN_WHY_*` from `check_def`) are API contract, and no survivor was triaged as cosmetic.

## Classes

- **killed**: a test added here kills it (named: test, function). Each was checked by building the mutant (`GZ_MUTATION_BUILD`) and running the named test, and each assertion carries `/* Kills NAME. */`.
- **equivalent**: no input can tell the mutant from the original. A one-line proof is given.
- **memory-only** (D-sigsurv-3): the mutant reads or writes one entry past a count (or past an array at its ceiling) and changes no outcome. The entry past the count is zero, because definitions and tables are cleared before use, and the loop body skips a zero entry. Only ASan or valgrind sees it, and the mutation build runs neither. These are not claimed equivalent.
- **memory-tested**: a memory-only mutant now killed by a test run under ASan+UBSan (`GZ_SANITIZE=ON`), or for an uninitialised read under clang MSan; the sanitizer's report is named. The mutation build itself runs no sanitizer, so these need the ASan subset (D-sigsurv-8).
- **open**: not classified. The only open rows are the three proposed for the owner (see below and the PR body).
- **unreachable**: the line checks a library result that fails only on arguments the engine never passes. Keep it: the checklist requires checking the library's results.
- **dead code**: the mutated value is never read. A follow-up can delete it.
- No survivor so far shows a defect.
- `gz_sign_handle`'s final key wipe (3605): every exit path wipes; the delete is killed by `test_sv_handle_wipes`, which puts real keys in the work area before each event and reads it back after the call.
- Rows left **open** with "proposed for the owner" are listed with their reasons in the PR body; they are not triaged.
- `gz_sign_holds_scope` (D-sigsurv-5): the code is right; its header comment is corrected and the behaviour pinned (`test_sv_holds_scope`).

A name is the tool's own (`FILE:LINE OP`). The tool's triage list has no form for these names yet (D-sigsurv-1), so the proofs live here, and no runner reads this file.

## Totals

420 survivors on main; dead-code 2, equivalent 119, killed 262, memory-tested 32, open 3, unreachable 2

## Still to run

- 902 of the 955 mutants no night ran have not been run on main yet (this job ran 53).
- 185 of the 185 survivors seen only on 2026-12-18 (older code) have not been rerun on main yet; until then they are listed above as survivors.
- Both lists go to GitHub's runners with `tools/signing-mutants.py mutants --names FILE` (D-sigsurv-6).

## The table

"survived in": the nights (12-18, 12-21, 12-24) and this job's run on main ("here") whose run of the mutant survived.

| # | file:line | mutation | function | survived in | class | killing test, or proof |
|---|---|---|---|---|---|---|
| 1 | signing.c:187 | `<` → `<=` | emit_send_r | 12-18,12-21 | equivalent | every message the engine sends has records after its 38-byte header: len == GZ_RMSG_HEADER never reaches emit_send_r |
| 2 | signing.c:213 | remove `!` | needs_tick | 12-18,12-21,12-24 | equivalent | a host never holds an exposure entry: save_exposure runs on the member's signing path only (member_all_nonces) and the load refuses an exposure record on a host (replay, GZ_SIGN_REC_EXPOSURE) |
| 3 | signing.c:214 | `==` → `!=` | needs_tick | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_needs_tick: 1 with a member exposure unsettled, 0 when none |
| 4 | signing.c:214 | `return 1;` → `return 0;` | needs_tick | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_needs_tick: 1 with a member exposure unsettled |
| 5 | signing.c:293 | delete statement | drop_keys | 12-18 | equivalent | drop_keys clears a public key (no secret); its only reader (make_nonce's key-hook path) runs after hold_keys(factory) took the keys afresh in the same operation, which rewrites it |
| 6 | signing.c:294 | delete statement | drop_keys | 12-18 | equivalent | public key only; read only while the factory key is held (keys_held == KEYS_BOTH, hold_keys(factory), host_begin's take_keys(factory)), each after a take_keys that rewrote it |
| 7 | signing.c:295 | delete statement | drop_keys | 12-18 | equivalent | public key only; every reader follows a take_keys that succeeded in the same operation and rewrote it (both ways write it) |
| 8 | signing.c:309 | delete statement | take_keys | 12-18,12-21 | equivalent | take_keys is only reached with nothing held: sign_env takes only at KEYS_NONE, hold_keys only below what it asks (all four callers ask for both; KEYS_CONTRIBUTION is held only inside sign_env and the replay's S5 check, which call no hold_keys), and every call and replay step drops before the next |
| 9 | signing.c:358 | `return 0;` → `return 1;` | signed_by | 12-18 | killed | test_signing_wb test_sv_signed_envelope: a message without record 240 is signed by no one |
| 10 | signing.c:385 | `return 0;` → `return 1;` | sign_env | 12-21,12-24 | killed | test_signing_wb test_sv_signed_envelope: no key from the hook: no signature, nothing to send |
| 11 | signing.c:401 | `return 0;` → `return 1;` | msg_end_signed | 12-18 | killed | test_signing_wb test_sv_signed_envelope: a message the writer could not hold: nothing to send |
| 12 | signing.c:419 | `>=` → `>` | gz_sign_item_set_tx | 12-21,12-24 | killed | test_signing_wb test_sv_round_id_spent: gz_sign_item_set_tx refuses an index past the items, nothing written |
| 13 | signing.c:422 | delete statement | gz_sign_item_set_tx | 12-18 | killed | test_sv_set_tx_refused_empties |
| 14 | signing.c:423 | delete statement | gz_sign_item_set_tx | 12-18 | killed | test_sv_set_tx_refused_empties |
| 15 | signing.c:453 | `\|\|` → `&&` | check_def | 12-21,12-24 | killed | test_signing_wb test_sv_definition: 1 and 0 participants refused before the position is set |
| 16 | signing.c:454 | `\|\|` → `&&` | check_def | 12-21,12-24 | killed | test_signing_wb test_sv_definition: 0 and MAX+1 tiers refused |
| 17 | signing.c:465 | `+ 1` → `- 1` | check_def | 12-21 | killed | test_signing_wb test_sv_definition: a contribution key equal to the next participant's factory key refused |
| 18 | signing.c:493 | `>=` → `>` | check_def | 12-21,12-24 | equivalent | tiers never decrease, so an item in tier n_tiers leaves prev_tier >= n_tiers and the end check (prev_tier != n_tiers - 1) refuses the definition; nothing in the loop is indexed by tier |
| 19 | signing.c:496 | `\|\|` → `&&` | check_def | 12-18 | memory-tested | test_signing_wb test_sv_definition under ASan+UBSan: an item of 66 signers is refused before its signer list is read past its array |
| 20 | signing.c:498 | `>=` → `>` | check_def | 12-21 | memory-tested | test_signing_wb test_sv_signer_ceiling under ASan+UBSan: a signer index of 65 is refused before it indexes the participants |
| 21 | signing.c:515 | `\|\|` → `&&` | check_def | 12-21,12-24 | killed | test_signing_wb test_sv_definition: a spent or funding script whose second byte is not 0x20 refused |
| 22 | signing.c:527 | `<` → `<=` | check_def | 12-18 | killed | test_sv_parent_past_count (parent moved past the count, its id still cached) |
| 23 | signing.c:528 | `\|\|` → `&&` | check_def | 12-21 | equivalent | differs only for j == i with item i's own txid as what it spends, which is impossible (a txid hashes the outpoint it spends) |
| 24 | signing.c:542 | `\|\|` → `&&` | check_def | 12-18 | killed | test_signing_wb test_sv_definition: a definition with a tier holding no item is refused |
| 25 | signing.c:567 | delete statement | hash_items | 12-21,12-24 | killed | test_signing_wb test_sv_round_id_spent: an item that does not parse hashes the zero outpoint, not the item before it's |
| 26 | signing.c:630 | `>` → `>=` | keep_clock | 12-18 | equivalent | with m == keep_mono the sum adds 0 |
| 27 | signing.c:630 | `&&` → `\|\|` | keep_clock | 12-18 | killed | test_signing_wb test_sv_keep_clock_and_inputs: the keep clock's first reading is the wall time, never the monotonic clock's value |
| 28 | signing.c:632 | delete statement | keep_clock | 12-18 | killed | test_signing_wb test_sv_keep_clock_and_inputs: after the first reading the monotonic progress counts while the wall clock stands still |
| 29 | signing.c:633 | `>` → `>=` | keep_clock | 12-18 | equivalent | with w == keep_now the assignment changes nothing |
| 30 | signing.c:650 | delete statement | filter_positions | 12-21,12-24 | equivalent | `(void)e;` only marks a parameter used: deleting it changes no code the compiler emits |
| 31 | signing.c:652 | `<` → `<=` | filter_positions | 12-21,12-24 | memory-tested | test_close_round (ASan+UBSan build): runtime error: index 32 out of bounds for type 'uint8_t [32]' |
| 32 | signing.c:659 | `<` → `<=` | known_exactly | 12-18 | equivalent | the two arms are equal when n_known == GZ_SIGN_MAX_KNOWN |
| 33 | signing.c:660 | `<` → `<=` | known_exactly | 12-18 | killed | test_signing_wb test_sv_ceilings: with the exact list full, an identifier equal to the bytes just past the list is not known exactly (never a false yes) |
| 34 | signing.c:681 | `<` → `<=` | add_known | 12-21,12-24 | memory-tested | test_close_round (ASan+UBSan build): runtime error: index 10 out of bounds for type 'uint32_t [10]' |
| 35 | signing.c:688 | `\|\|` → `&&` | settled | 12-18 | killed | test_sv_evict_settled_states |
| 36 | signing.c:727 | `\|\|` → `&&` | port_open | 12-21,12-24 | killed | test_sv_port_open_answers |
| 37 | signing.c:743 | `<` → `<=` | keep_exposed_state | 12-18 | memory-tested | test_signing_wb test_sv_loops_at_ceilings (b) under ASan+UBSan: keep_exposed_state with 4096 entries reads none past the table |
| 38 | signing.c:753 | `<` → `<=` | exposed_of | 12-18 | memory-tested | test_signing_wb test_sv_loops_at_ceilings (b) under ASan+UBSan: exposed_of with 4096 entries reads none past the table |
| 39 | signing.c:770 | delete statement | drop_exposure | 12-21,12-24 | equivalent | add_exposure rewrites every field of the record (funding txid, vout, tree digest) when it takes the emptied place; nothing reads past the count |
| 40 | signing.c:771 | delete statement | drop_exposure | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_exposure_place: a new exposure entry carries no stale save-at-resume mark |
| 41 | signing.c:777 | `<` → `<=` | evicted | 12-18,12-21,12-24 | memory-tested | test_signing_wb test_sv_ceilings under ASan+UBSan: evicted() with 4096 exposures reads none past the table |
| 42 | signing.c:778 | `&&` → `\|\|` | evicted | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_evicted: only a settled entry of another round is evicted |
| 43 | signing.c:790 | `<` → `<=` | keep_round | 12-18 | killed | test_signing_wb test_sv_ceilings: with every kept place used, the oldest kept round is the one replaced |
| 44 | signing.c:793 | `<` → `<=` | keep_round | 12-18 | equivalent | kept seqs are distinct (next_seq only grows; reset_rounds clears kept together with next_seq), so < and <= pick the same oldest |
| 45 | signing.c:795 | delete statement | keep_round | 12-18 | killed | test_signing_wb test_sv_ceilings: a kept round of a full round keeps its answered, acked and excused sets, tiers done and item signers |
| 46 | signing.c:802 | `<` → `<=` | keep_round | 12-18,12-21,12-24 | memory-tested | test_signing_wb test_sv_ceilings under ASan+UBSan: keep_round of a round at every ceiling reads no entry past its array |
| 47 | signing.c:803 | `<` → `<=` | keep_round | 12-18,12-21,12-24 | memory-tested | test_signing_wb test_sv_ceilings under ASan+UBSan: keep_round of a round at every ceiling reads no entry past its array |
| 48 | signing.c:805 | `<` → `<=` | keep_round | 12-18,12-21,12-24 | memory-tested | test_signing_wb test_sv_ceilings under ASan+UBSan: keep_round of a round at every ceiling reads no entry past its array |
| 49 | signing.c:806 | delete statement | keep_round | 12-18 | killed | test_signing_wb test_sv_ceilings: a kept round keeps every item's tier, the last at the last tier |
| 50 | signing.c:807 | `<` → `<=` | keep_round | 12-18 | memory-tested | test_signing_wb test_sv_ceilings under ASan+UBSan: keep_round of a round at every ceiling reads no entry past its array |
| 51 | signing.c:822 | `<` → `<=` | take_slot | 12-21 | equivalent | seqs in the slots are distinct (each round takes ++next_seq in load_round, 1253), so < and <= pick the same round |
| 52 | signing.c:823 | delete statement | take_slot | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_take_slot: every slot running, a new round gets no slot and nothing is pushed out |
| 53 | signing.c:825 | `<` → `<=` | take_slot | 12-18,12-21,12-24 | equivalent | same: distinct seqs |
| 54 | signing.c:835 | `==` → `!=` | take_slot | 12-21,12-24 | killed | test_signing_wb test_sv_take_slot: a host keeps an evicted round only if Complete, Done or Failed, never a running one |
| 55 | signing.c:837 | delete statement | take_slot | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_take_slot: the slot taken from an evicted round comes back cleared (Free); adopt overwrites it whole, so in the engine the memset is a defence only |
| 56 | signing.c:846 | delete statement | adopt | 12-18,12-21,12-24 | equivalent | pending holds no secret when adopted (nonces are made in the slot afterwards) and each user of pending clears it first (load_round 1116, kept_message 2787, host_begin 2881) |
| 57 | signing.c:889 | `>` → `>=` | add_exposure | 12-21 | equivalent | the two arms are equal when n_fin == GZ_SIGN_FUND_INPUTS_KEPT |
| 58 | signing.c:891 | delete statement | add_exposure | 12-18,12-21,12-24 | equivalent | a new place is all zero (reset_rounds and drop_exposure clear it; GZ_SIGN_ROUND_FREE is 0), and an entry is re-added only for its own held round's next exposure record, whose state is already Free |
| 59 | signing.c:892 | delete statement | add_exposure | 12-18,12-21,12-24 | equivalent | a new place is all zero (reset_rounds, drop_exposure), and only a held round re-adds its entry: why and ticks change only for rounds out of memory (keep_exposed_state, the tick, drop_scope), which save no exposure record |
| 60 | signing.c:900 | `<` → `<=` | exposure_meta | 12-18 | killed | test_signing_wb test_sv_slots_one_too_far: a round's lobby and time are not written to a place past the exposure count holding its identifier |
| 61 | signing.c:903 | `<` → `<=` | exposure_meta | 12-18 | equivalent | with since_ms == x->since_ms the assignment changes nothing |
| 62 | signing.c:923 | `<` → `<=` | exposure_room | 12-21 | memory-tested | test_signing_wb test_sv_loops_at_ceilings (b) under ASan+UBSan: exposure_room with 4096 entries reads none past the table |
| 63 | signing.c:933 | `<` → `<=` | unresolved | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_slots_one_too_far: the bytes past the slot array, made to read as a Complete round, are not listed unresolved |
| 64 | signing.c:938 | delete statement | unresolved | 12-18 | killed | test_signing_wb test_sv_build_inputs: each unresolved outpoint is written whole (stale bytes in the list before the call) |
| 65 | signing.c:943 | `<` → `<=` | unresolved | 12-18 | memory-tested | test_signing_wb test_sv_loops_at_ceilings (b) under ASan+UBSan: unresolved() with 4096 entries reads none past the table |
| 66 | signing.c:957 | `<` → `<=` | nonce_deadline | 12-21 | equivalent | t == 1 is set to 1 |
| 67 | signing.c:959 | `>` → `>=` | nonce_deadline | 12-18,12-21,12-24 | equivalent | t == 0xffffffff is returned as 0xffffffff either way |
| 68 | signing.c:965 | delete statement | link_to | 12-18,12-21,12-24 | killed | test_sv_link_to: a link filled before holds this party's key after link_to |
| 69 | signing.c:978 | `<` → `<=` | shares_input | 12-18 | killed | test_signing_wb test_sv_keep_clock_and_inputs: H11's shared input counts only the first n inputs of the entry |
| 70 | signing.c:979 | `<` → `<=` | shares_input | 12-18 | killed | test_signing_wb test_sv_keep_clock_and_inputs: H11's shared input counts only the round's first n_fin inputs |
| 71 | signing.c:1025 | `<` → `<=` | h11_refuses | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_slots_one_too_far: the bytes past the slot array, made to read as a round of the same lobby on the same funding transaction, do not make H11 refuse (the same round in a slot does) |
| 72 | signing.c:1037 | `<` → `<=` | h11_refuses | 12-21,12-24 | killed | test_signing_wb test_sv_slots_one_too_far: the place just past the exposure count, made to read as an entry of the same lobby on the same funding transaction, does not make H11 refuse (counted, it does) |
| 73 | signing.c:1041 | `\|\|` → `&&` | h11_refuses | 12-18,12-21,12-24 | killed | test_sv_h11_dead_exposed |
| 74 | signing.c:1070 | `<` → `<=` | lobby_abandoned | 12-21 | killed | test_sv_past_items_and_slots (a): an Abandoned round of the lobby just past the slots |
| 75 | signing.c:1075 | `<` → `<=` | lobby_abandoned | 12-18,12-21,12-24 | killed | test_sv_past_items_and_slots (a): an Abandoned entry just past the count |
| 76 | signing.c:1116 | delete statement | load_round | 12-18,12-21,12-24 | equivalent | pending is zero at every load_round call (each user zeroes it after: 846, 1782, 2809, 3150, host_begin's failure paths), except host_begin's own read-back, whose fields (def and check_def's outputs) load_round writes again from the same proposal |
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
| 89 | signing.c:1188 | `<` → `<=` | load_round | 12-18 | equivalent | the extra pass t = n_tiers compares tier_sizes[n_tiers] (0: the decoder clears the proposal, round_msg.c:205) with the items our own builder put in tier n_tiers, each refused by check_def (493): it refuses only definitions check_def refuses |
| 90 | signing.c:1205 | `<` → `<=` | load_round | 12-18 | killed | test_sv_close_c10_slots |
| 91 | signing.c:1212 | `<` → `<=` | load_round | 12-21 | killed | test_sv_close_c10_slots: a creation entry on the close outpoint just past the count |
| 92 | signing.c:1214 | `\|\|` → `&&` | load_round | 12-18,12-21,12-24 | equivalent | the extra BUSY (a close exposure, unresolved, on this outpoint) is exactly CLOSE_PRIOR_UNHELD's condition, returned earlier in the same branch |
| 93 | signing.c:1215 | `\|\|` → `&&` | load_round | 12-18,12-21,12-24 | equivalent | the close entries it stops skipping are refused only when Unfinished, Complete or Active on this outpoint, which CLOSE_PRIOR_UNHELD (1173) refused busy already; other entries pass the same tests as before |
| 94 | signing.c:1237 | `<` → `<=` | load_round | 12-18 | killed | test_sv_c7_nonce_step_rounds (b) |
| 95 | signing.c:1239 | `\|\|` → `&&` | load_round | 12-18 | killed | test_sv_c7_nonce_step_rounds (a) |
| 96 | signing.c:1243 | remove `!` | load_round | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_supersede_other_tree: a newer attempt with another tree supersedes a nonce-step round |
| 97 | signing.c:1273 | `return 0;` → `return 1;` | make_nonce | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_nonce_needs_keys: no nonce without this party's keys |
| 98 | signing.c:1312 | delete statement | make_nonce | 12-21 | equivalent | deletes GZ_SIGN_DECLASSIFY, a no-op outside the ctime build ((void) casts) |
| 99 | signing.c:1317 | `return 0;` → `return 1;` | make_nonce | 12-18,12-21,12-24 | unreachable | keypair_sec, musig_nonce_gen and pubnonce_serialize fail only on arguments the engine never passes (a keypair take_keys checked with keypair_pub, the round's keyagg cache, a fresh pubnonce); keep: the checklist requires checking the library's results |
| 100 | signing.c:1339 | `return 0;` → `return 1;` | make_session | 12-18,12-21,12-24 | unreachable | musig_nonce_agg and musig_nonce_process fail only on illegal arguments (every nonce parsed above, the round's keyagg cache); keep: the library's results are checked by rule |
| 101 | signing.c:1389 | `<` → `<=` | held_digest | 12-18,12-21,12-24 | equivalent | held_digest is taken for members only (j >= 1), never at position 0 (signers[0] is the host, check_def) |
| 102 | signing.c:1417 | `<` → `<=` | build_abort | 12-18,12-21,12-24 | killed | test_sv_past_items_and_slots (b): the per-item abort list with the buffer ending where it ends (a write past the buffer; dies in Release too) |
| 103 | signing.c:1418 | `>=` → `>` | build_abort | 12-18,12-21,12-24 | equivalent | build_abort counts this member's own items (r->me >= 1), never at position 0 |
| 104 | signing.c:1429 | `<` → `<=` | build_all_nonces | 12-18 | killed | test_signing_wb test_sv_loops_at_ceilings (a): round_all_nonces of a 512-item round, the bytes past the item array looking like an item of the tier: the same bytes as for item 0 alone |
| 105 | signing.c:1435 | `<` → `<=` | build_all_nonces | 12-18 | memory-tested | test_signing_wb test_sv_loops_at_ceilings (a) under ASan: the entry for the look-alike item past the array is written past the exactly sized message (heap-buffer-overflow) |
| 106 | signing.c:1437 | `<` → `<=` | build_all_nonces | 12-18,12-21 | equivalent | build_all_nonces is for member j >= 1, never at position 0 |
| 107 | signing.c:1455 | `return 0;` → `return 1;` | build_result | 12-18 | equivalent | every caller asks only for a tier holding items of j (count_items > 0: 2342, 2473, last_tier_of), and 68 bytes per item (at most 32, check_def 546) always fit the scratch |
| 108 | signing.c:1527 | `&&` → `\|\|` | hold_keys | 12-18,12-21,12-24 | equivalent | every hold_keys caller passes factory = 1 (1620, 1958, 2305, 2502), so !factory is 0 and the term is keys_held == KEYS_CONTRIBUTION, never so at a hold_keys call (see 309) |
| 109 | signing.c:1527 | `\|\|` → `&&` | hold_keys | 12-18,12-21,12-24 | equivalent | with both keys held it takes them again for the same scope and terms (member_propose and host_begin hold the new round's, the only holders at a hold_keys call): the same keys, dropped by the caller as before |
| 110 | signing.c:1527 | remove `!` | hold_keys | 12-18 | equivalent | factory is always 1 (see &&->\|\|): the term becomes keys_held == KEYS_CONTRIBUTION, never so at a hold_keys call |
| 111 | signing.c:1553 | `<` → `<=` | skip_empty_tiers | 12-18 | equivalent | every caller passes t < n_tiers and the loop returns at the last tier, so t == n_tiers is never reached |
| 112 | signing.c:1554 | delete statement | skip_empty_tiers | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_skip_empty_tiers: an empty tier is marked done |
| 113 | signing.c:1555 | `==` → `!=` | skip_empty_tiers | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_skip_empty_tiers: skips exactly the tiers with none of the member's items |
| 114 | signing.c:1555 | `+ 1` → `- 1` | skip_empty_tiers | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_skip_empty_tiers: from tier 1 lands on tier 2 |
| 115 | signing.c:1556 | delete statement | skip_empty_tiers | 12-18,12-21 | killed | test_signing_wb test_sv_skip_empty_tiers: the search moves past an empty tier |
| 116 | signing.c:1578 | delete statement | started_record | 12-18 | equivalent | (void)e; generates no code |
| 117 | signing.c:1610 | delete statement | member_begin_tier | 12-18 | killed | test_signing_wb test_sv_begin_tier: em.st == GZ_OK && r->tier == 1 && r->tier_state[0] == GZ_SIGN_TIER_DONE |
| 118 | signing.c:1626 | `<` → `<=` | member_begin_tier | 12-18,12-21 | killed | test_sv_past_items_and_slots (c): an own item just past the items gets no nonce |
| 119 | signing.c:1628 | `<` → `<=` | member_begin_tier | 12-18,12-21,12-24 | equivalent | member_begin_tier is a member's (r->me >= 1), never at position 0 |
| 120 | signing.c:1629 | delete statement | member_begin_tier | 12-21 | killed | test_signing_wb test_sv_begin_tier: em.st == GZ_ERR_ARGUMENT && r->state == GZ_SIGN_ROUND_ACTIVE |
| 121 | signing.c:1639 | delete statement | member_begin_tier | 12-18 | equivalent | member_begin_tier's callers: member_propose (1812) holds the keys already (took 0: put_keys does nothing); member_result (2083) returns to member_message, then gz_sign_handle's drop_keys (3605, tested) with only arm_timer between; gz_sign_resume (3400) always has output or an error after it, so it breaks to drop_keys (3412) or fail_engine |
| 122 | signing.c:1698 | delete statement | member_fail | 12-18 | equivalent | no_key is 0 here: each call clears it at its start, a signing failure hands its empty message to emit_send at once (which clears it) or fails the engine, and a refused port nonce returns before signing |
| 123 | signing.c:1710 | delete statement | send_abort_for | 12-18 | equivalent | no_key is 0 here (as for 1698: cleared at each call's start and by emit_send after any failed signing; otherwise the engine failed) |
| 124 | signing.c:1727 | delete statement | member_answer_known | 12-18,12-21,12-24 | equivalent | no_key is 0 here: gz_sign_handle zeroes it (3586) and the known-round branch of member_propose (decode, hash, verify33) sets nothing; a stale 1 would change only how a zero length reads, and build_abort's length is 0 only when its signature fails, which sets no_key itself |
| 125 | signing.c:1756 | `\|\|` → `&&` | member_propose | 12-21,12-24 | killed | test_signing_wb test_sv_evidence_same_len: other proposal bytes of the same length under the host's signature are evidence (S6) |
| 126 | signing.c:1757 | remove `!` | member_propose | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_evidence_once: other proposal bytes under the host's signature are counted as evidence |
| 127 | signing.c:1758 | delete statement | member_propose | 12-18,12-21 | killed | test_signing_wb test_sv_evidence_once: the evidence is counted once |
| 128 | signing.c:1782 | delete statement | member_propose | 12-21 | equivalent | pending holds no secret here and every user of pending clears it before filling it (2787, member_propose) |
| 129 | signing.c:1788 | delete statement | member_propose | 12-18,12-21 | equivalent | the only caller (gz_sign_handle) drops the keys right after this return |
| 130 | signing.c:1809 | `<` → `<=` | member_propose | 12-18 | memory-tested | test_signing_wb under ASan+UBSan, any round the white-box suite runs: rounds[8] is past the slot array |
| 131 | signing.c:1813 | delete statement | member_propose | 12-18,12-21,12-24 | equivalent | member_propose is reached only from gz_sign_handle (3592), whose drop_keys (3605) runs next with only arm_timer, which uses no key, between |
| 132 | signing.c:1834 | `return 0;` → `return 1;` | exposure_record | 12-18 | equivalent | every item of a held round parsed in check_def (508 refuses one that does not), and the bytes do not change, so this parse never fails |
| 133 | signing.c:1840 | `<` → `<=` | exposure_record | 12-18 | memory-tested | test_signing_wb under ASan+UBSan, any exposure record saved: the time is written into its 8 bytes only (UBSan: shift by -8) |
| 134 | signing.c:1858 | delete statement | save_exposure | 12-21 | killed | test_sv_release_and_exposure (an own item unreadable: no record, no entry) |
| 135 | signing.c:1876 | `>=` → `>` | member_all_nonces | 12-18 | memory-tested | test_signing_wb test_sv_loops_at_ceilings (c) under ASan+UBSan: round_all_nonces for the tier past the last of a 4-tier round reads nothing |
| 136 | signing.c:1898 | `>=` → `>` | member_all_nonces | 12-18 | killed | test_sv_all_nonces_index_past (look-alike item past the count, nonces signed for its index) |
| 137 | signing.c:1901 | `<` → `<=` | member_all_nonces | 12-18 | equivalent | check_def requires signers[0] = 0, the host (491); member_all_nonces runs for members only, so a member's position is >= 1 or -1, never 0 |
| 138 | signing.c:1932 | `<` → `<=` | member_all_nonces | 12-18 | memory-tested | test_signing_wb test_sv_loops_at_ceilings (b) under ASan+UBSan: the C7 check before the partials with all 4096 exposure places used reads none past the table |
| 139 | signing.c:1963 | `&&` → `\|\|` | member_all_nonces | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_reserve_design2_only: a round that is not design 2 signs and completes whatever the reserve hook says |
| 140 | signing.c:1976 | `<` → `<=` | member_all_nonces | 12-18 | equivalent | check_def makes signers[0] the host (0) and the list strictly rising, and a member's me is >= 1 (S5), so a member's pos_of is never 0 |
| 141 | signing.c:1984 | delete statement | member_all_nonces | 12-18,12-21,12-24 | equivalent | no_key is 0 here: gz_sign_handle zeroes it, and nothing on the way (member_message, the checks, hold_keys, sign_item) sets it (only sign_env and sign_digest do); after it only `len` is read |
| 142 | signing.c:1986 | delete statement | member_all_nonces | 12-18 | equivalent | member_all_nonces runs only from member_message under gz_sign_handle, whose drop_keys (3605) follows; nothing after it in the call takes or uses a key |
| 143 | signing.c:2004 | `>=` → `>` | check_result | 12-18,12-21 | equivalent | a tier result holds 1 to 256 entries (record 6) and no item is in tier n_tiers, so the count check refuses tier == n_tiers |
| 144 | signing.c:2007 | `>=` → `>` | check_result | 12-18,12-21 | killed | test_sv_result_index_past: a host-signed result naming index n_items for an own item's final signature |
| 145 | signing.c:2007 | `<` → `<=` | check_result | 12-18 | equivalent | check_result runs on members only (2058, 3214); signers[0] is the host and the list rises, so a member's pos_of is never 0 |
| 146 | signing.c:2032 | `>=` → `>` | save_signed | 12-18,12-21,12-24 | equivalent | a member's own items (r->me >= 1) are never at position 0; the host counts every item |
| 147 | signing.c:2048 | `<` → `<=` | member_result | 12-18,12-21,12-24 | equivalent | with t == n_tiers, r->tier > t is false (a tier index is below n_tiers), so the resend branch is not taken either way and the next line returns for t >= n_tiers; the one extra read of tier_state[n_tiers] stays inside the round and its value cannot matter |
| 148 | signing.c:2048 | `>` → `>=` | member_result | 12-18,12-21,12-24 | equivalent | r->tier == t would need tier_state[t] both DONE and NONCES |
| 149 | signing.c:2049 | `&&` → `\|\|` | member_result | 12-18 | killed | test_signing_wb test_sv_ack_checks (c): a result for the tier a member is collecting nonces in makes no nonce resend |
| 150 | signing.c:2058 | `>` → `>=` | member_result | 12-18 | killed | test_signing_wb test_sv_result_size: a host-signed result of exactly GZ_SIGN_MAX_LIST68_MSG bytes is taken |
| 151 | signing.c:2102 | delete statement | member_refuse_ack | 12-18,12-21 | killed | test_signing_wb test_sv_tick_cancel_refuse: h.builder.m_n_outcomes[1] == m0 + 1 && h.builder.m_outcomes[1][m0] == GZ_SIGN_OUTCOME_RETRY |
| 152 | signing.c:2133 | `>` → `>=` | member_complete | 12-18,12-21 | killed | test_signing_wb test_sv_complete_gate: a host-signed round_complete of exactly GZ_SIGN_MAX_SMALL_MSG bytes is acked |
| 153 | signing.c:2133 | `\|\|` → `&&` | member_complete | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_complete_gate: a round Unfinished after its last result does not ack a later round_complete |
| 154 | signing.c:2171 | `&&` → `\|\|` | member_complete | 12-21 | equivalent | inside via_port, port_open(e, r) == 1 only with a non-zero sg_handle, so the two forms agree |
| 155 | signing.c:2179 | delete statement | member_complete | 12-18 | killed | test_signing_wb test_sv_ack_checks (a): keys that change under the scope before the ack is signed give no ack (the ack's expected key) |
| 156 | signing.c:2182 | delete statement | member_complete | 12-18,12-21 | equivalent | no_key is 0 between steps: each signature that fails sets it and is consumed and cleared at once (emit_send_r, 2185), so this clear finds it 0 |
| 157 | signing.c:2190 | `<` → `<=` | member_complete | 12-18,12-21 | killed | test_signing_wb test_sv_ack_checks (b): a depth of GZ_TREE_MAX_DEPTH is saved as no depth (fails closed) |
| 158 | signing.c:2270 | `\|\|` → `&&` | member_message | 12-18,12-21,12-24 | equivalent | every message decoder requires record 2, so round_id is never NULL here, and FUNDED reaches no case below |
| 159 | signing.c:2290 | `<=` → `<` | member_message | 12-18,12-21 | killed | test_signing_wb test_sv_gave_up_size: a host abort of exactly GZ_SIGN_MAX_SMALL_MSG bytes to a Complete member is taken |
| 160 | signing.c:2292 | delete statement | member_message | 12-18,12-21,12-24 | equivalent | the deleted break falls through into `default: break;`, which does nothing more |
| 161 | signing.c:2308 | delete statement | host_begin_tier | 12-18 | equivalent | host_begin_tier's both callers hold the keys before it (host_begin 2867, host_combine 2502): took is 0 and put_keys does nothing |
| 162 | signing.c:2319 | `<` → `<=` | members_missing | 12-18 | killed | test_signing_wb test_sv_blame_and_missing: gz_pset_empty(&miss) |
| 163 | signing.c:2323 | `<` → `<=` | members_missing | 12-18,12-21 | killed | test_sv_walks_past_count: members_missing with a member named just past an item's signers |
| 164 | signing.c:2340 | `<` → `<=` | host_send_results | 12-18,12-21,12-24 | equivalent | the extra pass t = n_tiers sends only if count_items(r, j, n_tiers) > 0, i.e. some item of the round in tier n_tiers, which check_def refuses (493); a kept round rebuilt for an answer has the tiers keep_round copied |
| 165 | signing.c:2368 | `<` → `<=` | may_have_released | 12-18 | killed | test_sv_release_and_exposure (a signed state past the last tier) |
| 166 | signing.c:2378 | delete statement | host_aborts | 12-18,12-21,12-24 | equivalent | a stale no_key changes only how a zero length reads (emit_send); host_abort_for's length is 0 only when its signature fails, which sets no_key itself |
| 167 | signing.c:2435 | `\|\|` → `&&` | host_combine_held | 12-18,12-21,12-24 | equivalent | the host's PSIG slots are empty at entry and the members' all filled, so slots_full(...) equals sign_item's result |
| 168 | signing.c:2453 | delete statement | host_combine_held | 12-21 | equivalent | host_combine_held runs only under host_combine's hold_keys (2502), so sign_env has own == 0 (384) and never reads the message's purpose |
| 169 | signing.c:2504 | delete statement | host_combine | 12-18,12-21,12-24 | equivalent | host_combine's callers drop at the end of the same call (gz_sign_handle 3605, gz_sign_commit0_stored 3710); in the tick only resends follow (one combine a tick), and a key the host still holds is its long-term contribution key, the same in every scope (check_def 455: host_key is participant 0's), so the bytes it signs are the same |
| 170 | signing.c:2512 | `<` → `<=` | exact_items | 12-18,12-21,12-24 | killed | test_sv_walks_past_count: exact_items with an item of j just past the items |
| 171 | signing.c:2513 | `<` → `<=` | exact_items | 12-18,12-21,12-24 | equivalent | exact_items is for member j >= 1, never at position 0 |
| 172 | signing.c:2525 | `<` → `<=` | early_nonces | 12-18 | killed | test_signing_wb test_sv_early_nonces: a tier past the last is never early (its nonces are ignored, nothing fails) |
| 173 | signing.c:2564 | `return 0;` → `return 1;` | host_nonces_complete | 12-18,12-21 | dead-code | host_nonces_complete's result is read by no one (both callers, 2482 and 2559, cast it to void); a follow-up can make it void |
| 174 | signing.c:2569 | `<` → `<=` | host_nonces_complete | 12-18 | equivalent | participant n_participants is never a signer (check_def: every signer < n_participants), so host_distribute's count_items is 0 and it returns; nothing is indexed by q |
| 175 | signing.c:2570 | `return 1;` → `return 0;` | host_nonces_complete | 12-18 | dead-code | as 2564: the result is never read |
| 176 | signing.c:2635 | `<` → `<=` | holds_nonces_of | 12-18,12-21,12-24 | killed | test_sv_walks_past_count: holds_nonces_of with an item of j without a nonce just past the items |
| 177 | signing.c:2637 | `<` → `<=` | holds_nonces_of | 12-18 | equivalent | j is the sender's index, >= 1 (host_message returns on j == 0); signers[0] is the host and the list rises, so pos_of(j) is never 0 |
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
| 192 | signing.c:2787 | delete statement | kept_message | 12-18 | equivalent | pending is all zero outside an engine call (every user clears it on the way out, 2809), so the clear before the rebuild changes nothing |
| 193 | signing.c:2791 | `<` → `<=` | kept_message | 12-18,12-21,12-24 | equivalent | the extra copy writes e->pending's participant n_participants: below the ceiling a participant past the count, which the answer never reads; at 65 it lands in pending's terms_digest and funding_txid (signing.h 352-354), which no answer reads; kept_message clears pending at its end (2809) |
| 194 | signing.c:2792 | `<` → `<=` | kept_message | 12-18,12-21,12-24 | open | proposed for the owner (see the PR body) |
| 195 | signing.c:2794 | delete statement | kept_message | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_kept_answers: em.st == GZ_OK && list.count == 4 |
| 196 | signing.c:2795 | `<` → `<=` | kept_message | 12-18,12-21,12-24 | open | proposed for the owner (see the PR body) |
| 197 | signing.c:2799 | `<` → `<=` | kept_message | 12-18 | memory-tested | test_signing_wb test_sv_kept_answers under the Debug ASan+UBSan build: index 4 out of bounds for type uint8_t [4] in kept_message (a tier bit past the count; tier_state[4] is the round id's first byte, which the Release build does not show) |
| 198 | signing.c:2805 | delete statement | kept_message | 12-18 | equivalent | no_key is 0 here (as for 1698); the host's kept answer makes no nonce |
| 199 | signing.c:2807 | delete statement | kept_message | 12-18 | killed | test_signing_wb test_sv_walks_past_count: the kept_message control (one kept message listed, em.st GZ_OK) |
| 200 | signing.c:2809 | delete statement | kept_message | 12-18,12-21,12-24 | equivalent | pending holds only a public copy of a kept round here and every user clears it before filling it (2787) |
| 201 | signing.c:2826 | `\|\|` → `&&` | host_begin | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_host_abort_signed: hr->state == GZ_SIGN_ROUND_FAILED && !h.p[0].e->failed |
| 202 | signing.c:2840 | delete statement | host_begin | 12-18 | killed | test_signing_wb test_sv_begin_refusals: e0->counters[GZ_SIGN_COUNT_IGNORED] == ign + 1 |
| 203 | signing.c:2844 | `\|\|` → `&&` | host_begin | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_begin_refusals: e0->attempt_counter == ac0 |
| 204 | signing.c:2846 | `<` → `<=` | host_begin | 12-18,12-21 | killed | test_signing_wb test_sv_nonces_due_one_tick: nonces due in exactly one tick begin |
| 205 | signing.c:2869 | delete statement | host_begin | 12-18,12-21 | equivalent | every e->prop field a builder reads is assigned on the lines after; the rest is not read for a host proposal |
| 206 | signing.c:2877 | delete statement | host_begin | 12-18 | equivalent | the fields bin leaves unset after the memset (exposures, unresolved, prior) are read by the shipped builders only on a member's proposal (signslot.c and closeslot.c take the host branch first); the clang MSan mutation run of test_signing_wb saw no uninitialized read |
| 207 | signing.c:2881 | delete statement | host_begin | 12-18,12-21 | equivalent | r is the pending scratch, zero at every host_begin: adopt clears it after copying, every refusal after this line clears it, and nothing before this line writes it |
| 208 | signing.c:2901 | delete statement | host_begin | 12-18,12-21,12-24 | equivalent | r here is the pending scratch (host_begin builds into it before adopt copies it to a slot): memset at each use (3624) and never holds a nonce, a key or a signer handle |
| 209 | signing.c:2902 | delete statement | host_begin | 12-18,12-21,12-24 | equivalent | host_begin returns GZ_ERR_REFUSED to gz_sign_begin, whose drop_keys (3621) runs next |
| 210 | signing.c:2928 | `<` → `<=` | report_of | 12-18,12-21,12-24 | killed | test_sv_walks_past_count: a Retry outcome blames none named just past the participants |
| 211 | signing.c:2930 | delete statement | report_of | 12-18,12-21,12-24 | equivalent | every field of the outcome is assigned before it is handed to the hook |
| 212 | signing.c:2963 | `return 0;` → `return 1;` | host_tick_due | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_tick_round_robin: e->rounds[0].state == GZ_SIGN_ROUND_FAILED |
| 213 | signing.c:2968 | `return 1;` → `return 0;` | host_tick_due | 12-18 | killed | test_signing_wb test_sv_tick_round_robin: e->rounds[1].state == GZ_SIGN_ROUND_ACTIVE |
| 214 | signing.c:3016 | delete statement | host_tick_resend | 12-21 | equivalent | no_key is 0 here (as for 1698); the host's step timer makes no nonce |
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
| 226 | signing.c:3078 | delete statement | fail_engine | 12-18 | equivalent | reset_rounds runs only from gz_sign_load_begin (3337), at a call's start, when no key is held: every public call ends in drop_keys or fail_engine (checked after every call by the world's w_keys_wiped) |
| 227 | signing.c:3116 | `\|\|` → `&&` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 1, mp, sv_rb[0], n, h.p[1].n_recs) != GZ_OK |
| 228 | signing.c:3116 | `return 0;` → `return 1;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: sv_restart_edit(&h, 1, mp, h.p[1].recs[mp].b, h.p[1].recs[mp].len - 1, (size_t)mp + 1) != GZ_OK |
| 229 | signing.c:3137 | delete statement | replay | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_load_drops_keys: no key is left after a load call that refuses an earlier epoch's round |
| 230 | signing.c:3146 | `return 0;` → `return 1;` | replay | 12-18,12-21 | equivalent | a proposal record replayed as accepted stays pending without its round_started: the next batch (3349) or resume (load_have_prop) refuses it as CORRUPT either way |
| 231 | signing.c:3148 | delete statement | replay | 12-18 | killed | test_signing_wb test_sv_load_drops_keys: no key is left after a load call that takes a saved round up |
| 232 | signing.c:3149 | `\|\|` → `&&` | replay | 12-18 | equivalent | load_round writes r->id only on success, so after a failed load r->id is zero and the second test is the first's consequence |
| 233 | signing.c:3163 | `&&` → `\|\|` | replay | 12-18,12-21,12-24 | memory-tested | test_signing_wb under the Debug ASan+UBSan build: index 9 out of bounds for type 'gz_sign_round_t [8]' in replay (GZ_SIGN_MAX_ROUNDS=8 build) |
| 234 | signing.c:3168 | `>=` → `>` | replay | 12-18 | equivalent | count_items for tier n_tiers is 0 and the list holds at least one entry, so the tier == n_tiers case is refused by the count test either way |
| 235 | signing.c:3168 | `\|\|` → `&&` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 1, ms0, sv_rb[0], n, h.p[1].n_recs) != GZ_OK |
| 236 | signing.c:3168 | `return 0;` → `return 1;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 1, ms0, sv_rb[0], n, h.p[1].n_recs) != GZ_OK |
| 237 | signing.c:3179 | `>` → `>=` | replay | 12-18,12-21,12-24 | equivalent | with k == 0 both arms give 0 |
| 238 | signing.c:3186 | `>` → `>=` | replay | 12-18 | equivalent | at equality the assignment stores the value already held |
| 239 | signing.c:3193 | `&&` → `\|\|` | replay | 12-18 | killed | test_signing_wb test_sv_replay_exposure_full: st == GZ_OK && h.p[1].e->exposures_lost && h.p[1].e->n_exposures == GZ_SIGN_MAX_EXPOSURES |
| 240 | signing.c:3206 | `return 0;` → `return 1;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: sv_restart_edit(&h, 1, msg0, h.p[1].recs[msg0].b, h.p[1].recs[msg0].len - 1, (size_t)msg0 + 1) != GZ_OK |
| 241 | signing.c:3210 | `\|\|` → `&&` | replay | 12-21 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 0, hsg0, sv_rb[0], n, (size_t)hsg0 + 1) != GZ_OK |
| 242 | signing.c:3210 | `return 0;` → `return 1;` | replay | 12-21,12-24 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 0, hsg0, sv_rb[0], n, (size_t)hsg0 + 1) != GZ_OK |
| 243 | signing.c:3211 | `>=` → `>` | replay | 12-18,12-21,12-24 | equivalent | a member's own items (r->me >= 1) are never at position 0; the host counts every item |
| 244 | signing.c:3212 | `return 0;` → `return 1;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 0, hsg0, sv_rb[0], n, (size_t)hsg0 + 1) != GZ_OK |
| 245 | signing.c:3214 | `>` → `>=` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 1, msg0, sv_rb[0], n, h.p[1].n_recs) == GZ_OK |
| 246 | signing.c:3216 | delete statement | replay | 12-21,12-24 | killed | test_signing_wb test_sv_replay_round_records: memcmp(h_find(&h, 1, id)->result_msg[0], res, rl) == 0) |
| 247 | signing.c:3222 | `>=` → `>` | replay | 12-18,12-21 | equivalent | items[n] of a freshly loaded def is zero: an entry naming it gives an empty transaction, which attach refuses (CORRUPT) either way |
| 248 | signing.c:3222 | `\|\|` → `&&` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 0, hsg0, sv_rb[0], n, (size_t)hsg0 + 1) != GZ_OK |
| 249 | signing.c:3222 | `return 0;` → `return 1;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 0, hsg0, sv_rb[0], n, (size_t)hsg0 + 1) != GZ_OK |
| 250 | signing.c:3224 | `return 0;` → `return 1;` | replay | 12-18 | killed | test_signing_wb test_sv_replay_round_records: n && sv_restart_edit(&h, 0, hsg0, sv_rb[0], n, (size_t)hsg0 + 1) != GZ_OK |
| 251 | signing.c:3232 | `&&` → `\|\|` | replay | 12-18,12-21,12-24 | equivalent | at a SIGNED record a held round is Active or Unfinished, and a member's round is set Complete right after, so both forms set the same state |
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
| 299 | signing.c:3563 | delete statement | tick | 12-18,12-21,12-24 | equivalent | tick's only caller is gz_sign_handle, which calls arm_timer with the same emit after every event (3604) and nothing between changes timer_on or needs_tick |
| 300 | signing.c:3571 | `>` → `>=` | envelope_of | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_handle_events (a'): a status padded to exactly GZ_SIGN_MAX_MSG bytes is read, one byte more is refused |
| 301 | signing.c:3571 | `\|\|` → `&&` | envelope_of | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_handle_events (a): a received message with its records missing but a length given is refused and counted, never read |
| 302 | signing.c:3571 | `return 0;` → `return 1;` | envelope_of | 12-18,12-21 | equivalent | a length of 1 is below the 38-byte header, so gz_sign_decode refuses it (gz_rmsg_open) and the message is counted rejected, exactly as for 0 |
| 303 | signing.c:3586 | delete statement | gz_sign_handle | 12-18 | equivalent | no_key is 0 at every API entry: each failed signature that sets it is consumed and cleared within the same call (emit_send_r, 2185) |
| 304 | signing.c:3593 | `&&` → `\|\|` | gz_sign_handle | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_handle_events (d): a timer of another module (an id other than the engine's) is not the engine's tick |
| 305 | signing.c:3595 | `&&` → `\|\|` | gz_sign_handle | 12-18 | killed | test_signing_wb test_sv_handle_events (c): an event of another kind whose bytes read as a chain tip past the funding deadline ends nothing |
| 306 | signing.c:3600 | `<` → `<=` | gz_sign_handle | 12-18 | memory-tested | test_signing_wb test_sv_handle_events (b) under ASan+UBSan: the reconnect step reads no slot past the array |
| 307 | signing.c:3601 | `&&` → `\|\|` | gz_sign_handle | 12-18 | killed | test_signing_wb test_sv_handle_events (b): a connection on a link no round is held on resends nothing; the host's link resends the partials |
| 308 | signing.c:3605 | delete statement | gz_sign_handle | 12-18,12-21,12-24 | killed | test_sv_handle_wipes (keys planted before each event kind; every exit path checked) |
| 309 | signing.c:3615 | `\|\|` → `&&` | gz_sign_begin | 12-18,12-21 | killed | test_signing_wb test_sv_arguments: gz_sign_begin with no list |
| 310 | signing.c:3624 | delete statement | gz_sign_begin | 12-18 | equivalent | pending is zero at every gz_sign_begin: adopt clears it after copying it to a slot, and every refusal of host_begin after its first write clears it |
| 311 | signing.c:3625 | delete statement | gz_sign_begin | 12-18 | equivalent | host_begin appends no action before its last refusal, so count and used are already the values saved |
| 312 | signing.c:3652 | delete statement | gz_sign_cancel | 12-18 | killed | test_signing_wb test_sv_cancel_checks: list.count == c0 && list.used == u0 |
| 313 | signing.c:3654 | delete statement | gz_sign_cancel | 12-18 | equivalent | no_key is 0 at every call's start: the previous call cleared it in emit_send after a failed signing or failed the engine (refused by the failed check above) |
| 314 | signing.c:3661 | `<` → `<=` | gz_sign_cancel | 12-18,12-21,12-24 | killed | test_sv_walks_past_count: gz_sign_cancel closes no signer round for the bytes just past the slots |
| 315 | signing.c:3662 | `&&` → `\|\|` | gz_sign_cancel | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_tick_cancel_refuse: e->rounds[1].nonces_len == n1 && !e->rounds[1].reported |
| 316 | signing.c:3664 | delete statement | gz_sign_cancel | 12-18 | killed | test_signing_wb test_sv_cancel_checks: r->nonces_len == 0 |
| 317 | signing.c:3683 | `<` → `<=` | gz_sign_member_left | 12-18 | killed | test_signing_wb test_sv_member_left_past: r->state == GZ_SIGN_ROUND_FAILED && gz_pset_has(&r->blamed, 1) |
| 318 | signing.c:3689 | delete statement | gz_sign_member_left | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_error_keeps_list: member_left's error leaves the list as it was |
| 319 | signing.c:3691 | delete statement | gz_sign_member_left | 12-18 | equivalent | no_key is 0 at every call's start (as for 3654); the host's member_left makes no nonce |
| 320 | signing.c:3706 | delete statement | gz_sign_commit0_stored | 12-18 | killed | test_signing_wb test_sv_commit0_wipes: list.count == c0 && list.used == u0 && sv_work_clear(h.p[0].e) |
| 321 | signing.c:3708 | delete statement | gz_sign_commit0_stored | 12-18 | equivalent | no_key is 0 at every API entry: each failed signature that sets it is consumed and cleared within the same call (emit_send_r, 2185) |
| 322 | signing.c:3710 | delete statement | gz_sign_commit0_stored | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_commit0_wipes: sv_work_clear(h.p[0].e) |
| 323 | signing.c:3717 | `\|\|` → `&&` | gz_sign_forget_scope | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_arguments: gz_sign_forget_scope with no scope |
| 324 | signing.c:3718 | `<` → `<=` | gz_sign_forget_scope | 12-18 | killed | test_signing_wb test_sv_scope_calls: pk->used == 1 && same(pk->scope, s9, 32) |
| 325 | signing.c:3739 | `<` → `<=` | gz_sign_drop_scope | 12-18 | killed | test_signing_wb test_sv_scope_calls: pr->state == GZ_SIGN_ROUND_ACTIVE && same(pr->def.outer_digest, s9, 32) |
| 326 | signing.c:3741 | `\|\|` → `&&` | gz_sign_drop_scope | 12-18 | killed | test_signing_wb test_sv_scope_calls: h_find(&h, 1, ia) == NULL && h_find(&h, 1, ib) != NULL |
| 327 | signing.c:3746 | delete statement | gz_sign_drop_scope | 12-21,12-24 | killed | test_signing_wb test_sv_scope_calls: h_find(&h, 1, ib) == NULL && sv_n_closed == 1 && sv_closed[0] == 0x55 |
| 328 | signing.c:3748 | delete statement | gz_sign_drop_scope | 12-18 | equivalent | the slot was just zeroed: the rest of the body takes the Free branch, keep_exposed_state matches no exposure (round id zero, which no exposure carries), and the wipe and memset of a zeroed slot change nothing |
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
| 351 | sign_tx.c:51 | `<` → `<=` | gz_sign_sha256_write | 12-18,12-21 | equivalent | at 64 - at == len both arms take len bytes |
| 352 | sign_tx.c:63 | `<` → `<=` | gz_sign_sha256_done | 12-18,12-21 | memory-tested | test_round_msg (ASan+UBSan build): runtime error: shift exponent -8 is negative |
| 353 | sign_tx.c:85 | `>=` → `>` | varint | here | killed | test_round_msg test_tx_reader_survivors: a cut at a compact size with crafted bytes after it is refused |
| 354 | sign_tx.c:85 | `return 0;` → `return 1;` | varint | here | memory-tested | test_round_msg under clang MSan (mutation build): use-of-uninitialized-value in tx_scan (sign_tx.c:233), the unset count read at a compact size that ends the buffer |
| 355 | sign_tx.c:89 | `<` → `<=` | varint | 12-18 | equivalent | refuses only a compact size ending exactly at the end; every caller then needs at least the 4-byte lock time (the final len - at == 4, or 235, 241), so the original refuses too |
| 356 | sign_tx.c:89 | `return 0;` → `return 1;` | varint | 12-18 | killed | test_round_msg test_tx_reader_survivors: the last script length opened as ff with only the lock time after it refused by parse, find_output and inputs |
| 357 | sign_tx.c:101 | `<` → `<=` | gz_sign_tx_parse | 12-18,12-21,12-24 | equivalent | a 10-byte transaction cannot hold one input and one output: refused at line 108 either way |
| 358 | sign_tx.c:108 | `<` → `<=` | gz_sign_tx_parse | 12-18 | equivalent | refuses only exactly 41 bytes left after the input count = outpoint, empty script and sequence with no output count: the output count's varint refuses either way |
| 359 | sign_tx.c:108 | `+ 1` → `- 1` | gz_sign_tx_parse | 12-18,12-21 | equivalent | the 36+1+4 bound is re-checked by varint (at < len) and the 4-byte sequence check at line 110: same refusals |
| 360 | sign_tx.c:110 | `<` → `<=` | gz_sign_tx_parse | 12-18,12-21 | equivalent | exactly 4 bytes left = the sequence and nothing after: the output count's varint refuses at line 113 either way |
| 361 | sign_tx.c:116 | `<` → `<=` | gz_sign_tx_parse | 12-18,12-21 | equivalent | exactly 8 bytes left = an amount and no script length: varint refuses at line 118 either way |
| 362 | sign_tx.c:118 | `>` → `>=` | gz_sign_tx_parse | 12-18,12-21,12-24 | equivalent | a script taking every byte left leaves no lock time: refused at line 128 (or 116/123) either way |
| 363 | sign_tx.c:123 | `\|\|` → `&&` | gz_sign_tx_parse | here | killed | test_round_msg test_tx_reader_survivors: a witness count other than 1 is refused |
| 364 | sign_tx.c:124 | `>` → `>=` | gz_sign_tx_parse | 12-18 | equivalent | refuses only a witness item taking every byte left, which leaves no lock time: refused by line 128 either way |
| 365 | sign_tx.c:124 | `\|\|` → `&&` | gz_sign_tx_parse | 12-18 | killed | test_round_msg test_tx_reader_survivors: a non-minimal witness item length (fd 2000) refused |
| 366 | sign_tx.c:159 | `<` → `<=` | gz_sign_tx_sighash | here | memory-tested | test_round_msg under ASan+UBSan: "shift exponent 64 is too large" at sign_tx.c:159 (every sighash computes it) |
| 367 | sign_tx.c:196 | `\|\|` → `&&` | gz_sign_tx_verify | here | killed | test_round_msg test_signed_tx_survivors: a signed spend with a byte before its lock time is refused |
| 368 | sign_tx.c:197 | `\|\|` → `&&` | gz_sign_tx_verify | 12-18 | killed | test_round_msg test_signed_tx_survivors: a spend signed over a digest committing to a script of another witness version or push length is not verified |
| 369 | sign_tx.c:197 | `return 0;` → `return 1;` | gz_sign_tx_verify | 12-18 | killed | test_round_msg test_signed_tx_survivors: a spend signed over a digest committing to a script of another witness version or push length is not verified |
| 370 | sign_tx.c:207 | `>=` → `>` | gz_sign_tx_output | 12-18,12-21 | equivalent | at == outputs_end leaves 0 < 9 bytes: the second clause refuses the same calls |
| 371 | sign_tx.c:207 | `<` → `<=` | gz_sign_tx_output | 12-18,12-21,12-24 | killed | test_round_msg test_tx_reader_survivors: last output of an empty script (9 bytes) is read |
| 372 | sign_tx.c:207 | `\|\|` → `&&` | gz_sign_tx_output | 12-18,12-21,12-24 | equivalent | on a parsed transaction at only lands on output boundaries, the last being outputs_end, where both clauses hold |
| 373 | sign_tx.c:209 | `<` → `<=` | gz_sign_tx_output | 12-18,12-21 | memory-tested | test_round_msg (ASan+UBSan build): runtime error: shift exponent 64 is too large for 64-bit type 'long unsigned int' |
| 374 | sign_tx.c:211 | `\|\|` → `&&` | gz_sign_tx_output | here | equivalent | every caller (signing.c check_def, signer/rebuild.c) passes gz_sign_tx_parse's own result: parse read these same compact sizes minimally and bounded each script by the end its loop stopped at (outputs_end), so neither check can fail here |
| 375 | sign_tx.c:211 | `return 0;` → `return 1;` | gz_sign_tx_output | here | equivalent | as 211 `\|\|`: for gz_sign_tx_parse's own result (every caller's) the condition before it is never true |
| 376 | sign_tx.c:227 | `<` → `<=` | tx_scan | 12-18 | equivalent | refuses only a transaction of exactly 10 bytes, and the smallest legacy transaction the reader can take is 60 (4 + 1 + 41 + 1 + 9 + 4) |
| 377 | sign_tx.c:227 | `>` → `>=` | tx_scan | 12-18 | killed | test_round_msg: a legacy transaction of exactly 100,000 bytes is read (test_tx_reader_survivors, test_tx_scan_survivors) |
| 378 | sign_tx.c:227 | `\|\|` → `&&` | tx_scan | 12-18,12-21 | killed | test_round_msg test_tx_reader_survivors: 100,001-byte transaction refused, 100,000 read |
| 379 | sign_tx.c:227 | `return 0;` → `return 1;` | tx_scan | 12-18,12-21,12-24 | killed | test_round_msg test_tx_reader_survivors: a witness-serialised funding transaction is refused |
| 380 | sign_tx.c:228 | `>` → `>=` | tx_scan | 12-18,12-21,12-24 | equivalent | n == len inputs cannot fit (each input is at least 41 bytes): refused at line 230 either way |
| 381 | sign_tx.c:228 | `\|\|` → `&&` | tx_scan | 12-18,12-21 | killed | test_round_msg test_tx_reader_survivors: non-minimal input count refused |
| 382 | sign_tx.c:228 | `return 0;` → `return 1;` | tx_scan | here | killed | test_round_msg test_tx_reader_survivors: non-minimal input count refused |
| 383 | sign_tx.c:230 | `<` → `<=` | tx_scan | here | equivalent | refuses only an input with exactly 36 bytes left; the original then reads the script length at the end, where varint refuses (85) |
| 384 | sign_tx.c:230 | `return 0;` → `return 1;` | tx_scan | here | killed | test_round_msg test_tx_scan_survivors: every proper prefix refused by both legacy readers |
| 385 | sign_tx.c:233 | `>` → `>=` | tx_scan | 12-18 | equivalent | refuses only an input script reaching exactly the end; the original then needs the 4-byte sequence (235) and refuses |
| 386 | sign_tx.c:233 | `\|\|` → `&&` | tx_scan | 12-18 | killed | test_round_msg test_tx_scan_survivors: an input script length as a non-minimal compact size is refused |
| 387 | sign_tx.c:233 | `return 0;` → `return 1;` | tx_scan | 12-18 | killed | test_round_msg test_tx_scan_survivors: every proper prefix refused |
| 388 | sign_tx.c:234 | delete statement | tx_scan | 12-18,12-21,12-24 | killed | test_round_msg test_tx_reader_survivors: an input with a script (legacy spend) read past whole |
| 389 | sign_tx.c:235 | `<` → `<=` | tx_scan | 12-18,12-21,12-24 | equivalent | exactly 4 bytes left = the sequence and nothing after: refused at line 230 or 238 either way |
| 390 | sign_tx.c:235 | `return 0;` → `return 1;` | tx_scan | 12-18,12-21,12-24 | killed | test_round_msg test_tx_reader_survivors: cut after an input's script refused |
| 391 | sign_tx.c:241 | `return 0;` → `return 1;` | tx_scan | 12-18 | killed | test_round_msg test_tx_scan_survivors: a cut inside an output's amount is refused |
| 392 | sign_tx.c:242 | `<` → `<=` | tx_scan | 12-18 | memory-tested | test_round_msg under ASan+UBSan: "shift exponent 64 is too large" at sign_tx.c:242 |
| 393 | sign_tx.c:244 | `>` → `>=` | tx_scan | 12-18 | equivalent | refuses only a script taking every byte left, which leaves no lock time: the final len - at == 4 refuses either way |
| 394 | sign_tx.c:244 | `\|\|` → `&&` | tx_scan | 12-18,12-21 | killed | test_round_msg test_tx_reader_survivors: non-minimal script length refused |
| 395 | sign_tx.c:244 | `return 0;` → `return 1;` | tx_scan | 12-18,12-21,12-24 | killed | test_round_msg test_tx_reader_survivors: non-minimal / overlong script length refused |
| 396 | sign_tx.c:307 | `<` → `<=` | gz_sign_decode | 12-18,12-21 | memory-tested | test_round_msg, the 256-entry nonce list under ASan+UBSan: the decoder's entry table is not written past its 256 places |
| 397 | sign_tx.c:311 | `==` → `!=` | gz_sign_decode | 12-18,12-21,12-24 | equivalent | gz_rmsg_partial_sigs_decode and gz_rmsg_tier_result_decode are the same function (list68, round_msg.c:411-412) |
| 398 | round_msg.c:31 | `return 0;` → `return 1;` | gz_rmsg_header | 12-18,12-21 | killed | test_round_msg test_codec_survivors: header writer one byte short returns 0 |
| 399 | round_msg.c:62 | `<=` → `<` | bigsize_read | 12-18 | killed | test_round_msg test_rmsg_edge_survivors: 0xffff in the five-byte BigSize refused (E_BIGSIZE), 0x10001 read |
| 400 | round_msg.c:73 | delete statement | bigsize_put | 12-18 | killed | test_round_msg test_rmsg_edge_survivors: a type of 2^32 written as ff + eight bytes big-endian |
| 401 | round_msg.c:82 | `<=` → `<` | gz_rmsg_reserve | 12-18 | killed | test_round_msg test_rmsg_edge_survivors: the writer refuses a type equal to the last |
| 402 | round_msg.c:85 | `<` → `<=` | gz_rmsg_reserve | 12-18,12-21 | killed | test_round_msg test_codec_survivors: empty record filling the room exactly fits |
| 403 | round_msg.c:191 | `return 0;` → `return 1;` | distribution_ok | 12-18 | killed | test_round_msg test_rmsg_edge_survivors: a distribution with 8 bytes after its one output refused by the encoder |
| 404 | round_msg.c:197 | `>` → `>=` | distribution_ok | 12-18,12-21,12-24 | killed | test_round_msg test_codec_survivors: encoder refuses a distribution with no output |
| 405 | round_msg.c:259 | delete statement | gz_rmsg_propose_decode | 12-18,12-21,12-24 | killed | test_round_msg test_codec_survivors: decoded proposal carries the distribution (p.distribution) |
| 406 | round_msg.c:260 | delete statement | gz_rmsg_propose_decode | 12-18,12-21 | equivalent | m (and so m->p) is zeroed at round_msg.c:205 before any field is set |
| 407 | round_msg.c:293 | `\|\|` → `&&` | gz_rmsg_propose_encode | 12-18 | killed | test_round_msg test_rmsg_edge_survivors: encode(NULL) answers 0 (the mutant reads through NULL and crashes) |
| 408 | round_msg.c:293 | `return 0;` → `return 1;` | gz_rmsg_propose_encode | 12-18 | killed | test_round_msg test_rmsg_edge_survivors: each missing argument encodes nothing (0) |
| 409 | round_msg.c:297 | `>` → `>=` | gz_rmsg_propose_encode | 12-18,12-21,12-24 | killed | test_round_msg test_codec_survivors: 1,000 close amounts encode, 1,001 do not |
| 410 | round_msg.c:297 | `\|\|` → `&&` | gz_rmsg_propose_encode | 12-18,12-21 | killed | test_round_msg test_codec_survivors: zero close amounts refused |
| 411 | round_msg.c:298 | `>` → `>=` | gz_rmsg_propose_encode | 12-18 | killed | test_round_msg test_rmsg_edge_survivors: close answers of exactly 1,000,000 bytes encoded, 1,000,001 not |
| 412 | round_msg.c:298 | `\|\|` → `&&` | gz_rmsg_propose_encode | 12-18 | killed | test_round_msg test_rmsg_edge_survivors: close answers length without bytes refused (the mutant copies from NULL and crashes) |
| 413 | round_msg.c:301 | `>` → `>=` | gz_rmsg_propose_encode | 12-21,12-24 | equivalent | n_slot_kinds > 1000 is dominated by n_slot_kinds > GZ_RMSG_MAX_PARTICIPANTS - 1 = 64 on line 300 (a redundant clause) |
| 414 | round_msg.c:322 | `<` → `<=` | gz_rmsg_propose_encode | 12-18 | killed | test_round_msg test_rmsg_edge_survivors: with the room ending after the participants record, nothing is written past the room |
| 415 | round_msg.c:327 | `<` → `<=` | gz_rmsg_propose_encode | 12-18,12-21,12-24 | memory-tested | test_round_msg (ASan+UBSan build): runtime error: index 8 out of bounds for type 'uint32_t [8]' |
| 416 | round_msg.c:366 | delete statement | gz_rmsg_nonces_decode | 12-18,12-21 | killed | test_round_msg test_codec_survivors: a refused round_nonces leaves an empty view |
| 417 | round_msg.c:387 | `>` → `>=` | gz_rmsg_all_nonces_decode | 12-18,12-21 | killed | test_round_msg test_codec_survivors: an item of 1,001 signers is read |
| 418 | round_msg.c:387 | `\|\|` → `&&` | gz_rmsg_all_nonces_decode | 12-18,12-21,12-24 | killed | test_round_msg test_codec_survivors: a last item of no signers is refused |
| 419 | round_msg.c:434 | delete statement | gz_rmsg_ack_decode | 12-18,12-21,12-24 | killed | test_round_msg test_codec_survivors: round_ack view keeps nothing of an earlier factory_funded |
| 420 | round_msg.c:474 | `>` → `>=` | gz_rmsg_abort_decode | 12-18,12-21,12-24 | killed | test_round_msg test_codec_survivors: '~' (0x7e) is printable, 0x7f is not |
