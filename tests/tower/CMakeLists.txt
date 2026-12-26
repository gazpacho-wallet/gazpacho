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

# T-1, the rung verifier (gazpacho/tower_verify.h): the honest rows of the
# pre-signing map built by the channel's builders and signed by the member's
# signer (the two-party simulator) or the reference (V-CH-15), every refusal,
# single-byte changes, the work bounds.
add_executable(test_tower_verify test_tower_verify.c)
target_link_libraries(test_tower_verify PRIVATE gazpacho_tower gazpacho_channel gazpacho_signer gazpacho_signer_test_hold)
target_include_directories(test_tower_verify PRIVATE ${CMAKE_SOURCE_DIR}/tests/channel)
target_compile_options(test_tower_verify PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME tower_verify COMMAND test_tower_verify ${CMAKE_SOURCE_DIR}/tests/channel/vectors.txt)
# T-1's fuzz target: with -DGZ_LIBFUZZER=ON linked with libFuzzer
# (tools/run-fuzz.sh, corpus fuzz/corpus/tower_verify), else the plain
# driver (tests/net/fuzz_main.c) as a CTest test.
if(GZ_LIBFUZZER)
  add_executable(fuzz_tower_verify fuzz_tower_verify.c)
  target_link_options(fuzz_tower_verify PRIVATE -fsanitize=fuzzer)
else()
  add_executable(fuzz_tower_verify fuzz_tower_verify.c ${CMAKE_SOURCE_DIR}/tests/net/fuzz_main.c)
  add_test(NAME tower_verify_fuzz COMMAND fuzz_tower_verify 100000)
endif()
target_link_libraries(fuzz_tower_verify PRIVATE gazpacho_tower)
target_compile_options(fuzz_tower_verify PRIVATE ${GZ_NEW_CODE_WARNINGS})
