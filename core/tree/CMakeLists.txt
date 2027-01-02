# The factory tree from signed lobby terms, and the creation checks
# (spec/terms.md 4, spec/signing-round.md 4.1 and 13, spec/safety-rule.md C1
# to C11 and H1, spec/exit.md 4.1 to 4.4).
#
#   gazpacho_tree         pure core: strict C11, freestanding, no allocation,
#                         no I/O, no writable data; checked by
#                         tools/check-core-isolation.sh (test tree_isolation)
#   gazpacho_tree_import  the build through the imported SuperScalar code and a
#                         crypto provider on secp256k1-zkp; outside the core

set(GZ_TREE_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set(GZ_TREE_TESTS ${PROJECT_SOURCE_DIR}/tests/tree)

set(GZ_TREE_SOURCES ${GZ_TREE_DIR}/sha256.c ${GZ_TREE_DIR}/terms.c ${GZ_TREE_DIR}/shape.c ${GZ_TREE_DIR}/model.c
    ${GZ_TREE_DIR}/payout.c ${GZ_TREE_DIR}/propose.c
    ${GZ_TREE_DIR}/checks.c ${GZ_TREE_DIR}/exit.c ${GZ_TREE_DIR}/gate.c ${GZ_TREE_DIR}/solo.c ${GZ_TREE_DIR}/crosscheck.c)
# The core's own flags (GZ_CORE_FLAGS, top-level CMakeLists.txt): strict C11,
# freestanding, no VLAs, -fno-common, and no floating-point or vector
# registers where the compiler can promise it.
add_library(gazpacho_tree STATIC ${GZ_TREE_SOURCES})
set_target_properties(gazpacho_tree PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_tree PUBLIC ${GZ_TREE_DIR}/include)
# The rule registry's numbers (gazpacho/rules_ids.h: no dependency) and gazpacho/autospend.h, for its
# compile-time family labels (spec/safety-rule.md 3b): headers only, no code of core/gazpacho is linked.
target_include_directories(gazpacho_tree PUBLIC ${PROJECT_SOURCE_DIR}/core/gazpacho/include)
target_compile_options(gazpacho_tree PRIVATE ${GZ_NEW_CODE_WARNINGS} ${GZ_CORE_FLAGS})

# The test builds' own copy (top-level CMakeLists.txt, "The solo tree's switch"): the same sources with
# GZ_SOLO_TEST_BUILD, under which the host proposes the solo tree and a member requires it (terms.md 4.2b). PUBLIC:
# what is compiled against this copy reads the same gazpacho/tree.h as it does. No program people install links it.
# The mark GZ_SOLO_COPY_NOT_A_RELEASE comes from here alone: the macro without it does not compile (D-switch8-1).
add_library(gazpacho_tree_solo STATIC ${GZ_TREE_SOURCES})
set_target_properties(gazpacho_tree_solo PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_tree_solo PUBLIC ${GZ_TREE_DIR}/include ${PROJECT_SOURCE_DIR}/core/gazpacho/include)
target_compile_options(gazpacho_tree_solo PRIVATE ${GZ_NEW_CODE_WARNINGS} ${GZ_CORE_FLAGS})
target_compile_definitions(gazpacho_tree_solo PUBLIC GZ_SOLO_TEST_BUILD=1 GZ_SOLO_COPY_NOT_A_RELEASE=1)

add_library(gazpacho_tree_import STATIC import/tree_import.c)
target_link_libraries(gazpacho_tree_import PUBLIC gazpacho_tree_pick gazpacho_superscalar secp256k1)
target_compile_options(gazpacho_tree_import PRIVATE ${GZ_NEW_CODE_WARNINGS})

# The same isolation rules as the rest of the core (core_isolation): the
# library, in this build's mode, and its sources scanned with this build's flags.
string(JOIN " " GZ_TREE_SCAN_FLAGS ${CMAKE_C_FLAGS} ${CMAKE_C_FLAGS_${GZ_BUILD_TYPE_UPPER}} -std=c11 ${GZ_CORE_FLAGS}
       -I${GZ_TREE_DIR}/include -I${PROJECT_SOURCE_DIR}/core/gazpacho/include)
add_test(NAME tree_isolation
  COMMAND sh ${PROJECT_SOURCE_DIR}/tools/check-core-isolation.sh ${GZ_ISOLATION_MODE}
          $<TARGET_FILE:gazpacho_tree> --sources ${CMAKE_C_COMPILER} ${GZ_TREE_SCAN_FLAGS} ${GZ_TREE_SOURCES})

function(gz_tree_test name)
  add_executable(test_tree_${name} ${GZ_TREE_TESTS}/test_tree_${name}.c)
  target_link_libraries(test_tree_${name} PRIVATE gazpacho_tree_import)
  target_compile_options(test_tree_${name} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME tree_${name} COMMAND test_tree_${name} ${ARGN})
endfunction()

gz_tree_test(terms)
gz_tree_test(exit)
gz_tree_test(build ${PROJECT_SOURCE_DIR}/tests/reference/tree-from-terms-txids.txt)
gz_tree_test(checks)
# The switch (docs/design-2026-12/SOLO-SWITCHES.md 7, step 7): the member's checks and the host's proposal again, every
# case, against the test builds' own copy of this library, and with them the solo proposal a host of that copy makes and
# a member of it signs, at 4 and at 23 members, and each hostile change of one (test_tree_checks.c, solo_switch).
add_executable(test_tree_checks_solocopy ${GZ_TREE_TESTS}/test_tree_checks.c)
target_link_libraries(test_tree_checks_solocopy PRIVATE gazpacho_tree_import)
target_compile_options(test_tree_checks_solocopy PRIVATE ${GZ_NEW_CODE_WARNINGS})
gz_solo_copies(test_tree_checks_solocopy)
add_test(NAME tree_checks_solocopy COMMAND test_tree_checks_solocopy)
gz_tree_test(d2)
gz_tree_test(r1)   # spare rule 1, the minimum spare (terms.md 4.2a, B0-3)
# The solo tree (terms.md 4.2b; SOLO-TREE.md 6, solo-2): SOLO-X, SOLO-P, SOLO-RT,
# SOLO-F, the prefix check's cut, RS-5 and the byte profile.
gz_tree_test(solo)
# Experiment E1 (solo-leaf note), permanent since solo-2: an independent solo
# tree against the import in capacity mode, cut at its leaf pairs, and against
# the product builder and prefix check.
gz_tree_test(solo_e1)
# G43: the member's own cross-check of the end-date payouts: random terms against both builders, and the
# hostile cases, which alone are the hostile suite's HH-26 (docs/design-2026-12/THREAT-MODEL-2.md 5.2).
gz_tree_test(crosscheck)
add_test(NAME hostile_hh26_payout_cross_check COMMAND test_tree_crosscheck hostile)
set_tests_properties(hostile_hh26_payout_cross_check PROPERTIES LABELS hostile)
# The zero-balance gate (safety-rule.md 12). The test's name is required
# (tools/check-zero-balance-gate.py): channel work keeps it.
add_executable(test_tree_gate ${GZ_TREE_TESTS}/test_tree_gate.c)
target_link_libraries(test_tree_gate PRIVATE gazpacho_tree_import)
target_compile_options(test_tree_gate PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME tree_zero_balance_gate COMMAND test_tree_gate)
set_tests_properties(tree_zero_balance_gate PROPERTIES LABELS "zero_balance_gate")

# The randomized model test: tools/spec-vectors.py's own functions against the
# library, through a driver that uses the pure library only.
add_executable(tree_model_driver ${GZ_TREE_TESTS}/tree_model_driver.c)
target_link_libraries(tree_model_driver PRIVATE gazpacho_tree)
target_compile_options(tree_model_driver PRIVATE ${GZ_NEW_CODE_WARNINGS})
find_program(GZ_PYTHON3 python3)
if(GZ_PYTHON3)
  add_test(NAME tree_model
    COMMAND ${GZ_PYTHON3} -I ${GZ_TREE_TESTS}/model_check.py $<TARGET_FILE:tree_model_driver>
            ${PROJECT_SOURCE_DIR}/tools/spec-vectors.py 1500 1)
endif()

# The T1 tree with the test keys, signed, for a real Bitcoin Core node
# (tools/regtest-tree.py, spec/exit.md 6.8). Built always; not a CTest test,
# because it needs a regtest bitcoind.
add_executable(tree_regtest ${PROJECT_SOURCE_DIR}/tests/regtest/tree_regtest.c)
target_link_libraries(tree_regtest PRIVATE gazpacho_tree_import)
target_compile_options(tree_regtest PRIVATE ${GZ_NEW_CODE_WARNINGS})

# A large tree (128 to 512 members) with the test keys, signed, for the
# mass-exit run (tools/regtest-mass-exit.py; Slice 1.5 plan P8, test R6).
# Not a CTest test either: it needs a regtest bitcoind.
add_executable(tree_massexit ${PROJECT_SOURCE_DIR}/tests/regtest/tree_massexit.c)
target_link_libraries(tree_massexit PRIVATE gazpacho_tree_import)
target_compile_options(tree_massexit PRIVATE ${GZ_NEW_CODE_WARNINGS})

# Fuzz targets: the terms decoder (both records, with the canonical round
# trip as the property) and the transaction reader. Plain driver by default,
# libFuzzer with -DGZ_LIBFUZZER=ON (docs/notes/ci.md).
foreach(target tree_terms tree_tx)
  if(GZ_LIBFUZZER)
    add_executable(fuzz_${target} ${GZ_TREE_TESTS}/fuzz_${target}.c)
    target_link_options(fuzz_${target} PRIVATE -fsanitize=fuzzer)
  else()
    add_executable(fuzz_${target} ${GZ_TREE_TESTS}/fuzz_${target}.c ${PROJECT_SOURCE_DIR}/tests/net/fuzz_main.c)
    add_test(NAME fuzz_${target} COMMAND fuzz_${target} 200000)
  endif()
  target_link_libraries(fuzz_${target} PRIVATE gazpacho_tree)
  target_compile_options(fuzz_${target} PRIVATE ${GZ_NEW_CODE_WARNINGS})
endforeach()

# The three ways a member meets a tree (the rules, the import, the member's
# checks), on the same fuzzed terms (review B of the re-import, M2).
if(GZ_LIBFUZZER)
  add_executable(fuzz_tree_agree ${GZ_TREE_TESTS}/fuzz_tree_agree.c)
  target_link_options(fuzz_tree_agree PRIVATE -fsanitize=fuzzer)
else()
  add_executable(fuzz_tree_agree ${GZ_TREE_TESTS}/fuzz_tree_agree.c ${PROJECT_SOURCE_DIR}/tests/net/fuzz_main.c)
  add_test(NAME fuzz_tree_agree COMMAND fuzz_tree_agree 400)
endif()
target_link_libraries(fuzz_tree_agree PRIVATE gazpacho_tree_import)
target_compile_options(fuzz_tree_agree PRIVATE ${GZ_NEW_CODE_WARNINGS})

# Design 2's payouts on a real Bitcoin Core regtest node (GZ_BITCOIN_BIN: the
# folder holding bitcoind; skipped without it): the T1-4 D2 tree and every
# payout, built by the rules and the import, signed with the test keys; the
# distribution refused before E and accepted at E, tree, channel and spare
# payouts accepted and mined at DESIGN-2-BUILD.md 1.4's amounts.
add_executable(payout_regtest ${PROJECT_SOURCE_DIR}/tests/regtest/payout_regtest.c)
target_link_libraries(payout_regtest PRIVATE gazpacho_tree_import)
target_compile_options(payout_regtest PRIVATE ${GZ_NEW_CODE_WARNINGS})
if(GZ_PYTHON3)
  add_test(NAME tree_payout_regtest
    COMMAND ${GZ_PYTHON3} -I ${PROJECT_SOURCE_DIR}/tests/regtest/payout_regtest.py $<TARGET_FILE:payout_regtest>
            ${CMAKE_CURRENT_BINARY_DIR}/payout_regtest_work)
  set_tests_properties(tree_payout_regtest PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
endif()
