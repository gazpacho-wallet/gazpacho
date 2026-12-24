# The tower library's tests (TB-L1 to TB-L6, TB-M4's pure half).
# A member's requests in these tests are signed by signer/'s test-only library
# (signer/tests/tw_test_keys.h); the member's side (tower_member) signs through
# the wallet signer's session keys (signer-process.md 5.9).
foreach(name tower_lib tower_engine tower_sched tower_wire tower_vectors tower_member)
  add_executable(test_${name} test_${name}.c)
  target_link_libraries(test_${name} PRIVATE gazpacho_tower gazpacho_tower_member gazpacho_signer_tower_test_keys)
  target_include_directories(test_${name} PRIVATE ${CMAKE_SOURCE_DIR}/tests/program)
  target_compile_options(test_${name} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME ${name} COMMAND test_${name})
endforeach()
# The wire tables of watchtower.md 3.4 against the code's (TB-S1).
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_FOUND)
  add_test(NAME tower_wire_spec
    COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/wire_table.py
            ${CMAKE_SOURCE_DIR}/spec/watchtower.md $<TARGET_FILE:test_tower_wire>)
endif()
# The listener over BOLT 8 on loopback (TB-P3).
add_executable(test_tower_serve test_tower_serve.c)
target_link_libraries(test_tower_serve PRIVATE gazpacho_tower_link gazpacho_tower_member gazpacho_signer_tower_test_keys)
target_include_directories(test_tower_serve PRIVATE ${CMAKE_SOURCE_DIR}/tests/program)
target_compile_options(test_tower_serve PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME tower_serve COMMAND test_tower_serve)
set_tests_properties(tower_serve PROPERTIES TIMEOUT 120)
# Hostile sessions against the tower (the hostile-first rule, docs/TESTING.md): blobs built to make it
# broadcast what 4.2 forbids or hold storage past retain_until (bad fees, a rung on another outpoint, a
# backup blob posing as a state blob, a bad whole blob, an orphaned second stage), and a stranger
# holding a connection with pings or a slow message (3.4). Mutants m10, m11, m17, m29, m30, r04, r05.
add_test(NAME hostile_tower_blobs COMMAND test_tower_sched hostile)
set_tests_properties(hostile_tower_blobs PROPERTIES LABELS hostile)
# The work per block under a stranger's load, timed against fixed budgets (reviews rev381a M4, rev381b M-1;
# test_tower_sched.c "the work per block, timed"): 100,000 strangers' blobs in every run, 1,000,000 (about
# 4 GB) with the slow tests. Skipped (77) under a sanitizer or valgrind.
add_test(NAME tower_sched_perf COMMAND test_tower_sched perf 100000)
set_tests_properties(tower_sched_perf PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
add_test(NAME tower_sched_perf_1m COMMAND test_tower_sched perf 1000000)
set_tests_properties(tower_sched_perf_1m PROPERTIES TIMEOUT 1800 SKIP_RETURN_CODE 77 LABELS slow RUN_SERIAL TRUE)
# Reviews rev381e and rev381f H-1 at the scale of the attack: 100,000 strangers' overdue ladders over 16
# prefixes, and the honest member's rung sent at each of 130 blocks (test_tower_sched.c overdue_load).
add_test(NAME hostile_tower_overdue COMMAND test_tower_sched overdue 100000)
set_tests_properties(hostile_tower_overdue PROPERTIES LABELS hostile TIMEOUT 600)
add_test(NAME hostile_tower_slow_peer COMMAND test_tower_serve hostile)
set_tests_properties(hostile_tower_slow_peer PROPERTIES LABELS hostile TIMEOUT 120)
# The program's view of the chain (program/tower/twview.h): its rules, and a tick's lookups in O(1)
# each (review rev381e H-2), timed against a fixed budget; unbudgeted under a sanitizer or valgrind.
add_executable(test_tower_view test_tower_view.c)
target_link_libraries(test_tower_view PRIVATE gazpacho_tower_view gazpacho_signer_tower_test_keys)
target_include_directories(test_tower_view PRIVATE ${CMAKE_SOURCE_DIR}/tests/program)
target_compile_options(test_tower_view PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME tower_view COMMAND test_tower_view)
# The durable store: a crash at every write and sync; compaction; the key file rule.
add_executable(test_tower_store test_tower_store.c)
target_link_libraries(test_tower_store PRIVATE gazpacho_tower_store gazpacho_signer_tower_test_keys)
target_compile_options(test_tower_store PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME tower_store COMMAND test_tower_store)

# The tower on regtest (TB-T0, TB-T1): a member offline, the host publishes a
# revoked state, the tower answers, amounts to the satoshi; the second
# stage, bad records, the climb under relative locks, a restart, a reorg,
# the network and root refusals. Needs GZ_BITCOIN_BIN (skipped without it).
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_FOUND)
  add_test(NAME tower_regtest
    COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/regtest_tower.py
            $<TARGET_FILE:gazpacho-tower-test> $<TARGET_FILE:gz-tower-client> ${CMAKE_CURRENT_BINARY_DIR}/regtest_tower)
  set_tests_properties(tower_regtest PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
  # rev2nd196 F3: a state blob stored after its trigger confirmed, or while it is in the mempool,
  # is answered at once, without a restart.
  add_test(NAME tower_regtest_late
    COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/regtest_rev2nd196.py
            $<TARGET_FILE:gazpacho-tower-test> $<TARGET_FILE:gz-tower-client> ${CMAKE_CURRENT_BINARY_DIR}/regtest_late)
  set_tests_properties(tower_regtest_late PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
endif()

# Packaging (TB-P5): the template unit, the example configurations, the refusals.
add_test(NAME tower_packaging
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/packaging.sh $<TARGET_FILE:gazpacho-tower>
          ${CMAKE_SOURCE_DIR}/program/tower/deploy ${CMAKE_CURRENT_BINARY_DIR}/packaging)
set_tests_properties(tower_packaging PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77)

# rev2nd184 (scratch): failing tests for the review's findings.
add_executable(test_rev2nd184 test_rev2nd184.c)
target_link_libraries(test_rev2nd184 PRIVATE gazpacho_tower_store gazpacho_signer_tower_test_keys)
add_test(NAME rev2nd184 COMMAND test_rev2nd184)

# The second review of #196 (rev2nd196): the listener's handshake off the
# acceptor (F1), the scan's "not answered" (F2), watch_by (F4).
add_executable(test_rev2nd196 test_rev2nd196.c)
target_link_libraries(test_rev2nd196 PRIVATE gazpacho_tower_link gazpacho_tower_member gazpacho_signer_tower_test_keys)
target_include_directories(test_rev2nd196 PRIVATE ${CMAKE_SOURCE_DIR}/tests/program)
target_compile_options(test_rev2nd196 PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME rev2nd196 COMMAND test_rev2nd196)
set_tests_properties(rev2nd196 PROPERTIES TIMEOUT 180)
