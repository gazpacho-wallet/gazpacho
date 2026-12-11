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
    ${GZ_CH_DIR}/chan_engine.c ${GZ_CH_DIR}/chan_penalty.c ${GZ_CH_DIR}/chan_watch.c)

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

# Each rule switched off (gazpacho/channel_rules.h): the library's sources
# compiled again into a test executable of its own, which asserts the loss
# the rule prevents. Never a library; nothing else links these objects.
set(GZ_CH_OFF_TEST_1 test_channel.c)
set(GZ_CH_OFF_TEST_2 test_channel.c)
set(GZ_CH_OFF_TEST_3 test_channel.c)
set(GZ_CH_OFF_TEST_4 test_channel.c)
set(GZ_CH_OFF_TEST_5 test_channel_htlc.c)
foreach(rule 1 2 3 4 5)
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
target_link_libraries(test_channel_engine PRIVATE gazpacho_channel gazpacho_signer)
target_include_directories(test_channel_engine PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_engine PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_engine COMMAND test_channel_engine)
# The zero-balance gate (safety-rule.md 12; channel.md 14; C513): an INTERIM factory's channel holds no member
# balance on every path the engine can credit, against a design-2 control. Required by
# tools/check-zero-balance-gate.py.
add_executable(test_channel_interim ${GZ_CH_TESTS}/test_channel_interim.c)
target_link_libraries(test_channel_interim PRIVATE gazpacho_channel gazpacho_signer gazpacho_tree)
target_include_directories(test_channel_interim PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_interim PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_interim_zero_balance COMMAND test_channel_interim)
foreach(rule 11 12)
  add_executable(test_channel_engine_off${rule} ${GZ_CH_TESTS}/test_channel_engine.c ${GZ_CH_DIR}/chan_engine.c)
  target_link_libraries(test_channel_engine_off${rule} PRIVATE gazpacho_channel gazpacho_signer)
  target_include_directories(test_channel_engine_off${rule} PRIVATE ${GZ_CH_TESTS})
  target_compile_definitions(test_channel_engine_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  target_compile_options(test_channel_engine_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME channel_engine_off${rule} COMMAND test_channel_engine_off${rule})
endforeach()
add_executable(test_channel_updates ${GZ_CH_TESTS}/test_channel_updates.c)
target_link_libraries(test_channel_updates PRIVATE gazpacho_channel gazpacho_signer)
target_include_directories(test_channel_updates PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_updates PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_updates COMMAND test_channel_updates)
foreach(rule 13 14 23)
  add_executable(test_channel_updates_off${rule} ${GZ_CH_TESTS}/test_channel_updates.c ${GZ_CH_DIR}/chan_engine.c)
  target_link_libraries(test_channel_updates_off${rule} PRIVATE gazpacho_channel gazpacho_signer)
  target_include_directories(test_channel_updates_off${rule} PRIVATE ${GZ_CH_TESTS})
  target_compile_definitions(test_channel_updates_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  target_compile_options(test_channel_updates_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME channel_updates_off${rule} COMMAND test_channel_updates_off${rule})
endforeach()
add_executable(test_channel_reconnect ${GZ_CH_TESTS}/test_channel_reconnect.c)
target_link_libraries(test_channel_reconnect PRIVATE gazpacho_channel gazpacho_signer)
target_include_directories(test_channel_reconnect PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_reconnect PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_reconnect COMMAND test_channel_reconnect)
foreach(rule 15 24)
  add_executable(test_channel_reconnect_off${rule} ${GZ_CH_TESTS}/test_channel_reconnect.c ${GZ_CH_DIR}/chan_engine.c)
  target_link_libraries(test_channel_reconnect_off${rule} PRIVATE gazpacho_channel gazpacho_signer)
  target_include_directories(test_channel_reconnect_off${rule} PRIVATE ${GZ_CH_TESTS})
  target_compile_definitions(test_channel_reconnect_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  target_compile_options(test_channel_reconnect_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME channel_reconnect_off${rule} COMMAND test_channel_reconnect_off${rule})
endforeach()
add_executable(test_channel_limits ${GZ_CH_TESTS}/test_channel_limits.c)
target_link_libraries(test_channel_limits PRIVATE gazpacho_channel gazpacho_signer)
target_include_directories(test_channel_limits PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_limits PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_limits COMMAND test_channel_limits)
foreach(rule 16 17 18 19 20)
  add_executable(test_channel_limits_off${rule} ${GZ_CH_TESTS}/test_channel_limits.c ${GZ_CH_DIR}/chan_engine.c
                 ${GZ_CH_DIR}/chan_commit.c)
  target_link_libraries(test_channel_limits_off${rule} PRIVATE gazpacho_channel gazpacho_signer)
  target_include_directories(test_channel_limits_off${rule} PRIVATE ${GZ_CH_TESTS})
  target_compile_definitions(test_channel_limits_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  target_compile_options(test_channel_limits_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME channel_limits_off${rule} COMMAND test_channel_limits_off${rule})
endforeach()
add_executable(test_channel_record ${GZ_CH_TESTS}/test_channel_record.c)
target_link_libraries(test_channel_record PRIVATE gazpacho_channel gazpacho_signer)
target_include_directories(test_channel_record PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_record PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_record COMMAND test_channel_record)
foreach(rule 21)
  add_executable(test_channel_record_off${rule} ${GZ_CH_TESTS}/test_channel_record.c ${GZ_CH_DIR}/chan_engine.c)
  target_link_libraries(test_channel_record_off${rule} PRIVATE gazpacho_channel gazpacho_signer)
  target_include_directories(test_channel_record_off${rule} PRIVATE ${GZ_CH_TESTS})
  target_compile_definitions(test_channel_record_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  target_compile_options(test_channel_record_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME channel_record_off${rule} COMMAND test_channel_record_off${rule})
endforeach()
add_executable(test_channel_penalty ${GZ_CH_TESTS}/test_channel_penalty.c)
target_link_libraries(test_channel_penalty PRIVATE gazpacho_channel gazpacho_signer)
target_include_directories(test_channel_penalty PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_penalty PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_penalty COMMAND test_channel_penalty)
foreach(rule 22)
  add_executable(test_channel_penalty_off${rule} ${GZ_CH_TESTS}/test_channel_penalty.c ${GZ_CH_DIR}/chan_penalty.c)
  target_link_libraries(test_channel_penalty_off${rule} PRIVATE gazpacho_channel gazpacho_signer)
  target_include_directories(test_channel_penalty_off${rule} PRIVATE ${GZ_CH_TESTS})
  target_compile_definitions(test_channel_penalty_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  target_compile_options(test_channel_penalty_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME channel_penalty_off${rule} COMMAND test_channel_penalty_off${rule})
endforeach()

# The member's watch on the channel's outputs (SL2-E1b): the penalty file
# and what a spend asks for; rules 25 and 26 off show the loss.
add_executable(test_channel_watch ${GZ_CH_TESTS}/test_channel_watch.c)
target_link_libraries(test_channel_watch PRIVATE gazpacho_channel gazpacho_signer)
target_include_directories(test_channel_watch PRIVATE ${GZ_CH_TESTS})
target_compile_options(test_channel_watch PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME channel_watch COMMAND test_channel_watch)
foreach(rule 25 26)
  add_executable(test_channel_watch_off${rule} ${GZ_CH_TESTS}/test_channel_watch.c ${GZ_CH_DIR}/chan_watch.c)
  target_link_libraries(test_channel_watch_off${rule} PRIVATE gazpacho_channel gazpacho_signer)
  target_include_directories(test_channel_watch_off${rule} PRIVATE ${GZ_CH_TESTS})
  target_compile_definitions(test_channel_watch_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  target_compile_options(test_channel_watch_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME channel_watch_off${rule} COMMAND test_channel_watch_off${rule})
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
