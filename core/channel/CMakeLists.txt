# The channel's transactions (spec/channel.md 4 and 5; docs/SLICE-2-PLAN.md
# SL2-B1a and SL2-B1b). Built on tentative owner decisions (2026-12-07).
#
#   gazpacho_channel   public data only: builds the commitments, the HTLC
#                      transactions and their children, their signature
#                      hashes, and verifies the other side's signatures. No
#                      secret key, no signature made (the signer's,
#                      signer/channel.c). secp256k1-zkp for public-key
#                      arithmetic, core/signing for SHA-256.

set(GZ_CH_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set(GZ_CH_TESTS ${PROJECT_SOURCE_DIR}/tests/channel)
set(GZ_CH_SOURCES ${GZ_CH_DIR}/chan_tx.c ${GZ_CH_DIR}/chan_script.c ${GZ_CH_DIR}/chan_commit.c ${GZ_CH_DIR}/chan_htlc.c
    ${GZ_CH_DIR}/chan_engine.c ${GZ_CH_DIR}/chan_penalty.c ${GZ_CH_DIR}/chan_watch.c ${GZ_CH_DIR}/chan_pfile.c
    ${GZ_CH_DIR}/chan_copy.c
    ${GZ_CH_DIR}/chan_claim.c
    ${GZ_CH_DIR}/chan_hostpub.c
    ${GZ_CH_DIR}/chan_rungs.c
    ${GZ_CH_DIR}/chan_cover.c
    ${GZ_CH_DIR}/chan_fee.c)

add_library(gazpacho_channel STATIC ${GZ_CH_SOURCES})
set_target_properties(gazpacho_channel PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_channel PUBLIC ${GZ_CH_DIR}/include)
target_link_libraries(gazpacho_channel PUBLIC gazpacho_signing secp256k1)
target_compile_options(gazpacho_channel PRIVATE ${GZ_NEW_CODE_WARNINGS} -pedantic -Wvla)

# The vectors (spec/channel.md 18) and the simulator outcome tests (19).
add_executable(test_channel ${GZ_CH_TESTS}/test_channel.c)
target_link_libraries(test_channel PRIVATE gazpacho_channel)
target_compile_options(test_channel PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel COMMAND test_channel ${GZ_CH_TESTS}/vectors.txt)
add_executable(test_channel_htlc ${GZ_CH_TESTS}/test_channel_htlc.c)
target_link_libraries(test_channel_htlc PRIVATE gazpacho_channel)
target_compile_options(test_channel_htlc PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_htlc COMMAND test_channel_htlc ${GZ_CH_TESTS}/vectors.txt)
# CE-4 (CLAIM-SAFETY 5.1): the member's claim ladder on the host's commitment, V-CH-15
add_executable(test_channel_rungs ${GZ_CH_TESTS}/test_channel_rungs.c)
target_link_libraries(test_channel_rungs PRIVATE gazpacho_channel)
target_compile_options(test_channel_rungs PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_rungs COMMAND test_channel_rungs ${GZ_CH_TESTS}/vectors.txt)

# Each rule switched off (gazpacho/channel_rules.h): the library's sources
# compiled again into a test executable of its own, which asserts the loss
# the rule prevents. Never a library; nothing else links these objects.
set(GZ_CH_OFF_TEST_1 test_channel.c)
set(GZ_CH_OFF_TEST_2 test_channel.c)
set(GZ_CH_OFF_TEST_3 test_channel.c)
set(GZ_CH_OFF_TEST_4 test_channel.c)
set(GZ_CH_OFF_TEST_5 test_channel_htlc.c)
set(GZ_CH_OFF_TEST_35 test_channel_htlc.c)
set(GZ_CH_OFF_TEST_36 test_channel_rungs.c)
foreach(rule 1 2 3 4 5 35 36)
  add_executable(test_channel_off${rule} ${GZ_CH_TESTS}/${GZ_CH_OFF_TEST_${rule}} ${GZ_CH_SOURCES})
  set_target_properties(test_channel_off${rule} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
  target_include_directories(test_channel_off${rule} PRIVATE ${GZ_CH_DIR}/include)
  target_link_libraries(test_channel_off${rule} PRIVATE gazpacho_signing secp256k1)
  target_compile_definitions(test_channel_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  target_compile_options(test_channel_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME channel_rule_off${rule} COMMAND test_channel_off${rule} ${GZ_CH_TESTS}/vectors.txt)
endforeach()

# The update protocol in the two-party simulator (SL2-B4a1, SL2-B4a2):
# the engine with the signer behind its port (signer/, linked by the test
# only; the library itself holds no key).
add_executable(test_channel_engine ${GZ_CH_TESTS}/test_channel_engine.c)
target_link_libraries(test_channel_engine PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
target_include_directories(test_channel_engine PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_engine PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_engine COMMAND test_channel_engine)
# The zero-balance gate (safety-rule.md 12; channel.md 14; C513): an INTERIM factory's channel holds no member
# balance on every path the engine can credit, against a design-2 control. Required by
# tools/check-zero-balance-gate.py.
add_executable(test_channel_interim ${GZ_CH_TESTS}/test_channel_interim.c)
target_link_libraries(test_channel_interim PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold gazpacho_tree)
target_include_directories(test_channel_interim PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_interim PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_interim_zero_balance COMMAND test_channel_interim)
# CN-18 (rule 34): with the freeze off, the gate failing with a balance held fails the payment back (the loss).
foreach(rule 34)
  add_executable(test_channel_interim_off${rule} ${GZ_CH_TESTS}/test_channel_interim.c ${GZ_CH_DIR}/chan_engine.c)
  target_link_libraries(test_channel_interim_off${rule} PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold gazpacho_tree)
  target_include_directories(test_channel_interim_off${rule} PRIVATE ${GZ_CH_TESTS})
  target_compile_definitions(test_channel_interim_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  target_compile_options(test_channel_interim_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME channel_interim_off${rule} COMMAND test_channel_interim_off${rule})
endforeach()
foreach(rule 11 12)
  add_executable(test_channel_engine_off${rule} ${GZ_CH_TESTS}/test_channel_engine.c ${GZ_CH_DIR}/chan_engine.c)
  target_link_libraries(test_channel_engine_off${rule} PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
  target_include_directories(test_channel_engine_off${rule} PRIVATE ${GZ_CH_TESTS})
  target_compile_definitions(test_channel_engine_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  target_compile_options(test_channel_engine_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME channel_engine_off${rule} COMMAND test_channel_engine_off${rule})
endforeach()
add_executable(test_channel_updates ${GZ_CH_TESTS}/test_channel_updates.c)
target_link_libraries(test_channel_updates PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
target_include_directories(test_channel_updates PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_updates PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_updates COMMAND test_channel_updates)
foreach(rule 13 14 23)
  add_executable(test_channel_updates_off${rule} ${GZ_CH_TESTS}/test_channel_updates.c ${GZ_CH_DIR}/chan_engine.c)
  target_link_libraries(test_channel_updates_off${rule} PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
  target_include_directories(test_channel_updates_off${rule} PRIVATE ${GZ_CH_TESTS})
  target_compile_definitions(test_channel_updates_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  target_compile_options(test_channel_updates_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME channel_updates_off${rule} COMMAND test_channel_updates_off${rule})
endforeach()
# A refused payment never closes an honest channel (7.4, 12.1; rule 38): the four ways it did, cut or crashed at every
# step, and what a cheating peer tries; with the rule off, each closes the channel.
add_executable(test_channel_refusals ${GZ_CH_TESTS}/test_channel_refusals.c)
target_link_libraries(test_channel_refusals PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
target_include_directories(test_channel_refusals PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_refusals PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_refusals COMMAND test_channel_refusals)
foreach(part 0 1 2 3 4 5)
  add_test(NAME channel_refusals_broken${part} COMMAND test_channel_refusals broken ${part} 6)
endforeach()
foreach(rule 38)
  add_executable(test_channel_refusals_off${rule} ${GZ_CH_TESTS}/test_channel_refusals.c ${GZ_CH_DIR}/chan_engine.c)
  target_link_libraries(test_channel_refusals_off${rule} PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
  target_include_directories(test_channel_refusals_off${rule} PRIVATE ${GZ_CH_TESTS})
  target_compile_definitions(test_channel_refusals_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  target_compile_options(test_channel_refusals_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME channel_refusals_off${rule} COMMAND test_channel_refusals_off${rule})
endforeach()
# A host's fee change, or a payment it offers, never fails an honest channel (7.1; rules 39 and 40): the shortest
# histories that failed, the most the host may set against the worst the member can still do, a slot of the member's
# emptied and filled again; the host's recovery stopping the channel at every point of a fee change; random histories of
# two honest sides against the rule worked out by arithmetic. The histories are seeds 1 to 60 in parts of twenty: far
# from ctest's limit, and enough in each part for the test's quotas of rare events (a program stopped inside a call),
# which a part of ten can miss by the draw alone (seeds 41 to 50 did). With rule 39 off, honest channels fail and stop;
# with rule 40 off (the member's own check), none does: the host's check is enough by itself.
add_executable(test_channel_feechange ${GZ_CH_TESTS}/test_channel_feechange.c)
target_link_libraries(test_channel_feechange PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
target_include_directories(test_channel_feechange PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_feechange PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_feechange COMMAND test_channel_feechange)
foreach(first 0 20 40)
  add_test(NAME channel_feechange_histories_${first} COMMAND test_channel_feechange histories 20 ${first})
endforeach()
# A few long histories: 1,000 steps each.
foreach(first 100 103)
  add_test(NAME channel_feechange_long_${first} COMMAND test_channel_feechange histories 3 ${first} 1000)
  set_tests_properties(channel_feechange_long_${first} PROPERTIES LABELS slow)
endforeach()
# HH-43 alone: a host that uses fee changes to push a member out (docs/design-2026-12/THREAT-MODEL-2.md 5.2).
add_test(NAME hostile_fee_squeeze COMMAND test_channel_feechange hostile)
set_tests_properties(hostile_fee_squeeze PROPERTIES LABELS hostile)
foreach(rule 39 40)
  add_executable(test_channel_feechange_off${rule} ${GZ_CH_TESTS}/test_channel_feechange.c ${GZ_CH_DIR}/chan_engine.c)
  target_link_libraries(test_channel_feechange_off${rule} PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
  target_include_directories(test_channel_feechange_off${rule} PRIVATE ${GZ_CH_TESTS})
  target_compile_definitions(test_channel_feechange_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  target_compile_options(test_channel_feechange_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME channel_feechange_off${rule} COMMAND test_channel_feechange_off${rule})
endforeach()
foreach(first 20 40)   # seeds 21 to 60; each part must hold a channel that fails and one that stops
  add_test(NAME channel_feechange_off39_histories_${first} COMMAND test_channel_feechange_off39 histories 20 ${first})
endforeach()
foreach(first 0 20 40)
  add_test(NAME channel_feechange_off40_histories_${first} COMMAND test_channel_feechange_off40 histories 20 ${first})
endforeach()
add_executable(test_channel_reconnect ${GZ_CH_TESTS}/test_channel_reconnect.c)
target_link_libraries(test_channel_reconnect PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
target_include_directories(test_channel_reconnect PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_reconnect PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_reconnect COMMAND test_channel_reconnect)
foreach(rule 15 24)
  add_executable(test_channel_reconnect_off${rule} ${GZ_CH_TESTS}/test_channel_reconnect.c ${GZ_CH_DIR}/chan_engine.c)
  target_link_libraries(test_channel_reconnect_off${rule} PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
  target_include_directories(test_channel_reconnect_off${rule} PRIVATE ${GZ_CH_TESTS})
  target_compile_definitions(test_channel_reconnect_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  target_compile_options(test_channel_reconnect_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME channel_reconnect_off${rule} COMMAND test_channel_reconnect_off${rule})
endforeach()
add_executable(test_channel_limits ${GZ_CH_TESTS}/test_channel_limits.c)
target_link_libraries(test_channel_limits PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
target_include_directories(test_channel_limits PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_limits PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_limits COMMAND test_channel_limits)
foreach(rule 16 17 18 19 20)
  add_executable(test_channel_limits_off${rule} ${GZ_CH_TESTS}/test_channel_limits.c ${GZ_CH_DIR}/chan_engine.c
                 ${GZ_CH_DIR}/chan_commit.c)
  target_link_libraries(test_channel_limits_off${rule} PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
  target_include_directories(test_channel_limits_off${rule} PRIVATE ${GZ_CH_TESTS})
  target_compile_definitions(test_channel_limits_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  target_compile_options(test_channel_limits_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME channel_limits_off${rule} COMMAND test_channel_limits_off${rule})
endforeach()
add_executable(test_channel_record ${GZ_CH_TESTS}/test_channel_record.c)
target_link_libraries(test_channel_record PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
target_include_directories(test_channel_record PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_record PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_record COMMAND test_channel_record)
foreach(rule 21)
  add_executable(test_channel_record_off${rule} ${GZ_CH_TESTS}/test_channel_record.c ${GZ_CH_DIR}/chan_engine.c)
  target_link_libraries(test_channel_record_off${rule} PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
  target_include_directories(test_channel_record_off${rule} PRIVATE ${GZ_CH_TESTS})
  target_compile_definitions(test_channel_record_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  target_compile_options(test_channel_record_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME channel_record_off${rule} COMMAND test_channel_record_off${rule})
endforeach()
add_executable(test_channel_penalty ${GZ_CH_TESTS}/test_channel_penalty.c)
target_link_libraries(test_channel_penalty PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
target_include_directories(test_channel_penalty PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_penalty PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_penalty COMMAND test_channel_penalty)
# SL2-B6c: the ladder profile's sizes, ladders and chain race
add_executable(test_channel_ladder ${GZ_CH_TESTS}/test_channel_ladder.c)
target_link_libraries(test_channel_ladder PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold gazpacho_tower
                      gazpacho_tower_member gazpacho_tower_chan)
target_include_directories(test_channel_ladder PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_ladder PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_ladder COMMAND test_channel_ladder)
# SL2-B7: the state blobs, backup blobs and folder copy, and a member restored from the folder
add_executable(test_channel_blob ${GZ_CH_TESTS}/test_channel_blob.c)
target_link_libraries(test_channel_blob PRIVATE gazpacho_tower_chan gazpacho_channel gazpacho_signer gazpacho_signer_test_hold
                      gazpacho_exit gazpacho_tree gazpacho_tree_import gazpacho_tower gazpacho_signer_tower_test_keys)
target_include_directories(test_channel_blob PRIVATE ${GZ_CH_TESTS} ${PROJECT_SOURCE_DIR}/tests/tower)
target_compile_options(test_channel_blob PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_blob COMMAND test_channel_blob)
# spec/safety-rule.md 3b (AX-R1; review a M2): the penalties handed to a tower and to the locked watcher's penalty
# file ask the register first; with the full register (channel_ax_handoff) and with it compiled without AX-1
# (GZ_AX_TEST_DROP, a test build only: ax_drop_handoff_1). The register's object comes before the libraries.
add_executable(test_channel_ax_handoff ${GZ_CH_TESTS}/test_ax_handoff.c)
target_link_libraries(test_channel_ax_handoff PRIVATE gazpacho_tower_chan gazpacho_channel)
target_compile_options(test_channel_ax_handoff PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_ax_handoff COMMAND test_channel_ax_handoff)
add_executable(test_channel_ax_handoff_drop1 ${GZ_CH_TESTS}/test_ax_handoff.c ${PROJECT_SOURCE_DIR}/core/gazpacho/autospend.c)
target_link_libraries(test_channel_ax_handoff_drop1 PRIVATE gazpacho_tower_chan gazpacho_channel)
target_compile_options(test_channel_ax_handoff_drop1 PRIVATE ${GZ_NEW_CODE_WARNINGS})
target_compile_definitions(test_channel_ax_handoff_drop1 PRIVATE GZ_AX_TEST_DROP=1)
add_test(NAME ax_drop_handoff_1 COMMAND test_channel_ax_handoff_drop1)
foreach(rule 22)
  add_executable(test_channel_penalty_off${rule} ${GZ_CH_TESTS}/test_channel_penalty.c ${GZ_CH_DIR}/chan_penalty.c)
  target_link_libraries(test_channel_penalty_off${rule} PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
  target_include_directories(test_channel_penalty_off${rule} PRIVATE ${GZ_CH_TESTS})
  target_compile_definitions(test_channel_penalty_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  target_compile_options(test_channel_penalty_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME channel_penalty_off${rule} COMMAND test_channel_penalty_off${rule})
endforeach()

# The member's watch on the channel's outputs (SL2-E1b): the penalty file
# and what a spend asks for; rules 25 and 26 off show the loss.
add_executable(test_channel_watch ${GZ_CH_TESTS}/test_channel_watch.c)
target_link_libraries(test_channel_watch PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
target_include_directories(test_channel_watch PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_watch PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_watch COMMAND test_channel_watch)
foreach(rule 25 26)
  add_executable(test_channel_watch_off${rule} ${GZ_CH_TESTS}/test_channel_watch.c ${GZ_CH_DIR}/chan_watch.c)
  target_link_libraries(test_channel_watch_off${rule} PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
  target_include_directories(test_channel_watch_off${rule} PRIVATE ${GZ_CH_TESTS})
  target_compile_definitions(test_channel_watch_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  target_compile_options(test_channel_watch_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME channel_watch_off${rule} COMMAND test_channel_watch_off${rule})
endforeach()

# SL2-D1: the penalty file's entries and the locked watcher's claims.
add_executable(test_channel_pfile ${GZ_CH_TESTS}/test_channel_pfile.c)
target_link_libraries(test_channel_pfile PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
target_include_directories(test_channel_pfile PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_pfile PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_pfile COMMAND test_channel_pfile)
foreach(rule 29)
  add_executable(test_channel_pfile_off${rule} ${GZ_CH_TESTS}/test_channel_pfile.c ${GZ_CH_DIR}/chan_pfile.c)
  target_link_libraries(test_channel_pfile_off${rule} PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
  target_include_directories(test_channel_pfile_off${rule} PRIVATE ${GZ_CH_TESTS})
  target_compile_definitions(test_channel_pfile_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  target_compile_options(test_channel_pfile_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME channel_pfile_off${rule} COMMAND test_channel_pfile_off${rule})
endforeach()

# SL2-D2: the counting copy against L5 and L9.
add_executable(test_channel_copy ${GZ_CH_TESTS}/test_channel_copy.c)
target_link_libraries(test_channel_copy PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
target_include_directories(test_channel_copy PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_copy PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_copy COMMAND test_channel_copy)
foreach(rule 30)
  add_executable(test_channel_copy_off${rule} ${GZ_CH_TESTS}/test_channel_copy.c ${GZ_CH_DIR}/chan_copy.c)
  target_link_libraries(test_channel_copy_off${rule} PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
  target_include_directories(test_channel_copy_off${rule} PRIVATE ${GZ_CH_TESTS})
  target_compile_definitions(test_channel_copy_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  target_compile_options(test_channel_copy_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME channel_copy_off${rule} COMMAND test_channel_copy_off${rule})
endforeach()

add_executable(test_channel_claim ${GZ_CH_TESTS}/test_channel_claim.c)
target_link_libraries(test_channel_claim PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
target_include_directories(test_channel_claim PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_claim PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_claim COMMAND test_channel_claim)
foreach(rule 31)
  add_executable(test_channel_claim_off${rule} ${GZ_CH_TESTS}/test_channel_claim.c ${GZ_CH_DIR}/chan_claim.c)
  target_link_libraries(test_channel_claim_off${rule} PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
  target_include_directories(test_channel_claim_off${rule} PRIVATE ${GZ_CH_TESTS})
  target_compile_definitions(test_channel_claim_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  target_compile_options(test_channel_claim_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME channel_claim_off${rule} COMMAND test_channel_claim_off${rule})
endforeach()

# The host's own latest commitment, ready to publish, and the member's it may meet (docs/design-2026-12/
# HOST-RECOVERY.md): rebuilt from the saved state, its signature verified, what is not the latest told apart.
add_executable(test_channel_hostpub ${GZ_CH_TESTS}/test_channel_hostpub.c)
target_link_libraries(test_channel_hostpub PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
target_include_directories(test_channel_hostpub PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_hostpub PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_hostpub COMMAND test_channel_hostpub)

# SL2-D3c: the fee source, row 186's order, one coin per concurrent child.
add_executable(test_channel_fee ${GZ_CH_TESTS}/test_channel_fee.c)
target_link_libraries(test_channel_fee PRIVATE gazpacho_channel)
target_compile_options(test_channel_fee PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_fee COMMAND test_channel_fee)
foreach(rule 32 33)
  add_executable(test_channel_fee_off${rule} ${GZ_CH_TESTS}/test_channel_fee.c ${GZ_CH_DIR}/chan_fee.c)
  target_link_libraries(test_channel_fee_off${rule} PRIVATE gazpacho_channel)
  target_compile_definitions(test_channel_fee_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  target_compile_options(test_channel_fee_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME channel_fee_off${rule} COMMAND test_channel_fee_off${rule})
endforeach()

find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
  add_test(NAME channel_vectors_py
    COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/channel-vectors.py --check ${GZ_CH_TESTS}/vectors.txt)
  # C365, C430: no two channel rules share a number, and every rule-off
  # build names a rule that exists; the selftest shows a shared id fails.
  add_test(NAME channel_rules_unique
    COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/check-channel-rules.py ${PROJECT_SOURCE_DIR})
  add_test(NAME channel_rules_unique_selftest
    COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tests/tools/test_check_channel_rules.py)
endif()
add_executable(test_rev2nd200 ${GZ_CH_TESTS}/test_rev2nd200.c)
target_link_libraries(test_rev2nd200 PRIVATE gazpacho_channel)
target_include_directories(test_rev2nd200 PRIVATE ${GZ_CH_TESTS})
add_test(NAME channel_rev2nd200 COMMAND test_rev2nd200)

# CS-13 on regtest (CLAIM-SAFETY 9.7 item 3, CE-4): the claim ladder's locks and
# replacements at Bitcoin Core's default relay settings, from the reference
# ladder V-CH-15 ties to the C builder. Skipped without GZ_BITCOIN_BIN.
if(GZ_PYTHON3)
  add_test(NAME channel_claim_regtest
    COMMAND ${GZ_PYTHON3} -I ${PROJECT_SOURCE_DIR}/tests/regtest/claim_regtest.py
            ${CMAKE_CURRENT_BINARY_DIR}/claim_regtest_work)
  set_tests_properties(channel_claim_regtest PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
  # HH-38 (terms.md 9 "The claim delay"): the host's HTLC-timeout confirms after exactly D blocks, never one earlier
  add_test(NAME channel_claim_delay_regtest
    COMMAND ${GZ_PYTHON3} -I ${PROJECT_SOURCE_DIR}/tests/regtest/claim_delay_regtest.py
            ${CMAKE_CURRENT_BINARY_DIR}/claim_delay_regtest_work)
  set_tests_properties(channel_claim_delay_regtest PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
endif()

# SOLO-TREE.md 6 (solo-3), RS-2, RS-2b and RS-2c on a real Bitcoin Core
# regtest node (GZ_BITCOIN_BIN: the folder holding bitcoind; skipped without
# it): T1-4's solo tree built by the rules and checked against the import,
# each channel's commitment from this library in the solo form (CN-1b,
# nSequence 1), the release and the sockpuppet's fresh nSequence-0 spend,
# all signed with the test keys; the refusals as not BIP 68 final, the
# member's anchor child confirming the node and evicting the sockpuppet's
# child, and every channel amount asserted.
add_executable(solo_regtest ${PROJECT_SOURCE_DIR}/tests/regtest/solo_regtest.c)
target_link_libraries(solo_regtest PRIVATE gazpacho_channel gazpacho_tree_import gazpacho_signer_exit_test_keys)
target_compile_options(solo_regtest PRIVATE ${GZ_NEW_CODE_WARNINGS})
if(GZ_PYTHON3)
  add_test(NAME channel_solo_regtest
    COMMAND ${GZ_PYTHON3} -I ${PROJECT_SOURCE_DIR}/tests/regtest/solo_regtest.py $<TARGET_FILE:solo_regtest>
            ${CMAKE_CURRENT_BINARY_DIR}/solo_regtest_work)
  set_tests_properties(channel_solo_regtest PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
endif()

# J-1, the release journaled (CLAIM-SAFETY 9.7, spec/journal.md 9.2a): the
# release saves the signed claim ladder before the fulfil leaves; a refusal
# releases nothing; a crash at each action of the release.
add_executable(test_channel_j1 ${GZ_CH_TESTS}/test_channel_j1.c)
target_link_libraries(test_channel_j1 PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
target_include_directories(test_channel_j1 PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_j1 PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_j1 COMMAND test_channel_j1)

# CE-2, the ladder signed at release and the rung message (MILESTONE-PLAN 4, G2; COVER-1.0 0W.6; #376's
# messages.md 14.12): claim_rung_sigs (1062), the member's check of the host's rung signatures against its own
# rungs, a covered release (waits without them, refused when they fail, journaled with them), a crash at each
# action, CS-20 and CS-21. The host's signatures come from a test key under signer/.
add_executable(test_channel_ce2 ${GZ_CH_TESTS}/test_channel_ce2.c)
target_link_libraries(test_channel_ce2 PRIVATE gazpacho_channel gazpacho_signer gazpacho_signer_test_hold
                      gazpacho_signer_exit_test_keys)
target_include_directories(test_channel_ce2 PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_ce2 PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_ce2 COMMAND test_channel_ce2)
