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
- **open**: not yet classified. Most are `delete` mutants of wipes and defence-in-depth checks, plus the 2026-12-18-only survivors (older code, to be rerun on main).
- **unreachable**: the line checks a library result that fails only on arguments the engine never passes. Keep it: the checklist requires checking the library's results.
- **dead code**: the mutated value is never read. A follow-up can delete it.
- No survivor so far shows a defect.

A name is the tool's own (`FILE:LINE OP`). The tool's triage list has no form for these names yet (D-sigsurv-1), so the proofs live here, and no runner reads this file.

## Totals

418 survivors on main; dead-code 2, equivalent 34, killed 69, memory-only 44, open 267, unreachable 2

## Still to run

- 904 of the 955 mutants no night ran have not been run on main yet (this job ran 51).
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
| 5 | signing.c:293 | delete statement | drop_keys | 12-18 | open |  |
| 6 | signing.c:294 | delete statement | drop_keys | 12-18 | open |  |
| 7 | signing.c:295 | delete statement | drop_keys | 12-18 | open |  |
| 8 | signing.c:309 | delete statement | take_keys | 12-18,12-21 | open |  |
| 9 | signing.c:358 | `return 0;` → `return 1;` | signed_by | 12-18 | killed | test_signing_wb test_sv_signed_envelope: a message without record 240 is signed by no one |
| 10 | signing.c:385 | `return 0;` → `return 1;` | sign_env | 12-21,12-24 | killed | test_signing_wb test_sv_signed_envelope: no key from the hook: no signature, nothing to send |
| 11 | signing.c:401 | `return 0;` → `return 1;` | msg_end_signed | 12-18 | killed | test_signing_wb test_sv_signed_envelope: a message the writer could not hold: nothing to send |
| 12 | signing.c:419 | `>=` → `>` | gz_sign_item_set_tx | 12-21,12-24 | killed | test_signing_wb test_sv_round_id_spent: gz_sign_item_set_tx refuses an index past the items, nothing written |
| 13 | signing.c:422 | delete statement | gz_sign_item_set_tx | 12-18 | open |  |
| 14 | signing.c:423 | delete statement | gz_sign_item_set_tx | 12-18 | open |  |
| 15 | signing.c:453 | `\|\|` → `&&` | check_def | 12-21,12-24 | killed | test_signing_wb test_sv_definition: 1 and 0 participants refused before the position is set |
| 16 | signing.c:454 | `\|\|` → `&&` | check_def | 12-21,12-24 | killed | test_signing_wb test_sv_definition: 0 and MAX+1 tiers refused |
| 17 | signing.c:465 | `+ 1` → `- 1` | check_def | 12-21 | killed | test_signing_wb test_sv_definition: a contribution key equal to the next participant's factory key refused |
| 18 | signing.c:493 | `>=` → `>` | check_def | 12-21,12-24 | equivalent | tiers never decrease, so an item in tier n_tiers leaves prev_tier >= n_tiers and the end check (prev_tier != n_tiers - 1) refuses the definition; nothing in the loop is indexed by tier |
| 19 | signing.c:496 | `\|\|` → `&&` | check_def | 12-18 | open |  |
| 20 | signing.c:498 | `>=` → `>` | check_def | 12-21 | memory-only | a signer equal to n_participants reads pks[n] (never set); its aggregate cannot match the spent script, so SCRIPT_MATCH refuses |
| 21 | signing.c:515 | `\|\|` → `&&` | check_def | 12-21,12-24 | killed | test_signing_wb test_sv_definition: a spent or funding script whose second byte is not 0x20 refused |
| 22 | signing.c:527 | `<` → `<=` | check_def | 12-18 | open |  |
| 23 | signing.c:528 | `\|\|` → `&&` | check_def | 12-21 | equivalent | differs only for j == i with item i's own txid as what it spends, which is impossible (a txid hashes the outpoint it spends) |
| 24 | signing.c:542 | `\|\|` → `&&` | check_def | 12-18 | open |  |
| 25 | signing.c:567 | delete statement | hash_items | 12-21,12-24 | killed | test_signing_wb test_sv_round_id_spent: an item that does not parse hashes the zero outpoint, not the item before it's |
| 26 | signing.c:630 | `>` → `>=` | keep_clock | 12-18 | open |  |
| 27 | signing.c:630 | `&&` → `\|\|` | keep_clock | 12-18 | open |  |
| 28 | signing.c:632 | delete statement | keep_clock | 12-18 | open |  |
| 29 | signing.c:633 | `>` → `>=` | keep_clock | 12-18 | open |  |
| 30 | signing.c:650 | delete statement | filter_positions | 12-21,12-24 | equivalent | `(void)e;` only marks a parameter used: deleting it changes no code the compiler emits |
| 31 | signing.c:652 | `<` → `<=` | filter_positions | 12-21,12-24 | memory-only | reads one filter position past the K computed (pos[K]); more bits only, never a false "unknown" |
| 32 | signing.c:659 | `<` → `<=` | known_exactly | 12-18 | open |  |
| 33 | signing.c:660 | `<` → `<=` | known_exactly | 12-18 | open |  |
| 34 | signing.c:681 | `<` → `<=` | add_known | 12-21,12-24 | memory-only | sets a bit at pos[K], one past the K positions computed |
| 35 | signing.c:688 | `\|\|` → `&&` | settled | 12-18 | open |  |
| 36 | signing.c:727 | `\|\|` → `&&` | port_open | 12-21,12-24 | open |  |
| 37 | signing.c:743 | `<` → `<=` | keep_exposed_state | 12-18 | open |  |
| 38 | signing.c:753 | `<` → `<=` | exposed_of | 12-18 | open |  |
| 39 | signing.c:770 | delete statement | drop_exposure | 12-21,12-24 | equivalent | add_exposure rewrites every field of the record (funding txid, vout, tree digest) when it takes the emptied place; nothing reads past the count |
| 40 | signing.c:771 | delete statement | drop_exposure | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_exposure_place: a new exposure entry carries no stale save-at-resume mark |
| 41 | signing.c:777 | `<` → `<=` | evicted | 12-18,12-21,12-24 | memory-only | one entry past n_exposures: zeroed (drop_exposure, init) so skipped; past the array at the ceiling |
| 42 | signing.c:778 | `&&` → `\|\|` | evicted | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_evicted: only a settled entry of another round is evicted |
| 43 | signing.c:790 | `<` → `<=` | keep_round | 12-18 | open |  |
| 44 | signing.c:793 | `<` → `<=` | keep_round | 12-18 | open |  |
| 45 | signing.c:795 | delete statement | keep_round | 12-18 | open |  |
| 46 | signing.c:802 | `<` → `<=` | keep_round | 12-18,12-21,12-24 | memory-only | copies one key past n_participants (zero, past the array at the ceiling) into the kept round; never read back past its count |
| 47 | signing.c:803 | `<` → `<=` | keep_round | 12-18,12-21,12-24 | memory-only | copies one tier past n_tiers (zero), never read past the count |
| 48 | signing.c:805 | `<` → `<=` | keep_round | 12-18,12-21,12-24 | memory-only | copies one item past n_items (zero), never read past the count |
| 49 | signing.c:806 | delete statement | keep_round | 12-18 | open |  |
| 50 | signing.c:807 | `<` → `<=` | keep_round | 12-18 | open |  |
| 51 | signing.c:822 | `<` → `<=` | take_slot | 12-21 | open |  |
| 52 | signing.c:823 | delete statement | take_slot | 12-18,12-21,12-24 | open |  |
| 53 | signing.c:825 | `<` → `<=` | take_slot | 12-18,12-21,12-24 | open |  |
| 54 | signing.c:835 | `==` → `!=` | take_slot | 12-21,12-24 | open |  |
| 55 | signing.c:837 | delete statement | take_slot | 12-18,12-21,12-24 | open |  |
| 56 | signing.c:846 | delete statement | adopt | 12-18,12-21,12-24 | open |  |
| 57 | signing.c:889 | `>` → `>=` | add_exposure | 12-21 | open |  |
| 58 | signing.c:891 | delete statement | add_exposure | 12-18,12-21,12-24 | open |  |
| 59 | signing.c:892 | delete statement | add_exposure | 12-18,12-21,12-24 | open |  |
| 60 | signing.c:900 | `<` → `<=` | exposure_meta | 12-18 | open |  |
| 61 | signing.c:903 | `<` → `<=` | exposure_meta | 12-18 | open |  |
| 62 | signing.c:923 | `<` → `<=` | exposure_room | 12-21 | memory-only | one entry past n_exposures: zeroed, its round id never a round's; past the array at the ceiling |
| 63 | signing.c:933 | `<` → `<=` | unresolved | 12-18,12-21,12-24 | memory-only | reads rounds[GZ_SIGN_MAX_ROUNDS], past the array |
| 64 | signing.c:938 | delete statement | unresolved | 12-18 | open |  |
| 65 | signing.c:943 | `<` → `<=` | unresolved | 12-18 | open |  |
| 66 | signing.c:957 | `<` → `<=` | nonce_deadline | 12-21 | equivalent | t == 1 is set to 1 |
| 67 | signing.c:959 | `>` → `>=` | nonce_deadline | 12-18,12-21,12-24 | equivalent | t == 0xffffffff is returned as 0xffffffff either way |
| 68 | signing.c:965 | delete statement | link_to | 12-18,12-21,12-24 | memory-only | leaves the stack link's local key unset (an uninitialised read, MSan's to see); the slot holds this party's key from the previous send of the same frame, so every action matches |
| 69 | signing.c:978 | `<` → `<=` | shares_input | 12-18 | open |  |
| 70 | signing.c:979 | `<` → `<=` | shares_input | 12-18 | open |  |
| 71 | signing.c:1025 | `<` → `<=` | h11_refuses | 12-18,12-21,12-24 | memory-only | reads rounds[GZ_SIGN_MAX_ROUNDS], past the array |
| 72 | signing.c:1037 | `<` → `<=` | h11_refuses | 12-21,12-24 | memory-only | one entry past n_exposures: zeroed, state Free and settled, skipped; past the array at the ceiling |
| 73 | signing.c:1041 | `\|\|` → `&&` | h11_refuses | 12-18,12-21,12-24 | open |  |
| 74 | signing.c:1070 | `<` → `<=` | lobby_abandoned | 12-21 | memory-only | reads rounds[GZ_SIGN_MAX_ROUNDS], past the array |
| 75 | signing.c:1075 | `<` → `<=` | lobby_abandoned | 12-18,12-21,12-24 | memory-only | one entry past n_exposures: zeroed, not Abandoned, skipped; past the array at the ceiling |
| 76 | signing.c:1116 | delete statement | load_round | 12-18,12-21,12-24 | open |  |
| 77 | signing.c:1155 | `==` → `!=` | load_round | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_build_inputs: the build hook gets this party's factory key at a proposal, none at a replay |
| 78 | signing.c:1155 | delete statement | load_round | 12-18 | killed | test_signing_wb test_sv_build_inputs: the build hook gets this party's factory key at a proposal |
| 79 | signing.c:1156 | delete statement | load_round | 12-18 | killed | test_signing_wb test_sv_build_inputs: the build hook gets every exposure record held |
| 80 | signing.c:1157 | delete statement | load_round | 12-18 | killed | test_signing_wb test_sv_build_inputs: the build hook gets the unresolved rounds' outpoints |
| 81 | signing.c:1158 | `&&` → `\|\|` | load_round | 12-18 | open |  |
| 82 | signing.c:1162 | `<` → `<=` | load_round | 12-18 | open |  |
| 83 | signing.c:1166 | `==` → `!=` | load_round | 12-21,12-24 | killed | test_close_round test_prior_list_active: an Active attempt with partials out is handed to the builder |
| 84 | signing.c:1166 | `&&` → `\|\|` | load_round | 12-18,12-21,12-24 | killed | test_close_round test_prior_list_active: an attempt in its nonce step is not handed over |
| 85 | signing.c:1166 | remove `!` | load_round | 12-18,12-21,12-24 | killed | test_close_round test_prior_list_active: an Active attempt with partials out is handed to the builder |
| 86 | signing.c:1169 | `<` → `<=` | load_round | 12-18 | open |  |
| 87 | signing.c:1172 | `\|\|` → `&&` | load_round | 12-18 | open |  |
| 88 | signing.c:1173 | `&&` → `\|\|` | load_round | 12-18 | open |  |
| 89 | signing.c:1188 | `<` → `<=` | load_round | 12-18 | open |  |
| 90 | signing.c:1205 | `<` → `<=` | load_round | 12-18 | open |  |
| 91 | signing.c:1212 | `<` → `<=` | load_round | 12-21 | memory-only | one entry past n_exposures: zeroed, Free, skipped; past the array at the ceiling |
| 92 | signing.c:1214 | `\|\|` → `&&` | load_round | 12-18,12-21,12-24 | equivalent | the extra BUSY (a close exposure, unresolved, on this outpoint) is exactly CLOSE_PRIOR_UNHELD's condition, returned earlier in the same branch |
| 93 | signing.c:1215 | `\|\|` → `&&` | load_round | 12-18,12-21,12-24 | open |  |
| 94 | signing.c:1237 | `<` → `<=` | load_round | 12-18 | open |  |
| 95 | signing.c:1239 | `\|\|` → `&&` | load_round | 12-18 | open |  |
| 96 | signing.c:1243 | remove `!` | load_round | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_supersede_other_tree: a newer attempt with another tree supersedes a nonce-step round |
| 97 | signing.c:1273 | `return 0;` → `return 1;` | make_nonce | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_nonce_needs_keys: no nonce without this party's keys |
| 98 | signing.c:1312 | delete statement | make_nonce | 12-21 | open |  |
| 99 | signing.c:1317 | `return 0;` → `return 1;` | make_nonce | 12-18,12-21,12-24 | unreachable | keypair_sec, musig_nonce_gen and pubnonce_serialize fail only on arguments the engine never passes (a keypair take_keys checked with keypair_pub, the round's keyagg cache, a fresh pubnonce); keep: the checklist requires checking the library's results |
| 100 | signing.c:1339 | `return 0;` → `return 1;` | make_session | 12-18,12-21,12-24 | unreachable | musig_nonce_agg and musig_nonce_process fail only on illegal arguments (every nonce parsed above, the round's keyagg cache); keep: the library's results are checked by rule |
| 101 | signing.c:1389 | `<` → `<=` | held_digest | 12-18,12-21,12-24 | equivalent | held_digest is taken for members only (j >= 1), never at position 0 (signers[0] is the host, check_def) |
| 102 | signing.c:1417 | `<` → `<=` | build_abort | 12-18,12-21,12-24 | memory-only | one item past n_items: zero (no signers), skipped; past the array at the ceiling |
| 103 | signing.c:1418 | `>=` → `>` | build_abort | 12-18,12-21,12-24 | equivalent | build_abort counts this member's own items (r->me >= 1), never at position 0 |
| 104 | signing.c:1429 | `<` → `<=` | build_all_nonces | 12-18 | open |  |
| 105 | signing.c:1435 | `<` → `<=` | build_all_nonces | 12-18 | open |  |
| 106 | signing.c:1437 | `<` → `<=` | build_all_nonces | 12-18,12-21 | equivalent | build_all_nonces is for member j >= 1, never at position 0 |
| 107 | signing.c:1455 | `return 0;` → `return 1;` | build_result | 12-18 | open |  |
| 108 | signing.c:1527 | `&&` → `\|\|` | hold_keys | 12-18,12-21,12-24 | open |  |
| 109 | signing.c:1527 | `\|\|` → `&&` | hold_keys | 12-18,12-21,12-24 | open |  |
| 110 | signing.c:1527 | remove `!` | hold_keys | 12-18 | open |  |
| 111 | signing.c:1553 | `<` → `<=` | skip_empty_tiers | 12-18 | open |  |
| 112 | signing.c:1554 | delete statement | skip_empty_tiers | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_skip_empty_tiers: an empty tier is marked done |
| 113 | signing.c:1555 | `==` → `!=` | skip_empty_tiers | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_skip_empty_tiers: skips exactly the tiers with none of the member's items |
| 114 | signing.c:1555 | `+ 1` → `- 1` | skip_empty_tiers | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_skip_empty_tiers: from tier 1 lands on tier 2 |
| 115 | signing.c:1556 | delete statement | skip_empty_tiers | 12-18,12-21 | killed | test_signing_wb test_sv_skip_empty_tiers: the search moves past an empty tier |
| 116 | signing.c:1578 | delete statement | started_record | 12-18 | open |  |
| 117 | signing.c:1610 | delete statement | member_begin_tier | 12-18 | open |  |
| 118 | signing.c:1626 | `<` → `<=` | member_begin_tier | 12-18,12-21 | memory-only | one item past n_items: zero, skipped; past the array at the ceiling |
| 119 | signing.c:1628 | `<` → `<=` | member_begin_tier | 12-18,12-21,12-24 | equivalent | member_begin_tier is a member's (r->me >= 1), never at position 0 |
| 120 | signing.c:1629 | delete statement | member_begin_tier | 12-21 | open |  |
| 121 | signing.c:1639 | delete statement | member_begin_tier | 12-18 | open |  |
| 122 | signing.c:1698 | delete statement | member_fail | 12-18 | open |  |
| 123 | signing.c:1710 | delete statement | send_abort_for | 12-18 | open |  |
| 124 | signing.c:1727 | delete statement | member_answer_known | 12-18,12-21,12-24 | open |  |
| 125 | signing.c:1756 | `\|\|` → `&&` | member_propose | 12-21,12-24 | open |  |
| 126 | signing.c:1757 | remove `!` | member_propose | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_evidence_once: other proposal bytes under the host's signature are counted as evidence |
| 127 | signing.c:1758 | delete statement | member_propose | 12-18,12-21 | killed | test_signing_wb test_sv_evidence_once: the evidence is counted once |
| 128 | signing.c:1782 | delete statement | member_propose | 12-21 | open |  |
| 129 | signing.c:1788 | delete statement | member_propose | 12-18,12-21 | open |  |
| 130 | signing.c:1809 | `<` → `<=` | member_propose | 12-18 | open |  |
| 131 | signing.c:1813 | delete statement | member_propose | 12-18,12-21,12-24 | open |  |
| 132 | signing.c:1834 | `return 0;` → `return 1;` | exposure_record | 12-18 | open |  |
| 133 | signing.c:1840 | `<` → `<=` | exposure_record | 12-18 | open |  |
| 134 | signing.c:1858 | delete statement | save_exposure | 12-21 | open |  |
| 135 | signing.c:1876 | `>=` → `>` | member_all_nonces | 12-18 | open |  |
| 136 | signing.c:1898 | `>=` → `>` | member_all_nonces | 12-18 | open |  |
| 137 | signing.c:1901 | `<` → `<=` | member_all_nonces | 12-18 | open |  |
| 138 | signing.c:1932 | `<` → `<=` | member_all_nonces | 12-18 | open |  |
| 139 | signing.c:1963 | `&&` → `\|\|` | member_all_nonces | 12-18,12-21,12-24 | open |  |
| 140 | signing.c:1976 | `<` → `<=` | member_all_nonces | 12-18 | open |  |
| 141 | signing.c:1984 | delete statement | member_all_nonces | 12-18,12-21,12-24 | open |  |
| 142 | signing.c:1986 | delete statement | member_all_nonces | 12-18 | open |  |
| 143 | signing.c:2004 | `>=` → `>` | check_result | 12-18,12-21 | equivalent | a tier result holds 1 to 256 entries (record 6) and no item is in tier n_tiers, so the count check refuses tier == n_tiers |
| 144 | signing.c:2007 | `>=` → `>` | check_result | 12-18,12-21 | memory-only | the item past the last is zero (no signers): pos_of refuses it; past the array at the ceiling |
| 145 | signing.c:2007 | `<` → `<=` | check_result | 12-18 | open |  |
| 146 | signing.c:2032 | `>=` → `>` | save_signed | 12-18,12-21,12-24 | equivalent | a member's own items (r->me >= 1) are never at position 0; the host counts every item |
| 147 | signing.c:2048 | `<` → `<=` | member_result | 12-18,12-21,12-24 | memory-only | tier_state[n_tiers] is 0 (not Done), so the branch is not taken; past the array at the ceiling |
| 148 | signing.c:2048 | `>` → `>=` | member_result | 12-18,12-21,12-24 | equivalent | r->tier == t would need tier_state[t] both DONE and NONCES |
| 149 | signing.c:2049 | `&&` → `\|\|` | member_result | 12-18 | open |  |
| 150 | signing.c:2058 | `>` → `>=` | member_result | 12-18 | open |  |
| 151 | signing.c:2102 | delete statement | member_refuse_ack | 12-18,12-21 | open |  |
| 152 | signing.c:2133 | `>` → `>=` | member_complete | 12-18,12-21 | open |  |
| 153 | signing.c:2133 | `\|\|` → `&&` | member_complete | 12-18,12-21,12-24 | open |  |
| 154 | signing.c:2171 | `&&` → `\|\|` | member_complete | 12-21 | open |  |
| 155 | signing.c:2179 | delete statement | member_complete | 12-18 | open |  |
| 156 | signing.c:2182 | delete statement | member_complete | 12-18,12-21 | open |  |
| 157 | signing.c:2190 | `<` → `<=` | member_complete | 12-18,12-21 | open |  |
| 158 | signing.c:2270 | `\|\|` → `&&` | member_message | 12-18,12-21,12-24 | open |  |
| 159 | signing.c:2290 | `<=` → `<` | member_message | 12-18,12-21 | open |  |
| 160 | signing.c:2292 | delete statement | member_message | 12-18,12-21,12-24 | equivalent | the deleted break falls through into `default: break;`, which does nothing more |
| 161 | signing.c:2308 | delete statement | host_begin_tier | 12-18 | open |  |
| 162 | signing.c:2319 | `<` → `<=` | members_missing | 12-18 | open |  |
| 163 | signing.c:2323 | `<` → `<=` | members_missing | 12-18,12-21 | memory-only | signers[n_signers] is 0 (the host), never counted; past the array at the ceiling |
| 164 | signing.c:2340 | `<` → `<=` | host_send_results | 12-18,12-21,12-24 | memory-only | one tier past n_tiers: no items there; past the array at the ceiling |
| 165 | signing.c:2368 | `<` → `<=` | may_have_released | 12-18 | open |  |
| 166 | signing.c:2378 | delete statement | host_aborts | 12-18,12-21,12-24 | open |  |
| 167 | signing.c:2435 | `\|\|` → `&&` | host_combine_held | 12-18,12-21,12-24 | open |  |
| 168 | signing.c:2453 | delete statement | host_combine_held | 12-21 | open |  |
| 169 | signing.c:2504 | delete statement | host_combine | 12-18,12-21,12-24 | open |  |
| 170 | signing.c:2512 | `<` → `<=` | exact_items | 12-18,12-21,12-24 | memory-only | one item past n_items: zero, pos_of refuses it; past the array at the ceiling |
| 171 | signing.c:2513 | `<` → `<=` | exact_items | 12-18,12-21,12-24 | equivalent | exact_items is for member j >= 1, never at position 0 |
| 172 | signing.c:2525 | `<` → `<=` | early_nonces | 12-18 | open |  |
| 173 | signing.c:2564 | `return 0;` → `return 1;` | host_nonces_complete | 12-18,12-21 | dead-code | host_nonces_complete's result is read by no one (both callers, 2482 and 2559, cast it to void); a follow-up can make it void |
| 174 | signing.c:2569 | `<` → `<=` | host_nonces_complete | 12-18 | open |  |
| 175 | signing.c:2570 | `return 1;` → `return 0;` | host_nonces_complete | 12-18 | dead-code | as 2564: the result is never read |
| 176 | signing.c:2635 | `<` → `<=` | holds_nonces_of | 12-18,12-21,12-24 | memory-only | one item past n_items: zero, skipped; past the array at the ceiling |
| 177 | signing.c:2637 | `<` → `<=` | holds_nonces_of | 12-18 | open |  |
| 178 | signing.c:2652 | `\|\|` → `&&` | excused_before | 12-18 | killed | test_signing_wb test_sv_excused_before: the round's own excusal is not one before |
| 179 | signing.c:2653 | `<` → `<=` | excused_before | 12-18 | memory-only | one participant past the count of another round: its key is zero and its excused bit unset, so it never matches; past the array at the ceiling |
| 180 | signing.c:2654 | `&&` → `\|\|` | excused_before | 12-18,12-21 | killed | test_signing_wb test_sv_excused_before: another participant excused in a round of the scope does not count |
| 181 | signing.c:2658 | `\|\|` → `&&` | excused_before | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_excused_before: a kept entry of another scope does not count |
| 182 | signing.c:2658 | remove `!` | excused_before | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_excused_before: a kept entry of the scope with the key excused counts |
| 183 | signing.c:2659 | `<` → `<=` | excused_before | 12-18,12-21 | memory-only | one participant past the count: zero key, never excused; past the array at the ceiling |
| 184 | signing.c:2660 | `&&` → `\|\|` | excused_before | 12-18 | killed | test_signing_wb test_sv_excused_before: another participant excused in a kept entry of the scope does not count |
| 185 | signing.c:2675 | `<` → `<=` | abort_blame | 12-18 | open |  |
| 186 | signing.c:2683 | `&&` → `\|\|` | abort_blame | 12-18,12-21,12-24 | open |  |
| 187 | signing.c:2720 | `\|\|` → `&&` | host_message | 12-18 | open |  |
| 188 | signing.c:2725 | `&&` → `\|\|` | host_message | 12-18,12-21,12-24 | open |  |
| 189 | signing.c:2729 | `<` → `<=` | host_message | 12-18,12-21 | memory-only | one participant past the count: zero key, never a link; past the array at the ceiling |
| 190 | signing.c:2765 | `&&` → `\|\|` | host_message | 12-18 | open |  |
| 191 | signing.c:2782 | `<` → `<=` | kept_message | 12-18,12-21 | memory-only | one participant past the count of a kept round: zero key; past the array at the ceiling |
| 192 | signing.c:2787 | delete statement | kept_message | 12-18 | open |  |
| 193 | signing.c:2791 | `<` → `<=` | kept_message | 12-18,12-21,12-24 | memory-only | copies one key past the count (zero); never read past it |
| 194 | signing.c:2792 | `<` → `<=` | kept_message | 12-18,12-21,12-24 | memory-only | copies one item past the count (zero); never read past it |
| 195 | signing.c:2794 | delete statement | kept_message | 12-18,12-21,12-24 | open |  |
| 196 | signing.c:2795 | `<` → `<=` | kept_message | 12-18,12-21,12-24 | memory-only | copies one key past the count (zero); never read past it |
| 197 | signing.c:2799 | `<` → `<=` | kept_message | 12-18 | open |  |
| 198 | signing.c:2805 | delete statement | kept_message | 12-18 | open |  |
| 199 | signing.c:2807 | delete statement | kept_message | 12-18 | open |  |
| 200 | signing.c:2809 | delete statement | kept_message | 12-18,12-21,12-24 | open |  |
| 201 | signing.c:2826 | `\|\|` → `&&` | host_begin | 12-18,12-21,12-24 | open |  |
| 202 | signing.c:2840 | delete statement | host_begin | 12-18 | open |  |
| 203 | signing.c:2844 | `\|\|` → `&&` | host_begin | 12-18,12-21,12-24 | open |  |
| 204 | signing.c:2846 | `<` → `<=` | host_begin | 12-18,12-21 | killed | test_signing_wb test_sv_nonces_due_one_tick: nonces due in exactly one tick begin |
| 205 | signing.c:2869 | delete statement | host_begin | 12-18,12-21 | open |  |
| 206 | signing.c:2877 | delete statement | host_begin | 12-18 | open |  |
| 207 | signing.c:2881 | delete statement | host_begin | 12-18,12-21 | open |  |
| 208 | signing.c:2901 | delete statement | host_begin | 12-18,12-21,12-24 | open |  |
| 209 | signing.c:2902 | delete statement | host_begin | 12-18,12-21,12-24 | open |  |
| 210 | signing.c:2928 | `<` → `<=` | report_of | 12-18,12-21,12-24 | memory-only | one participant past the count: no outcome for it (zero key); past the array at the ceiling |
| 211 | signing.c:2930 | delete statement | report_of | 12-18,12-21,12-24 | open |  |
| 212 | signing.c:2963 | `return 0;` → `return 1;` | host_tick_due | 12-18,12-21,12-24 | open |  |
| 213 | signing.c:2968 | `return 1;` → `return 0;` | host_tick_due | 12-18 | open |  |
| 214 | signing.c:3016 | delete statement | host_tick_resend | 12-21 | open |  |
| 215 | signing.c:3051 | `<` → `<=` | reset_rounds | 12-21 | memory-only | wipes rounds[GZ_SIGN_MAX_ROUNDS], past the array |
| 216 | signing.c:3054 | delete statement | reset_rounds | 12-18 | open |  |
| 217 | signing.c:3055 | delete statement | reset_rounds | 12-18 | open |  |
| 218 | signing.c:3056 | delete statement | reset_rounds | 12-18 | open |  |
| 219 | signing.c:3062 | delete statement | reset_rounds | 12-21 | open |  |
| 220 | signing.c:3063 | delete statement | reset_rounds | 12-18,12-21,12-24 | open |  |
| 221 | signing.c:3064 | delete statement | reset_rounds | 12-18,12-21,12-24 | open |  |
| 222 | signing.c:3065 | delete statement | reset_rounds | 12-18,12-21,12-24 | open |  |
| 223 | signing.c:3066 | delete statement | reset_rounds | 12-18,12-21,12-24 | open |  |
| 224 | signing.c:3067 | delete statement | reset_rounds | 12-18,12-21 | open |  |
| 225 | signing.c:3068 | delete statement | reset_rounds | 12-18 | open |  |
| 226 | signing.c:3078 | delete statement | fail_engine | 12-18 | open |  |
| 227 | signing.c:3116 | `\|\|` → `&&` | replay | 12-18 | open |  |
| 228 | signing.c:3116 | `return 0;` → `return 1;` | replay | 12-18 | open |  |
| 229 | signing.c:3137 | delete statement | replay | 12-18,12-21,12-24 | open |  |
| 230 | signing.c:3146 | `return 0;` → `return 1;` | replay | 12-18,12-21 | open |  |
| 231 | signing.c:3148 | delete statement | replay | 12-18 | open |  |
| 232 | signing.c:3149 | `\|\|` → `&&` | replay | 12-18 | open |  |
| 233 | signing.c:3163 | `&&` → `\|\|` | replay | 12-18,12-21,12-24 | open |  |
| 234 | signing.c:3168 | `>=` → `>` | replay | 12-18 | open |  |
| 235 | signing.c:3168 | `\|\|` → `&&` | replay | 12-18 | open |  |
| 236 | signing.c:3168 | `return 0;` → `return 1;` | replay | 12-18 | open |  |
| 237 | signing.c:3179 | `>` → `>=` | replay | 12-18,12-21,12-24 | open |  |
| 238 | signing.c:3186 | `>` → `>=` | replay | 12-18 | open |  |
| 239 | signing.c:3193 | `&&` → `\|\|` | replay | 12-18 | open |  |
| 240 | signing.c:3206 | `return 0;` → `return 1;` | replay | 12-18 | open |  |
| 241 | signing.c:3210 | `\|\|` → `&&` | replay | 12-21 | open |  |
| 242 | signing.c:3210 | `return 0;` → `return 1;` | replay | 12-21,12-24 | open |  |
| 243 | signing.c:3211 | `>=` → `>` | replay | 12-18,12-21,12-24 | equivalent | a member's own items (r->me >= 1) are never at position 0; the host counts every item |
| 244 | signing.c:3212 | `return 0;` → `return 1;` | replay | 12-18 | open |  |
| 245 | signing.c:3214 | `>` → `>=` | replay | 12-18 | open |  |
| 246 | signing.c:3216 | delete statement | replay | 12-21,12-24 | open |  |
| 247 | signing.c:3222 | `>=` → `>` | replay | 12-18,12-21 | open |  |
| 248 | signing.c:3222 | `\|\|` → `&&` | replay | 12-18 | open |  |
| 249 | signing.c:3222 | `return 0;` → `return 1;` | replay | 12-18 | open |  |
| 250 | signing.c:3224 | `return 0;` → `return 1;` | replay | 12-18 | open |  |
| 251 | signing.c:3232 | `&&` → `\|\|` | replay | 12-18,12-21,12-24 | open |  |
| 252 | signing.c:3243 | `return 0;` → `return 1;` | replay | 12-21 | open |  |
| 253 | signing.c:3247 | delete statement | replay | 12-18 | open |  |
| 254 | signing.c:3248 | delete statement | replay | 12-18 | open |  |
| 255 | signing.c:3252 | `\|\|` → `&&` | replay | 12-18 | open |  |
| 256 | signing.c:3252 | `return 0;` → `return 1;` | replay | 12-18 | open |  |
| 257 | signing.c:3257 | `return 0;` → `return 1;` | replay | 12-18,12-21,12-24 | open |  |
| 258 | signing.c:3286 | `return 0;` → `return 1;` | replay | 12-18,12-21,12-24 | open |  |
| 259 | signing.c:3301 | `\|\|` → `&&` | replay | 12-18,12-21,12-24 | open |  |
| 260 | signing.c:3309 | `>` → `>=` | replay | 12-18 | open |  |
| 261 | signing.c:3309 | `\|\|` → `&&` | replay | 12-18 | open |  |
| 262 | signing.c:3317 | `return 0;` → `return 1;` | replay | 12-18,12-21 | open |  |
| 263 | signing.c:3324 | `!=` → `==` | replay | 12-18 | open |  |
| 264 | signing.c:3324 | `\|\|` → `&&` | replay | 12-18 | open |  |
| 265 | signing.c:3324 | `return 0;` → `return 1;` | replay | 12-18 | open |  |
| 266 | signing.c:3325 | `<` → `<=` | replay | 12-18 | open |  |
| 267 | signing.c:3326 | `!=` → `==` | replay | 12-18 | open |  |
| 268 | signing.c:3326 | `&&` → `\|\|` | replay | 12-18 | open |  |
| 269 | signing.c:3327 | `return 1;` → `return 0;` | replay | 12-18 | open |  |
| 270 | signing.c:3347 | `\|\|` → `&&` | gz_sign_load | 12-21 | killed | test_signing_wb test_sv_arguments: gz_sign_load with no record |
| 271 | signing.c:3350 | `\|\|` → `&&` | gz_sign_load | 12-18 | open |  |
| 272 | signing.c:3352 | delete statement | gz_sign_load | 12-18 | open |  |
| 273 | signing.c:3353 | delete statement | gz_sign_load | 12-18 | open |  |
| 274 | signing.c:3372 | `\|\|` → `&&` | gz_sign_resume | 12-21 | killed | test_signing_wb test_sv_arguments: gz_sign_resume with no list |
| 275 | signing.c:3374 | delete statement | gz_sign_resume | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_error_keeps_list: a failed start leaves the list as it was |
| 276 | signing.c:3376 | delete statement | gz_sign_resume | 12-18,12-21 | open |  |
| 277 | signing.c:3379 | `<` → `<=` | gz_sign_resume | 12-18 | open |  |
| 278 | signing.c:3381 | delete statement | gz_sign_resume | 12-18 | open |  |
| 279 | signing.c:3385 | delete statement | gz_sign_resume | 12-18 | open |  |
| 280 | signing.c:3412 | delete statement | gz_sign_resume | 12-21 | open |  |
| 281 | signing.c:3420 | `\|\|` → `&&` | gz_sign_start | 12-21,12-24 | killed | test_signing_wb test_sv_arguments: gz_sign_start with no reader |
| 282 | signing.c:3468 | `<` → `<=` | unfinished_due | 12-18 | open |  |
| 283 | signing.c:3468 | `&&` → `\|\|` | unfinished_due | 12-18 | open |  |
| 284 | signing.c:3470 | `\|\|` → `&&` | unfinished_due | 12-18,12-21,12-24 | open |  |
| 285 | signing.c:3472 | `>=` → `>` | unfinished_due | 12-18 | open |  |
| 286 | signing.c:3488 | delete statement | funding_deadline | 12-21,12-24 | open |  |
| 287 | signing.c:3491 | delete statement | funding_deadline | 12-18 | open |  |
| 288 | signing.c:3499 | delete statement | funding_deadline | 12-18,12-21 | open |  |
| 289 | signing.c:3510 | `<` → `<=` | tick | 12-18,12-21,12-24 | memory-only | reads rounds[GZ_SIGN_MAX_ROUNDS], past the array |
| 290 | signing.c:3522 | `+ 1` → `- 1` | tick | 12-18 | open |  |
| 291 | signing.c:3522 | delete statement | tick | 12-18,12-21 | open |  |
| 292 | signing.c:3524 | `+ 1` → `- 1` | tick | 12-18,12-21,12-24 | open |  |
| 293 | signing.c:3532 | `+ 1` → `- 1` | tick | 12-18 | open |  |
| 294 | signing.c:3532 | delete statement | tick | 12-18 | open |  |
| 295 | signing.c:3546 | `+ 1` → `- 1` | tick | 12-18 | open |  |
| 296 | signing.c:3546 | delete statement | tick | 12-18 | open |  |
| 297 | signing.c:3554 | `<` → `<=` | tick | 12-18,12-21 | memory-only | one entry past n_exposures: zeroed, not Unfinished; past the array at the ceiling |
| 298 | signing.c:3561 | delete statement | tick | 12-18,12-21 | open |  |
| 299 | signing.c:3563 | delete statement | tick | 12-18,12-21,12-24 | open |  |
| 300 | signing.c:3571 | `>` → `>=` | envelope_of | 12-18,12-21,12-24 | open |  |
| 301 | signing.c:3571 | `\|\|` → `&&` | envelope_of | 12-18,12-21,12-24 | open |  |
| 302 | signing.c:3571 | `return 0;` → `return 1;` | envelope_of | 12-18,12-21 | open |  |
| 303 | signing.c:3586 | delete statement | gz_sign_handle | 12-18 | open |  |
| 304 | signing.c:3593 | `&&` → `\|\|` | gz_sign_handle | 12-18,12-21,12-24 | open |  |
| 305 | signing.c:3595 | `&&` → `\|\|` | gz_sign_handle | 12-18 | open |  |
| 306 | signing.c:3600 | `<` → `<=` | gz_sign_handle | 12-18 | open |  |
| 307 | signing.c:3601 | `&&` → `\|\|` | gz_sign_handle | 12-18 | open |  |
| 308 | signing.c:3605 | delete statement | gz_sign_handle | 12-18,12-21,12-24 | open |  |
| 309 | signing.c:3615 | `\|\|` → `&&` | gz_sign_begin | 12-18,12-21 | killed | test_signing_wb test_sv_arguments: gz_sign_begin with no list |
| 310 | signing.c:3624 | delete statement | gz_sign_begin | 12-18 | open |  |
| 311 | signing.c:3625 | delete statement | gz_sign_begin | 12-18 | open |  |
| 312 | signing.c:3652 | delete statement | gz_sign_cancel | 12-18 | open |  |
| 313 | signing.c:3654 | delete statement | gz_sign_cancel | 12-18 | open |  |
| 314 | signing.c:3661 | `<` → `<=` | gz_sign_cancel | 12-18,12-21,12-24 | memory-only | reads rounds[GZ_SIGN_MAX_ROUNDS], past the array |
| 315 | signing.c:3662 | `&&` → `\|\|` | gz_sign_cancel | 12-18,12-21,12-24 | open |  |
| 316 | signing.c:3664 | delete statement | gz_sign_cancel | 12-18 | open |  |
| 317 | signing.c:3683 | `<` → `<=` | gz_sign_member_left | 12-18 | open |  |
| 318 | signing.c:3689 | delete statement | gz_sign_member_left | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_error_keeps_list: member_left's error leaves the list as it was |
| 319 | signing.c:3691 | delete statement | gz_sign_member_left | 12-18 | open |  |
| 320 | signing.c:3706 | delete statement | gz_sign_commit0_stored | 12-18 | open |  |
| 321 | signing.c:3708 | delete statement | gz_sign_commit0_stored | 12-18 | open |  |
| 322 | signing.c:3710 | delete statement | gz_sign_commit0_stored | 12-18,12-21,12-24 | open |  |
| 323 | signing.c:3717 | `\|\|` → `&&` | gz_sign_forget_scope | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_arguments: gz_sign_forget_scope with no scope |
| 324 | signing.c:3718 | `<` → `<=` | gz_sign_forget_scope | 12-18 | open |  |
| 325 | signing.c:3739 | `<` → `<=` | gz_sign_drop_scope | 12-18 | open |  |
| 326 | signing.c:3741 | `\|\|` → `&&` | gz_sign_drop_scope | 12-18 | open |  |
| 327 | signing.c:3746 | delete statement | gz_sign_drop_scope | 12-21,12-24 | open |  |
| 328 | signing.c:3748 | delete statement | gz_sign_drop_scope | 12-18 | open |  |
| 329 | signing.c:3767 | `<` → `<=` | gz_sign_drop_scope | 12-18 | open |  |
| 330 | signing.c:3770 | `\|\|` → `&&` | gz_sign_drop_scope | 12-18,12-21,12-24 | open |  |
| 331 | signing.c:3771 | delete statement | gz_sign_drop_scope | 12-18,12-21,12-24 | open |  |
| 332 | signing.c:3777 | `\|\|` → `&&` | gz_sign_forget_kept_unless | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_arguments: gz_sign_forget_kept_unless with no test function |
| 333 | signing.c:3778 | `<` → `<=` | gz_sign_forget_kept_unless | 12-18 | open |  |
| 334 | signing.c:3796 | `<` → `<=` | gz_sign_partials_out | 12-18 | open |  |
| 335 | signing.c:3822 | `\|\|` → `&&` | gz_sign_holds_scope | 12-18 | open |  |
| 336 | signing.c:3822 | `return 0;` → `return 1;` | gz_sign_holds_scope | 12-18 | open |  |
| 337 | signing.c:3822 | remove `!` | gz_sign_holds_scope | 12-18,12-21 | killed | test_signing_wb test_sv_holds_scope |
| 338 | signing.c:3823 | `<` → `<=` | gz_sign_holds_scope | 12-18,12-21,12-24 | memory-only | reads rounds[GZ_SIGN_MAX_ROUNDS], past the array |
| 339 | signing.c:3824 | `!=` → `==` | gz_sign_holds_scope | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_holds_scope |
| 340 | signing.c:3824 | `&&` → `\|\|` | gz_sign_holds_scope | 12-18,12-21,12-24 | killed | test_signing_wb test_sv_holds_scope: 0 for another scope |
| 341 | signing.c:3824 | `return 1;` → `return 0;` | gz_sign_holds_scope | 12-18,12-21 | killed | test_signing_wb test_sv_holds_scope: 1 for a held round's scope |
| 342 | signing.c:3825 | `<` → `<=` | gz_sign_holds_scope | 12-18 | open |  |
| 343 | signing.c:3861 | delete statement | gz_sign_resolve | 12-18 | open |  |
| 344 | signing.c:3887 | `\|\|` → `&&` | gz_sign_archive_scope | 12-18 | open |  |
| 345 | signing.c:3898 | delete statement | gz_sign_archive_scope | 12-18 | open |  |
| 346 | signing.c:3902 | delete statement | gz_sign_archive_scope | 12-18,12-21,12-24 | open |  |
| 347 | signing.c:3931 | delete statement | gz_sign_wipe | 12-18 | open |  |
| 348 | signing.c:3932 | delete statement | gz_sign_wipe | 12-18 | open |  |
| 349 | sign_tx.c:22 | `<` → `<=` | block | 12-18,12-21,12-24 | memory-only | reads 4 bytes past the 64-byte block into w[16], overwritten by the next loop before use; ASan-only |
| 350 | sign_tx.c:24 | `<` → `<=` | block | 12-18,12-21 | memory-only | writes w[64], one past the schedule; no output changes; ASan-only |
| 351 | sign_tx.c:51 | `<` → `<=` | gz_sign_sha256_write | 12-18,12-21 | equivalent | at 64 - at == len both arms take len bytes |
| 352 | sign_tx.c:63 | `<` → `<=` | gz_sign_sha256_done | 12-18,12-21 | memory-only | writes pad[padlen+8] past the bytes hashed (pad[72] when padlen is 64) with an undefined shift; ASan/UBSan-only |
| 353 | sign_tx.c:85 | `>=` → `>` | varint | here | killed | test_round_msg test_tx_reader_survivors: a cut at a compact size with crafted bytes after it is refused |
| 354 | sign_tx.c:85 | `return 0;` → `return 1;` | varint | here | memory-only | at the end it answers 1 with the value unchanged and the position not moved; every caller's next step then needs bytes (a bound of 4, 8 or 36, a script length > 0, or the final len - at == 4), so the transaction is refused as before; the only difference is reading a stale (n_out: unset) value, visible to MSan only |
| 355 | sign_tx.c:89 | `<` → `<=` | varint | 12-18 | open |  |
| 356 | sign_tx.c:89 | `return 0;` → `return 1;` | varint | 12-18 | open |  |
| 357 | sign_tx.c:101 | `<` → `<=` | gz_sign_tx_parse | 12-18,12-21,12-24 | equivalent | a 10-byte transaction cannot hold one input and one output: refused at line 108 either way |
| 358 | sign_tx.c:108 | `<` → `<=` | gz_sign_tx_parse | 12-18 | open |  |
| 359 | sign_tx.c:108 | `+ 1` → `- 1` | gz_sign_tx_parse | 12-18,12-21 | equivalent | the 36+1+4 bound is re-checked by varint (at < len) and the 4-byte sequence check at line 110: same refusals |
| 360 | sign_tx.c:110 | `<` → `<=` | gz_sign_tx_parse | 12-18,12-21 | equivalent | exactly 4 bytes left = the sequence and nothing after: the output count's varint refuses at line 113 either way |
| 361 | sign_tx.c:116 | `<` → `<=` | gz_sign_tx_parse | 12-18,12-21 | equivalent | exactly 8 bytes left = an amount and no script length: varint refuses at line 118 either way |
| 362 | sign_tx.c:118 | `>` → `>=` | gz_sign_tx_parse | 12-18,12-21,12-24 | equivalent | a script taking every byte left leaves no lock time: refused at line 128 (or 116/123) either way |
| 363 | sign_tx.c:123 | `\|\|` → `&&` | gz_sign_tx_parse | here | killed | test_round_msg test_tx_reader_survivors: a witness count other than 1 is refused |
| 364 | sign_tx.c:124 | `>` → `>=` | gz_sign_tx_parse | 12-18 | open |  |
| 365 | sign_tx.c:124 | `\|\|` → `&&` | gz_sign_tx_parse | 12-18 | open |  |
| 366 | sign_tx.c:159 | `<` → `<=` | gz_sign_tx_sighash | here | memory-only | writes amt[8], one byte past the 8-byte amount (with a shift by 64, undefined); sha_amounts hashes amt's 8 bytes only, so no digest changes; visible to ASan/UBSan only |
| 367 | sign_tx.c:196 | `\|\|` → `&&` | gz_sign_tx_verify | here | killed | test_round_msg test_signed_tx_survivors: a signed spend with a byte before its lock time is refused |
| 368 | sign_tx.c:197 | `\|\|` → `&&` | gz_sign_tx_verify | 12-18 | open |  |
| 369 | sign_tx.c:197 | `return 0;` → `return 1;` | gz_sign_tx_verify | 12-18 | open |  |
| 370 | sign_tx.c:207 | `>=` → `>` | gz_sign_tx_output | 12-18,12-21 | equivalent | at == outputs_end leaves 0 < 9 bytes: the second clause refuses the same calls |
| 371 | sign_tx.c:207 | `<` → `<=` | gz_sign_tx_output | 12-18,12-21,12-24 | killed | test_round_msg test_tx_reader_survivors: last output of an empty script (9 bytes) is read |
| 372 | sign_tx.c:207 | `\|\|` → `&&` | gz_sign_tx_output | 12-18,12-21,12-24 | equivalent | on a parsed transaction at only lands on output boundaries, the last being outputs_end, where both clauses hold |
| 373 | sign_tx.c:209 | `<` → `<=` | gz_sign_tx_output | 12-18,12-21 | memory-only | adds byte 8 shifted by 64 (undefined; gcc folds it to 0); the exact-amount check in test_tx_reader_survivors stands; UBSan-only |
| 374 | sign_tx.c:211 | `\|\|` → `&&` | gz_sign_tx_output | here | equivalent | every caller (signing.c check_def, signer/rebuild.c) passes gz_sign_tx_parse's own result: parse read these same compact sizes minimally and bounded each script by the end its loop stopped at (outputs_end), so neither check can fail here |
| 375 | sign_tx.c:211 | `return 0;` → `return 1;` | gz_sign_tx_output | here | equivalent | as 211 `\|\|`: for gz_sign_tx_parse's own result (every caller's) the condition before it is never true |
| 376 | sign_tx.c:227 | `<` → `<=` | tx_scan | 12-18 | open |  |
| 377 | sign_tx.c:227 | `>` → `>=` | tx_scan | 12-18 | open |  |
| 378 | sign_tx.c:227 | `\|\|` → `&&` | tx_scan | 12-18,12-21 | killed | test_round_msg test_tx_reader_survivors: 100,001-byte transaction refused, 100,000 read |
| 379 | sign_tx.c:227 | `return 0;` → `return 1;` | tx_scan | 12-18,12-21,12-24 | killed | test_round_msg test_tx_reader_survivors: a witness-serialised funding transaction is refused |
| 380 | sign_tx.c:228 | `>` → `>=` | tx_scan | 12-18,12-21,12-24 | equivalent | n == len inputs cannot fit (each input is at least 41 bytes): refused at line 230 either way |
| 381 | sign_tx.c:228 | `\|\|` → `&&` | tx_scan | 12-18,12-21 | killed | test_round_msg test_tx_reader_survivors: non-minimal input count refused |
| 382 | sign_tx.c:228 | `return 0;` → `return 1;` | tx_scan | here | killed | test_round_msg test_tx_reader_survivors: non-minimal input count refused |
| 383 | sign_tx.c:233 | `>` → `>=` | tx_scan | 12-18 | open |  |
| 384 | sign_tx.c:233 | `\|\|` → `&&` | tx_scan | 12-18 | open |  |
| 385 | sign_tx.c:233 | `return 0;` → `return 1;` | tx_scan | 12-18 | open |  |
| 386 | sign_tx.c:234 | delete statement | tx_scan | 12-18,12-21,12-24 | killed | test_round_msg test_tx_reader_survivors: an input with a script (legacy spend) read past whole |
| 387 | sign_tx.c:235 | `<` → `<=` | tx_scan | 12-18,12-21,12-24 | equivalent | exactly 4 bytes left = the sequence and nothing after: refused at line 230 or 238 either way |
| 388 | sign_tx.c:235 | `return 0;` → `return 1;` | tx_scan | 12-18,12-21,12-24 | killed | test_round_msg test_tx_reader_survivors: cut after an input's script refused |
| 389 | sign_tx.c:241 | `return 0;` → `return 1;` | tx_scan | 12-18 | open |  |
| 390 | sign_tx.c:242 | `<` → `<=` | tx_scan | 12-18 | open |  |
| 391 | sign_tx.c:244 | `>` → `>=` | tx_scan | 12-18 | open |  |
| 392 | sign_tx.c:244 | `\|\|` → `&&` | tx_scan | 12-18,12-21 | killed | test_round_msg test_tx_reader_survivors: non-minimal script length refused |
| 393 | sign_tx.c:244 | `return 0;` → `return 1;` | tx_scan | 12-18,12-21,12-24 | killed | test_round_msg test_tx_reader_survivors: non-minimal / overlong script length refused |
| 394 | sign_tx.c:307 | `<` → `<=` | gz_sign_decode | 12-18,12-21 | memory-only | copies item[n] (NULL below 256; past the array at 256) into entry[n], which no reader reads (m->n bounds them) |
| 395 | sign_tx.c:311 | `==` → `!=` | gz_sign_decode | 12-18,12-21,12-24 | equivalent | gz_rmsg_partial_sigs_decode and gz_rmsg_tier_result_decode are the same function (list68, round_msg.c:411-412) |
| 396 | round_msg.c:31 | `return 0;` → `return 1;` | gz_rmsg_header | 12-18,12-21 | killed | test_round_msg test_codec_survivors: header writer one byte short returns 0 |
| 397 | round_msg.c:62 | `<=` → `<` | bigsize_read | 12-18 | open |  |
| 398 | round_msg.c:73 | delete statement | bigsize_put | 12-18 | open |  |
| 399 | round_msg.c:82 | `<=` → `<` | gz_rmsg_reserve | 12-18 | open |  |
| 400 | round_msg.c:85 | `<` → `<=` | gz_rmsg_reserve | 12-18,12-21 | killed | test_round_msg test_codec_survivors: empty record filling the room exactly fits |
| 401 | round_msg.c:191 | `return 0;` → `return 1;` | distribution_ok | 12-18 | open |  |
| 402 | round_msg.c:197 | `>` → `>=` | distribution_ok | 12-18,12-21,12-24 | killed | test_round_msg test_codec_survivors: encoder refuses a distribution with no output |
| 403 | round_msg.c:259 | delete statement | gz_rmsg_propose_decode | 12-18,12-21,12-24 | killed | test_round_msg test_codec_survivors: decoded proposal carries the distribution (p.distribution) |
| 404 | round_msg.c:260 | delete statement | gz_rmsg_propose_decode | 12-18,12-21 | equivalent | m (and so m->p) is zeroed at round_msg.c:205 before any field is set |
| 405 | round_msg.c:293 | `\|\|` → `&&` | gz_rmsg_propose_encode | 12-18 | open |  |
| 406 | round_msg.c:293 | `return 0;` → `return 1;` | gz_rmsg_propose_encode | 12-18 | open |  |
| 407 | round_msg.c:297 | `>` → `>=` | gz_rmsg_propose_encode | 12-18,12-21,12-24 | killed | test_round_msg test_codec_survivors: 1,000 close amounts encode, 1,001 do not |
| 408 | round_msg.c:297 | `\|\|` → `&&` | gz_rmsg_propose_encode | 12-18,12-21 | killed | test_round_msg test_codec_survivors: zero close amounts refused |
| 409 | round_msg.c:298 | `>` → `>=` | gz_rmsg_propose_encode | 12-18 | open |  |
| 410 | round_msg.c:298 | `\|\|` → `&&` | gz_rmsg_propose_encode | 12-18 | open |  |
| 411 | round_msg.c:301 | `>` → `>=` | gz_rmsg_propose_encode | 12-21,12-24 | equivalent | n_slot_kinds > 1000 is dominated by n_slot_kinds > GZ_RMSG_MAX_PARTICIPANTS - 1 = 64 on line 300 (a redundant clause) |
| 412 | round_msg.c:322 | `<` → `<=` | gz_rmsg_propose_encode | 12-18 | open |  |
| 413 | round_msg.c:327 | `<` → `<=` | gz_rmsg_propose_encode | 12-18,12-21,12-24 | memory-only | writes tiers[4n..4n+3] (past the array only at n = 8), never encoded (the record takes 4n bytes) |
| 414 | round_msg.c:366 | delete statement | gz_rmsg_nonces_decode | 12-18,12-21 | killed | test_round_msg test_codec_survivors: a refused round_nonces leaves an empty view |
| 415 | round_msg.c:387 | `>` → `>=` | gz_rmsg_all_nonces_decode | 12-18,12-21 | killed | test_round_msg test_codec_survivors: an item of 1,001 signers is read |
| 416 | round_msg.c:387 | `\|\|` → `&&` | gz_rmsg_all_nonces_decode | 12-18,12-21,12-24 | killed | test_round_msg test_codec_survivors: a last item of no signers is refused |
| 417 | round_msg.c:434 | delete statement | gz_rmsg_ack_decode | 12-18,12-21,12-24 | killed | test_round_msg test_codec_survivors: round_ack view keeps nothing of an earlier factory_funded |
| 418 | round_msg.c:474 | `>` → `>=` | gz_rmsg_abort_decode | 12-18,12-21,12-24 | killed | test_round_msg test_codec_survivors: '~' (0x7e) is printable, 0x7f is not |
