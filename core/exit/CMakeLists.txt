# The exit engine, tree half (spec/exit.md 6.8; Slice 1.5 plan item P3).
#
#   gazpacho_exit   pure core: strict C11, freestanding, no allocation, no
#                   I/O, no writable data; checked by
#                   tools/check-core-isolation.sh (test exit_isolation)
#
# Not linked into core/node or program/ yet: the wiring is plan items P4
# (the member's "publish my path") and P5 (the host's sweep command).

set(GZ_EXIT_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set(GZ_EXIT_TESTS ${PROJECT_SOURCE_DIR}/tests/exit)
set(GZ_EXIT_SOURCES ${GZ_EXIT_DIR}/exit_engine.c ${GZ_EXIT_DIR}/exit_bundle.c ${GZ_EXIT_DIR}/exit_force.c
                     ${GZ_EXIT_DIR}/exit_cycle.c ${GZ_EXIT_DIR}/exit_hostpath.c ${GZ_EXIT_DIR}/exit_solo.c
                     ${GZ_EXIT_DIR}/exit_request.c ${GZ_EXIT_DIR}/exit_drain.c ${GZ_EXIT_DIR}/exit_rules.c
                     ${GZ_EXIT_DIR}/exit_hostrec.c ${GZ_EXIT_DIR}/exit_tdl.c ${GZ_EXIT_DIR}/exit_sweep.c)

add_library(gazpacho_exit STATIC ${GZ_EXIT_SOURCES})
set_target_properties(gazpacho_exit PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_exit PUBLIC ${GZ_EXIT_DIR}/include)
target_link_libraries(gazpacho_exit PUBLIC gazpacho_core gazpacho_tree_pick)
target_compile_options(gazpacho_exit PRIVATE ${GZ_NEW_CODE_WARNINGS} ${GZ_CORE_FLAGS})

string(JOIN " " GZ_EXIT_SCAN_FLAGS ${CMAKE_C_FLAGS} ${CMAKE_C_FLAGS_${GZ_BUILD_TYPE_UPPER}} -std=c11 ${GZ_CORE_FLAGS}
       -I${GZ_EXIT_DIR}/include -I${PROJECT_SOURCE_DIR}/core/gazpacho/include -I${PROJECT_SOURCE_DIR}/core/tree/include)
add_test(NAME exit_isolation
  COMMAND sh ${PROJECT_SOURCE_DIR}/tools/check-core-isolation.sh ${GZ_ISOLATION_MODE}
          --allow ${PROJECT_SOURCE_DIR}/tools/exit-allowed-calls.txt
          $<TARGET_FILE:gazpacho_exit> --sources ${CMAKE_C_COMPILER} ${GZ_EXIT_SCAN_FLAGS} ${GZ_EXIT_SOURCES})

# The engine over T1 trees at depths 1, 2 and 3, through the real runner,
# against a pretend chain and chain view (the trees are built with the test
# keys through the crypto provider, hence the import library).
# The test is an object library too, so the mutation run links it again
# with each mutated engine.
add_library(test_exit_engine_obj OBJECT ${GZ_EXIT_TESTS}/test_exit_engine.c)
target_link_libraries(test_exit_engine_obj PRIVATE gazpacho_exit gazpacho_tree_import)
target_compile_options(test_exit_engine_obj PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_executable(test_exit_engine $<TARGET_OBJECTS:test_exit_engine_obj>)
target_link_libraries(test_exit_engine PRIVATE gazpacho_exit gazpacho_tree_import)
add_test(NAME exit_engine COMMAND test_exit_engine)
# HH-36 alone: a tip that goes back below E, or was never true (docs/design-2026-12/THREAT-MODEL-2.md 5.2).
add_test(NAME hostile_exit_reorg_end COMMAND test_exit_engine hostile)
set_tests_properties(hostile_exit_reorg_end PROPERTIES LABELS hostile)
# W3 with rule 1 (PAYOUTS) off: the locked watcher's engine without the
# bundle's payouts; its case alone, showing the member unpaid past E.
add_executable(test_exit_bundle_off1 ${GZ_EXIT_TESTS}/test_exit_engine.c ${GZ_EXIT_DIR}/exit_bundle.c)
target_link_libraries(test_exit_bundle_off1 PRIVATE gazpacho_exit gazpacho_tree_import)
target_compile_definitions(test_exit_bundle_off1 PRIVATE GZ_XB_RULE_OFF=1)
target_compile_options(test_exit_bundle_off1 PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME exit_bundle_off1 COMMAND test_exit_bundle_off1)
# spec/safety-rule.md 3b and 3b.1 (review b H-1): the distribution (AX-9) at the exit engine's entry points, with
# the full register (exit_ax) and with the register compiled without AX-5, AX-8 or AX-9, the held set's families
# (GZ_AX_TEST_DROP, test builds only: ax_drop_exit_5, _8, _9). The register's object comes before the libraries, so gz_ax_admit is the reduced register's.
add_executable(test_exit_ax ${PROJECT_SOURCE_DIR}/tests/exit/test_ax_exit.c)
target_link_libraries(test_exit_ax PRIVATE gazpacho_exit)
target_compile_options(test_exit_ax PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME exit_ax COMMAND test_exit_ax)
foreach(drop 5 8 9)
  add_executable(test_exit_ax_drop${drop} ${PROJECT_SOURCE_DIR}/tests/exit/test_ax_exit.c
                 ${PROJECT_SOURCE_DIR}/core/gazpacho/autospend.c)
  target_link_libraries(test_exit_ax_drop${drop} PRIVATE gazpacho_exit)
  target_compile_options(test_exit_ax_drop${drop} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  target_compile_definitions(test_exit_ax_drop${drop} PRIVATE GZ_AX_TEST_DROP=${drop})
  add_test(NAME ax_drop_exit_${drop} COMMAND test_exit_ax_drop${drop})
endforeach()

# The host's forcing scheduler (design 2, piece H2): H6's dates, the schedule,
# force_plan and end_loss.
add_library(test_exit_force_obj OBJECT ${GZ_EXIT_TESTS}/test_exit_force.c)
target_link_libraries(test_exit_force_obj PRIVATE gazpacho_exit)
target_compile_options(test_exit_force_obj PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_executable(test_exit_force $<TARGET_OBJECTS:test_exit_force_obj>)
target_link_libraries(test_exit_force PRIVATE gazpacho_exit)
add_test(NAME exit_force COMMAND test_exit_force)

# The member's close request (Slice 3, piece S3-3; exit.md CH-21, 4.4, 6.1, U-4): the pre-freeze, the two
# saves (T_req, T_sent) and the resend, close_answer_due, close_unanswered and its offer, what ends a request,
# and the host's wrong answers refused (S3-T4, S3-T4b, S3-T5, S3-T7, S3-T13 at the core).
add_library(test_exit_request_obj OBJECT ${GZ_EXIT_TESTS}/test_exit_request.c)
target_link_libraries(test_exit_request_obj PRIVATE gazpacho_exit)
target_compile_options(test_exit_request_obj PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_executable(test_exit_request $<TARGET_OBJECTS:test_exit_request_obj>)
target_link_libraries(test_exit_request PRIVATE gazpacho_exit)
add_test(NAME exit_request COMMAND test_exit_request)

# The in-host drain (Slice 3, piece S3-5; exit.md 6.1, 6.4; SLICE-3-PLAN S3-R6): "pay out everything", the drained
# state, the watch duty's end and its return before a secret is released (S3-T9, S3-T10 at the core). Its hostile
# half alone is the hostile suite's HH-20 (docs/design-2026-12/THREAT-MODEL-2.md 5.2; tests/hostile/ctest-manifest.json).
add_library(test_exit_drain_obj OBJECT ${GZ_EXIT_TESTS}/test_exit_drain.c)
target_link_libraries(test_exit_drain_obj PRIVATE gazpacho_exit)
target_compile_options(test_exit_drain_obj PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_executable(test_exit_drain $<TARGET_OBJECTS:test_exit_drain_obj>)
target_link_libraries(test_exit_drain PRIVATE gazpacho_exit)
add_test(NAME exit_drain COMMAND test_exit_drain)
add_test(NAME hostile_drain COMMAND test_exit_drain hostile)
set_tests_properties(hostile_drain PROPERTIES LABELS hostile)

# The member's sweeps after leaving alone (exit.md 6.3 step 7; UPSTREAM-COMPARE.md X-9, X-10, D-upcmp-7): when
# each of its own delayed outputs is due, the batch, the fee from the swept value, the dust rule, the save points,
# a reorganised parent, release builds ("not enabled"). Its hostile half: never early, a reorganised or replaced
# parent, a conflicting spend, a corrupt record (tests/hostile/ctest-manifest.json).
add_library(test_exit_sweep_obj OBJECT ${GZ_EXIT_TESTS}/test_exit_sweep.c)
target_link_libraries(test_exit_sweep_obj PRIVATE gazpacho_exit)
target_compile_options(test_exit_sweep_obj PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_executable(test_exit_sweep $<TARGET_OBJECTS:test_exit_sweep_obj>)
target_link_libraries(test_exit_sweep PRIVATE gazpacho_exit)
add_test(NAME exit_sweep COMMAND test_exit_sweep)
add_test(NAME hostile_sweep COMMAND test_exit_sweep hostile)
set_tests_properties(hostile_sweep PROPERTIES LABELS hostile)
# The sweep's construction (wallet/sweep) on a member's own commitment with two payments in flight: the items, the
# batched transaction, its exact weight and fee, the script-path signature hash against the channel's own, and the
# proposed signer purpose 0x0612 (D-sweeps-1): every wider request refused, signed only through the test-only hook
# (signer/tests/sweep_test_hook.c). Its hostile half: the wider requests.
add_executable(test_sweep_build ${GZ_EXIT_TESTS}/test_sweep_build.c)
target_link_libraries(test_sweep_build PRIVATE gazpacho_wallet_sweep gazpacho_signer_sweep_test_hook gazpacho_exit
                      gazpacho_tree)
target_compile_options(test_sweep_build PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME exit_sweep_build COMMAND test_sweep_build)
add_test(NAME hostile_sweep_signer COMMAND test_sweep_build hostile)
set_tests_properties(hostile_sweep_signer PROPERTIES LABELS hostile)

# Replacement cycling (exit.md 5.4; B0-14, B0-15), the host's own defence
# (REPLACEMENT-CYCLING.md 7.3): schedule C's climb under the operator's
# budget, the split budget and the push, to the satoshi, and the attacker's
# cheapest hold-and-release theft over every hold pattern (the split defends
# a 100,000-sat stake; one shared budget or no climb does not).
add_library(test_exit_cycle_obj OBJECT ${GZ_EXIT_TESTS}/test_exit_cycle.c)
target_link_libraries(test_exit_cycle_obj PRIVATE gazpacho_exit)
target_compile_options(test_exit_cycle_obj PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_executable(test_exit_cycle $<TARGET_OBJECTS:test_exit_cycle_obj>)
target_link_libraries(test_exit_cycle PRIVATE gazpacho_exit)
add_test(NAME exit_cycle COMMAND test_exit_cycle)
# The host's path (the router path's commitment and HTLC-timeout; its forced
# exit): the triggers (a foreign spend of a keyless anchor or of the member's
# to_remote; a conflicting spend of the HTLC-timeout's input), the secret
# from the conflict's witness, the carried climb across a lock wait, alerts
# on chain facts only, a restart.
add_library(test_exit_hostpath_obj OBJECT ${GZ_EXIT_TESTS}/test_exit_hostpath.c)
target_link_libraries(test_exit_hostpath_obj PRIVATE gazpacho_exit)
target_compile_options(test_exit_hostpath_obj PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_executable(test_exit_hostpath $<TARGET_OBJECTS:test_exit_hostpath_obj>)
target_link_libraries(test_exit_hostpath PRIVATE gazpacho_exit)
add_test(NAME exit_hostpath COMMAND test_exit_hostpath)

# The solo tree's end-date payout procedure (solo-4; exit.md 6.4a as amended
# 2026-12-20): the walk, the fee-help presets and their limits (every number
# [TENTATIVE, owner to confirm], one place: gz_xso_params_default), H never
# undercut, holds confirmed by two servers giving exactly one log entry and
# one alert and a resolved event at their end, the person's preview and
# confirm, payout_hold, RS-1 and RS-3 to RS-3i to the satoshi.
add_library(test_exit_solo_obj OBJECT ${GZ_EXIT_TESTS}/test_exit_solo.c)
target_link_libraries(test_exit_solo_obj PRIVATE gazpacho_exit)
target_compile_options(test_exit_solo_obj PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_executable(test_exit_solo $<TARGET_OBJECTS:test_exit_solo_obj>)
target_link_libraries(test_exit_solo PRIVATE gazpacho_exit)
add_test(NAME exit_solo COMMAND test_exit_solo)
# The solo tree's end-date walk in the engine (solo-4 part 2a): exit_solo.c driven by exit_engine.c over T1-4's solo
# tree, a pretend chain, mempool and three fee servers, a journal cut after any save; a model of random worlds. Its
# hostile half alone is the hostile suite's HH-34 (docs/design-2026-12/THREAT-MODEL-2.md 5.2).
add_library(test_exit_solo_walk_obj OBJECT ${GZ_EXIT_TESTS}/test_exit_solo_walk.c)
target_link_libraries(test_exit_solo_walk_obj PRIVATE gazpacho_exit gazpacho_tree_import)
target_compile_options(test_exit_solo_walk_obj PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_executable(test_exit_solo_walk $<TARGET_OBJECTS:test_exit_solo_walk_obj>)
target_link_libraries(test_exit_solo_walk PRIVATE gazpacho_exit gazpacho_tree_import)
add_test(NAME exit_solo_walk COMMAND test_exit_solo_walk)
add_test(NAME hostile_solo_walk COMMAND test_exit_solo_walk hostile)
set_tests_properties(hostile_solo_walk PROPERTIES LABELS hostile)
# Leaving before the end date (part 2c; tests/exit/solo_leave.h): the same world with every member's wallet on one
# chain; its hostile half is HH-39. The leavers' model of random worlds runs on its own (a mutant's run has 60 of them).
add_test(NAME exit_solo_leave_model COMMAND test_exit_solo_walk leavemodel 1200)
add_test(NAME hostile_solo_leave COMMAND test_exit_solo_walk leave)
set_tests_properties(hostile_solo_leave PROPERTIES LABELS hostile)
# The bundle and the locked watcher of a solo tree's factory (solo-4 part 2b): exit_bundle.c's entries loaded into the
# walk with no key, over the same world with several factories, locks and unlocks; a model of random worlds. Its hostile
# half alone is the hostile suite's HH-37.
add_library(test_exit_solo_bundle_obj OBJECT ${GZ_EXIT_TESTS}/test_exit_solo_bundle.c)
target_link_libraries(test_exit_solo_bundle_obj PRIVATE gazpacho_exit gazpacho_tree_import)
target_compile_options(test_exit_solo_bundle_obj PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_executable(test_exit_solo_bundle $<TARGET_OBJECTS:test_exit_solo_bundle_obj>)
target_link_libraries(test_exit_solo_bundle PRIVATE gazpacho_exit gazpacho_tree_import)
add_test(NAME exit_solo_bundle COMMAND test_exit_solo_bundle)
add_test(NAME hostile_solo_locked COMMAND test_exit_solo_bundle hostile)
set_tests_properties(hostile_solo_locked PROPERTIES LABELS hostile)
if(GZ_PYTHON3)
  # nothing outside this library reaches the walk, and a solo-tree factory is still refused at load
  add_test(NAME exit_solo_unreachable COMMAND ${GZ_PYTHON3} ${GZ_EXIT_TESTS}/check_solo_unreachable.py ${PROJECT_SOURCE_DIR})
  add_test(NAME exit_solo_unreachable_selftest COMMAND ${GZ_PYTHON3} ${GZ_EXIT_TESTS}/check_solo_unreachable.py --self-test)
  add_test(NAME exit_begin_callers COMMAND ${GZ_PYTHON3} ${GZ_EXIT_TESTS}/check_begin_callers.py ${PROJECT_SOURCE_DIR})
endif()

# The host's recovery in a design-2 solo tree, first part (docs/design-2026-12/HOST-RECOVERY.md): the plan, the dates,
# the notice, the path and the host's latest commitment, saved before sent, and where the host's coins are. Its random
# worlds alone, every satoshi accounted for, are the hostile suite's HH-35 (THREAT-MODEL-2.md 5.2). The commitments
# come from the channel library (the test's only; core/exit does not link it).
add_library(test_exit_hostrec_obj OBJECT ${GZ_EXIT_TESTS}/test_exit_hostrec.c)
target_link_libraries(test_exit_hostrec_obj PRIVATE gazpacho_exit gazpacho_channel gazpacho_tree_import)
target_compile_options(test_exit_hostrec_obj PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_executable(test_exit_hostrec $<TARGET_OBJECTS:test_exit_hostrec_obj>)
target_link_libraries(test_exit_hostrec PRIVATE gazpacho_exit gazpacho_channel gazpacho_tree_import)
add_test(NAME exit_hostrec COMMAND test_exit_hostrec)
add_test(NAME hostile_host_recovery COMMAND test_exit_hostrec hostile)
# T_dl from the counted tip and the clock (exit_tdl.c): lying, lagging and silent servers, wrong clocks, restarts.
add_library(test_exit_tdl_obj OBJECT ${GZ_EXIT_TESTS}/test_exit_tdl.c)
target_link_libraries(test_exit_tdl_obj PRIVATE gazpacho_exit)
target_compile_options(test_exit_tdl_obj PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_executable(test_exit_tdl $<TARGET_OBJECTS:test_exit_tdl_obj>)
target_link_libraries(test_exit_tdl PRIVATE gazpacho_exit)
add_test(NAME exit_tdl COMMAND test_exit_tdl)
set_tests_properties(hostile_host_recovery PROPERTIES LABELS hostile)
# MT-86: only test builds call it, and a release refuses its records (the last part removes this check with the marker)
if(GZ_PYTHON3)
  add_test(NAME hostrec_unreachable COMMAND ${GZ_PYTHON3} -I ${GZ_EXIT_TESTS}/check_hostrec_unreachable.py ${PROJECT_SOURCE_DIR})
endif()
# The same on a real regtest node (GZ_BITCOIN_BIN: the folder holding bitcoind; skipped without it): every member gone,
# every round of the host a fresh process, a reorganisation, the payouts refused at E, every satoshi from the blocks.
add_executable(hostrec_regtest ${PROJECT_SOURCE_DIR}/tests/regtest/hostrec_regtest.c)
# the test keys and every signature: gazpacho_signer_exit_test_keys (signer/CMakeLists.txt; docs/notes/signer.md 7.1)
target_link_libraries(hostrec_regtest PRIVATE gazpacho_exit gazpacho_channel gazpacho_tree_import
                      gazpacho_signer_exit_test_keys)
target_compile_options(hostrec_regtest PRIVATE ${GZ_NEW_CODE_WARNINGS})
if(GZ_PYTHON3)
  add_test(NAME exit_hostrec_regtest
    COMMAND ${GZ_PYTHON3} -I ${PROJECT_SOURCE_DIR}/tests/regtest/hostrec_regtest.py $<TARGET_FILE:hostrec_regtest>
            ${CMAKE_CURRENT_BINARY_DIR}/hostrec_regtest_work)
  set_tests_properties(exit_hostrec_regtest PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
endif()

# RD2-4 on regtest (piece H2; the driver is in tests/regtest/force_regtest.c).
# The T1-4 D2 tree, member 1's host commitment and the host's spare sweep,
# signed with the test keys; the host forces member 1 out when the
# scheduler says (GZ_BITCOIN_BIN: the folder holding bitcoind; skipped
# without it). Also runs the schedule switched off (forcing from
# host_force_by) and requires the spare to be lost then.
add_executable(force_regtest ${PROJECT_SOURCE_DIR}/tests/regtest/force_regtest.c)
# the test keys and every signature: gazpacho_signer_exit_test_keys (signer/CMakeLists.txt; docs/notes/signer.md 7.1)
target_link_libraries(force_regtest PRIVATE gazpacho_exit gazpacho_channel gazpacho_tree_import
                      gazpacho_signer_exit_test_keys)
target_compile_options(force_regtest PRIVATE ${GZ_NEW_CODE_WARNINGS})
if(GZ_PYTHON3)
  add_test(NAME exit_force_regtest
    COMMAND ${GZ_PYTHON3} -I ${PROJECT_SOURCE_DIR}/tests/regtest/force_regtest.py $<TARGET_FILE:force_regtest>
            ${CMAKE_CURRENT_BINARY_DIR}/force_regtest_work)
  set_tests_properties(exit_force_regtest PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
  # Slice 3, piece S3-2 (H-4): the host answers a close request by forcing from T_recv; the member's output is
  # max(b, 330) to the sat by T_recv + CLOSE_ANSWER_BLOCKS; kill points K-H1 to K-H3; a late request starts
  # nothing (tests/regtest/answer_regtest.py, on the same driver)
  add_test(NAME exit_answer_regtest
    COMMAND ${GZ_PYTHON3} -I ${PROJECT_SOURCE_DIR}/tests/regtest/answer_regtest.py $<TARGET_FILE:force_regtest>
            ${CMAKE_CURRENT_BINARY_DIR}/answer_regtest_work)
  set_tests_properties(exit_answer_regtest PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
  # Slice 3, piece S3-3 (CH-21, U-4): the member's close request; close_unanswered exactly past T_sent + 152, an
  # offer only; the host's wrong answers refused and the member leaving by force with exactly its balance; T_sent
  # from the first live send (S3-T4b); kill points K-M1 to K-M3 (tests/regtest/request_regtest.py, same driver)
  add_test(NAME exit_request_regtest
    COMMAND ${GZ_PYTHON3} -I ${PROJECT_SOURCE_DIR}/tests/regtest/request_regtest.py $<TARGET_FILE:force_regtest>
            ${CMAKE_CURRENT_BINARY_DIR}/request_regtest_work unreachable nearend kills)
  set_tests_properties(exit_request_regtest PROPERTIES TIMEOUT 1500 SKIP_RETURN_CODE 77)
  # Slice 3, piece S3-5 (SLICE-3-PLAN S3-R6, S3-T9): member 1 drained: no watch_by, the payouts watched, the payout
  # at E shown not owed with the amount that applies at each tip; paid exactly that at E with the host stopped (before
  # and after its path is published); nothing when the host forces it at host_spare_by (tests/regtest/drain_regtest.py)
  add_test(NAME exit_drain_regtest
    COMMAND ${GZ_PYTHON3} -I ${PROJECT_SOURCE_DIR}/tests/regtest/drain_regtest.py $<TARGET_FILE:force_regtest>
            ${CMAKE_CURRENT_BINARY_DIR}/drain_regtest_work stopped leaf forced)
  set_tests_properties(exit_drain_regtest PROPERTIES TIMEOUT 1500 SKIP_RETURN_CODE 77)
endif()
# The hostile suite's HH-19 (docs/design-2026-12/THREAT-MODEL-2.md 5.2): a host silent after a close request,
# and a host answering it wrong; the same script's two hostile scenarios (tests/hostile/ctest-manifest.json).
# A hostile ctest runs on the configured Python (Python3_EXECUTABLE, as every other hostile ctest), the
# interpreter the manifest's ${PYTHON} stands for; a python3 found on PATH can be another file.
if(Python3_Interpreter_FOUND)
  add_test(NAME hostile_close_request
    COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tests/regtest/request_regtest.py $<TARGET_FILE:force_regtest>
            ${CMAKE_CURRENT_BINARY_DIR}/hostile_close_request_work unanswered hostile)
  set_tests_properties(hostile_close_request PROPERTIES TIMEOUT 1500 SKIP_RETURN_CODE 77 LABELS hostile)
endif()

# DG-2 (docs/notes/diag-explain.md 5.6, 6.4): the plan and preview errors'
# registry rows, with explanations off and on.
add_executable(test_exit_rules ${GZ_EXIT_TESTS}/test_exit_rules.c)
target_link_libraries(test_exit_rules PRIVATE gazpacho_exit)
target_compile_options(test_exit_rules PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME exit_rules COMMAND test_exit_rules)
add_test(NAME exit_rules_explained COMMAND test_exit_rules)
set_tests_properties(exit_rules_explained PROPERTIES ENVIRONMENT "GZ_TEST_EXPLAIN=1")

# The mutants of tests/exit/exit_mutants.txt (reviews A and B of #104), each
# compiled into the engine alone and linked with what the build made; every
# one must be killed by exit_engine. Plain builds on Linux only: a sanitizer
# or fuzzer build would need its runtime on the link line too.
# A sanitizer passed in CMAKE_C_FLAGS rather than GZ_SANITIZE counts too (the
# same test as the top-level CMakeLists.txt). Until 2026-12-14 it did not, so
# the MemorySanitizer build (.github/actions/gz-build/configs.sh: msan) ran this
# list with every mutant instrumented: 939, 943 and 649 s on the last three
# green merge-queue runs (ci.yml, "clang MemorySanitizer"), then a timeout at
# the 1200 s limit with 403 of 405 mutants done (run 49192855795). A mutant
# under MSan proves nothing the plain run does not: the same list runs
# un-instrumented in the required checks "build (OFF)" (gcc, 150 to 269 s)
# and "clang (plain)" (173 to 315 s) on every merge-queue run, and sharded in
# the nightly deep checks (tools/deep-checks.py, "exit"); exit_engine itself
# still runs under MSan.
if(GZ_PYTHON3 AND NOT GZ_SANITIZE AND NOT GZ_LIBFUZZER AND NOT CMAKE_C_FLAGS MATCHES "-fsanitize="
   AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
  string(REPLACE " " ";" GZ_EXIT_MUT_FLAGS "${CMAKE_C_FLAGS} ${CMAKE_C_FLAGS_${GZ_BUILD_TYPE_UPPER}}")
  file(GENERATE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/exit_mutants.cfg CONTENT
"cc=${CMAKE_C_COMPILER}
flags=${GZ_EXIT_MUT_FLAGS}
obj=$<JOIN:$<TARGET_OBJECTS:test_exit_engine_obj>,;>
force_obj=$<JOIN:$<TARGET_OBJECTS:test_exit_force_obj>,;>
cycle_obj=$<JOIN:$<TARGET_OBJECTS:test_exit_cycle_obj>,;>
hostpath_obj=$<JOIN:$<TARGET_OBJECTS:test_exit_hostpath_obj>,;>
solo_obj=$<JOIN:$<TARGET_OBJECTS:test_exit_solo_obj>,;>
request_obj=$<JOIN:$<TARGET_OBJECTS:test_exit_request_obj>,;>
drain_obj=$<JOIN:$<TARGET_OBJECTS:test_exit_drain_obj>,;>
sweep_obj=$<JOIN:$<TARGET_OBJECTS:test_exit_sweep_obj>,;>
solo_walk_obj=$<JOIN:$<TARGET_OBJECTS:test_exit_solo_walk_obj>,;>
solo_bundle_obj=$<JOIN:$<TARGET_OBJECTS:test_exit_solo_bundle_obj>,;>
hostrec_obj=$<JOIN:$<TARGET_OBJECTS:test_exit_hostrec_obj>,;>
tdl_obj=$<JOIN:$<TARGET_OBJECTS:test_exit_tdl_obj>,;>
lib=$<TARGET_LINKER_FILE:gazpacho_channel>;$<TARGET_LINKER_FILE:gazpacho_signing>;$<TARGET_LINKER_FILE:gazpacho_tree_import>;$<TARGET_LINKER_FILE:gazpacho_superscalar>;$<TARGET_LINKER_FILE:gazpacho_tree>;$<TARGET_LINKER_FILE:gazpacho_core>;$<TARGET_LINKER_FILE:secp256k1>;$<TARGET_LINKER_FILE:OpenSSL::Crypto>
")
  # The list as GZ_EXIT_MUTANT_PARTS tests, exit_mutants_1 to _N, each the
  # mutants whose name falls in its part (tools/mutate-exit.py --part K/N: the
  # name's SHA-256 modulo N, so a mutant keeps its part as the list grows), side
  # by side. In one piece, exit_mutants took up to 922 s of its 1,200 s limit
  # in clang plain (77 %) and 731 s in gcc (tools/ctest-weights-*.json), and
  # then timed out at 1,200 s in "clang (plain, shard 1)" (#414's run). With
  # 736 mutants the largest of six parts held 142 (19 %); at two compile jobs
  # each (PROCESSORS 2, so ctest -j 4 runs at most two parts at once) that was
  # about 2 x 0.19 x 922 = 356 s, 30 % of the limit. The limit is unchanged.
  # Since 2026-12-30 the list holds 1,215 and the largest part 216 (18 %): by
  # the same time a mutant about 2 x 0.18 x 922 x 1,215 / 736 = 541 s, 45 % of
  # the limit, an estimate until a full CI run times the parts (rev449f N-2).
  # Fourteen parts since 2027-01-01: with 1,313 mutants part 2 of six held 234
  # and took 995 s in clang plain, 83 % of the limit, over the 80 % at which
  # tools/check-test-times.py fails (merge-queue run 53195729065). Of fourteen
  # the largest holds 108: 459 s at that run's time a mutant, 38 %.
  # A part that nears the limit is answered with more parts, never a longer
  # limit.
  # tests/tools/test_exit_mutant_parts.py checks that the parts hold every
  # mutant exactly once.
  set(GZ_EXIT_MUTANT_PARTS 14)
  foreach(k RANGE 1 ${GZ_EXIT_MUTANT_PARTS})
    add_test(NAME exit_mutants_${k}
      COMMAND ${GZ_PYTHON3} -I ${PROJECT_SOURCE_DIR}/tools/mutate-exit.py --cfg ${CMAKE_CURRENT_BINARY_DIR}/exit_mutants.cfg
              -j 2 --part ${k}/${GZ_EXIT_MUTANT_PARTS})
    set_tests_properties(exit_mutants_${k} PROPERTIES TIMEOUT 1200 PROCESSORS 2)
  endforeach()
endif()

# The member's exit engine on its design-2 payouts against a real Bitcoin Core
# regtest node (GZ_BITCOIN_BIN: the folder holding bitcoind; skipped without
# it; DESIGN-2-BUILD.md 4.1 pieces W1 and W2): RD2-1 (the distribution at E),
# RD2-2 (the root kickoff published: the tree payout below it), RD2-3 (the
# path to the leaf kickoff: the leaf transaction, then the channel and spare
# payouts) and RD2-6 (the host's commitment in the mempool: replaced by the
# channel payout and its child within the gain, and not beyond it).
add_executable(exit_regtest ${PROJECT_SOURCE_DIR}/tests/regtest/exit_regtest.c)
# the test keys and every signature: gazpacho_signer_exit_test_keys (signer/CMakeLists.txt; docs/notes/signer.md 7.1)
target_link_libraries(exit_regtest PRIVATE gazpacho_exit gazpacho_tree_import gazpacho_storage_crypto
                      gazpacho_signer_exit_test_keys)
target_compile_options(exit_regtest PRIVATE ${GZ_NEW_CODE_WARNINGS})
# W3 with rule 1 (PAYOUTS) off: the locked watcher without the bundle's payouts (the loss, on regtest).
add_executable(exit_regtest_off1 ${PROJECT_SOURCE_DIR}/tests/regtest/exit_regtest.c ${GZ_EXIT_DIR}/exit_bundle.c)
target_link_libraries(exit_regtest_off1 PRIVATE gazpacho_exit gazpacho_tree_import gazpacho_storage_crypto
                      gazpacho_signer_exit_test_keys)
target_compile_definitions(exit_regtest_off1 PRIVATE GZ_XB_RULE_OFF=1)
target_compile_options(exit_regtest_off1 PRIVATE ${GZ_NEW_CODE_WARNINGS})
if(GZ_PYTHON3)
  add_test(NAME exit_payout_regtest
    COMMAND ${GZ_PYTHON3} -I ${PROJECT_SOURCE_DIR}/tests/regtest/exit_regtest.py $<TARGET_FILE:exit_regtest>
            ${CMAKE_CURRENT_BINARY_DIR}/exit_regtest_work $<TARGET_FILE:exit_regtest_off1>
            $<TARGET_FILE:gazpacho-test>)
  set_tests_properties(exit_payout_regtest PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
endif()

# DESIGN-2-BUILD.md 4.1 T1 and part of T2 at the engine level: every member of a
# T1-4 design-2 factory runs its own exit engine (exit_regtest, its own process
# and journal) against two regtest nodes; RD2-1, RD2-2, RD2-3, RD2-9 and RD2-11,
# with a chain ledger of the whole funding.
if(GZ_PYTHON3)
  add_test(NAME d2_hostgone_regtest
    COMMAND ${GZ_PYTHON3} -I ${PROJECT_SOURCE_DIR}/tests/regtest/d2_hostgone_regtest.py $<TARGET_FILE:exit_regtest>
            ${CMAKE_CURRENT_BINARY_DIR}/d2_hostgone_work)
  set_tests_properties(d2_hostgone_regtest PROPERTIES TIMEOUT 1800 SKIP_RETURN_CODE 77)
  # The same scenarios on the factory the host's builder proposes since B0-3: spare rule 1 (terms.md 4.2a;
  # funding 407,019, every spare 799), every amount T8's. The run above stays: rule 0 is what a design-2
  # factory saved before rule 1 keeps for its life (MT-55).
  add_test(NAME d2_hostgone_rule1_regtest
    COMMAND ${GZ_PYTHON3} -I ${PROJECT_SOURCE_DIR}/tests/regtest/d2_hostgone_regtest.py $<TARGET_FILE:exit_regtest>
            ${CMAKE_CURRENT_BINARY_DIR}/d2_hostgone_rule1_work)
  set_tests_properties(d2_hostgone_rule1_regtest PROPERTIES TIMEOUT 1800 SKIP_RETURN_CODE 77
                       ENVIRONMENT "GZ_TEST_SPARE_RULE=1")
endif()

# Replacement cycling on regtest (exit.md 5.4 and 11.4 as reworked by REPLACEMENT-CYCLING.md 7.3;
# B0-14, B0-15). CI ONLY (written without bitcoind; skipped without GZ_BITCOIN_BIN).
# exit_cycle_regtest: a member's exit, a busy miner at 0.15 sat/vB, the member's engine pushing
# wallet children at the estimate, an attacker evicting and double-spending them before every
# block: every push a fresh txid (CYC-3), never a climb (members never climb, D-cycle-3).
# exit_hostpath_regtest (CYC-6b): the classic attack on the host's HTLC-timeout; with the
# operator's budget the attacker spends more than the stake and the timeout confirms by its
# deadline; with none it is stalled past it; the secret from the first conflict either way.
add_executable(hostpath_regtest ${PROJECT_SOURCE_DIR}/tests/regtest/hostpath_regtest.c)
target_link_libraries(hostpath_regtest PRIVATE gazpacho_exit)
target_compile_options(hostpath_regtest PRIVATE ${GZ_NEW_CODE_WARNINGS})
if(GZ_PYTHON3)
  add_test(NAME exit_hostpath_regtest
    COMMAND ${GZ_PYTHON3} -I ${PROJECT_SOURCE_DIR}/tests/regtest/hostpath_regtest.py $<TARGET_FILE:hostpath_regtest>
            ${CMAKE_CURRENT_BINARY_DIR}/hostpath_regtest_work)
  set_tests_properties(exit_hostpath_regtest PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
  add_test(NAME exit_cycle_regtest
    COMMAND ${GZ_PYTHON3} -I ${PROJECT_SOURCE_DIR}/tests/regtest/cycle_regtest.py $<TARGET_FILE:exit_regtest>
            ${CMAKE_CURRENT_BINARY_DIR}/cycle_regtest_work)
  set_tests_properties(exit_cycle_regtest PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
endif()

# The member's sweeps on regtest (exit.md 6.3 step 7; UPSTREAM-COMPARE.md X-9, X-10 and section 3a's gate line;
# SLICE-3-PLAN S3-T4 (a)): member 1 leaves alone on T1-4's D2 tree, its own commitment confirms, and the engine
# (core/exit/exit_sweep.c) sweeps to_local after W_host and each second stage after its own delay, exact to the sat,
# across a restart at every save point and a reorganised commitment; never sent early (the node refuses the same
# sweep one block before). Signed through the test-only hook (signer/tests/sweep_test_hook.c).
add_executable(sweep_regtest ${PROJECT_SOURCE_DIR}/tests/regtest/sweep_regtest.c)
target_link_libraries(sweep_regtest PRIVATE gazpacho_exit gazpacho_channel gazpacho_tree_import gazpacho_wallet_sweep
                      gazpacho_signer_sweep_test_hook gazpacho_signer_exit_test_keys)
target_compile_options(sweep_regtest PRIVATE ${GZ_NEW_CODE_WARNINGS})
if(GZ_PYTHON3)
  add_test(NAME exit_sweep_regtest
    COMMAND ${GZ_PYTHON3} -I ${PROJECT_SOURCE_DIR}/tests/regtest/sweep_regtest.py $<TARGET_FILE:sweep_regtest>
            ${CMAKE_CURRENT_BINARY_DIR}/sweep_regtest_work)
  set_tests_properties(exit_sweep_regtest PROPERTIES TIMEOUT 1800 SKIP_RETURN_CODE 77)
endif()

# solo-4 on regtest (exit.md 6.4a; SOLO-TREE.md 6: RS-1, RS-3d, RS-3e, RS-3g, RS-3j, RS-4 and the
# lying server): T1-4's solo tree, its payouts and children signed with the test keys, the
# procedure's decisions from core/exit/exit_solo.c at each tip fed with the node's own mempool.
add_executable(solo_payout_regtest ${PROJECT_SOURCE_DIR}/tests/regtest/solo_payout_regtest.c)
# the test keys and every signature: gazpacho_signer_exit_test_keys (signer/CMakeLists.txt; docs/notes/signer.md 7.1)
target_link_libraries(solo_payout_regtest PRIVATE gazpacho_exit gazpacho_tree_import gazpacho_signer_exit_test_keys)
target_compile_options(solo_payout_regtest PRIVATE ${GZ_NEW_CODE_WARNINGS})
if(GZ_PYTHON3)
  add_test(NAME exit_solo_payout_regtest
    COMMAND ${GZ_PYTHON3} -I ${PROJECT_SOURCE_DIR}/tests/regtest/solo_payout_regtest.py $<TARGET_FILE:solo_payout_regtest>
            ${CMAKE_CURRENT_BINARY_DIR}/solo_payout_regtest_work)
  set_tests_properties(exit_solo_payout_regtest PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
  # Leaving before the end date (part 2c): every member of a real solo tree runs its own engine (exit_regtest,
  # GZ_TEST_SOLO=1), one or two leave early, and a chain ledger follows every satoshi of the funding.
  add_test(NAME exit_solo_leave_regtest
    COMMAND ${GZ_PYTHON3} -I ${PROJECT_SOURCE_DIR}/tests/regtest/solo_leave_regtest.py $<TARGET_FILE:exit_regtest>
            $<TARGET_FILE:solo_payout_regtest> ${CMAKE_CURRENT_BINARY_DIR}/solo_leave_regtest_work)
  set_tests_properties(exit_solo_leave_regtest PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
endif()
