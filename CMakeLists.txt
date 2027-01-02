cmake_minimum_required(VERSION 3.14)
project(gazpacho_import VERSION 0.0.1 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
# Extensions stay ON (gnu11), exactly as in SuperScalar's own build: bip39.c uses strtok_r.
set(CMAKE_C_EXTENSIONS ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# No flag opens the solo tree's locks in what people install (D-switch8-1): refused here, and at the end of this file.
include(${CMAKE_CURRENT_SOURCE_DIR}/tools/solo-flag-refusal.cmake)
gz_solo_refuse_flags()

option(GZ_SANITIZE "Build everything (including secp256k1-zkp) with AddressSanitizer + UBSan" OFF)
if(GZ_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer -g)
  add_link_options(-fsanitize=address,undefined)
endif()

# Fuzz targets: the transport's fuzz_noise and fuzz_tlv, and the wallet's
# fuzz_tx_parse (wallet/tx/CMakeLists.txt). Every target is an executable named
# fuzz_<name> whose source defines LLVMFuzzerTestOneInput. With this option ON
# (clang only), a target links with -fsanitize=fuzzer and without the plain
# driver that runs it as a CTest test; CI's fuzz job then runs each fuzz_*
# for 60 seconds. See docs/notes/ci.md.
option(GZ_LIBFUZZER "Link fuzz_* targets against clang's libFuzzer instead of the plain driver" OFF)

# The tower's benchmarks (T-7 measurements, docs/design-2026-12/TOWER-MEASUREMENTS.md):
# OFF by default, so no CI job builds or runs them; nothing in them is a test or
# is linked into a product. tests/tower/bench/run.sh builds and runs them.
option(GZ_TOWER_BENCH "Build the tower's check and send benchmarks (never run by CTest)" OFF)

# --- secp256k1-zkp at the exact commit SuperScalar pins, same modules ---------
# Mirrors SuperScalar CMakeLists.txt lines 80-95. tools/update-import.sh checks this tag
# against the pinned SuperScalar commit's CMakeLists.txt.
include(FetchContent)
# Static secp256k1 (SuperScalar CMakeLists.txt line 76 does the same).
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(SECP256K1_ENABLE_MODULE_MUSIG      ON CACHE BOOL "" FORCE)
set(SECP256K1_ENABLE_MODULE_SCHNORRSIG ON CACHE BOOL "" FORCE)
set(SECP256K1_ENABLE_MODULE_EXTRAKEYS  ON CACHE BOOL "" FORCE)
set(SECP256K1_ENABLE_MODULE_RECOVERY   ON CACHE BOOL "" FORCE)
set(SECP256K1_BUILD_TESTS            OFF CACHE BOOL "" FORCE)
set(SECP256K1_BUILD_EXHAUSTIVE_TESTS OFF CACHE BOOL "" FORCE)
set(SECP256K1_BUILD_BENCHMARK        OFF CACHE BOOL "" FORCE)
set(SECP256K1_BUILD_EXAMPLES         OFF CACHE BOOL "" FORCE)
FetchContent_Declare(secp256k1-zkp
  GIT_REPOSITORY https://github.com/BlockstreamResearch/secp256k1-zkp.git
  GIT_TAG        6152622613fdf1c5af6f31f74c427c4e9ee120ce
)
FetchContent_MakeAvailable(secp256k1-zkp)

# The folder of pinned tarballs ports/storage/crypto reads (GZ_DEPS_DIR), from the
# environment when the option is not given: CI sets it once per job, so the trees a
# mutation tool configures use it too. Every tarball is checked against its SHA-256.
if(NOT GZ_DEPS_DIR AND NOT "$ENV{GZ_DEPS_DIR}" STREQUAL "")
  set(GZ_DEPS_DIR "$ENV{GZ_DEPS_DIR}" CACHE PATH "Optional folder holding the pinned dependency tarballs" FORCE)
endif()

find_package(OpenSSL REQUIRED)   # libcrypto only is used

# --- imported SuperScalar files (unchanged) + shims ---------------------------
set(SS ${CMAKE_CURRENT_SOURCE_DIR}/core/superscalar)
file(GLOB GZ_SS_SOURCES CONFIGURE_DEPENDS ${SS}/src/*.c)
file(GLOB GZ_SHIM_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/core/shim/*.c)

add_library(gazpacho_superscalar STATIC ${GZ_SS_SOURCES} ${GZ_SHIM_SOURCES})
target_include_directories(gazpacho_superscalar
  PUBLIC  ${SS}/include
  PRIVATE ${SS}/src ${CMAKE_CURRENT_SOURCE_DIR}/core/shim)
target_link_libraries(gazpacho_superscalar PUBLIC secp256k1 OpenSSL::Crypto)
target_compile_options(gazpacho_superscalar PRIVATE -Wall -Wextra)

# --- tests -------------------------------------------------------------------
enable_testing()
add_executable(test_reference_tree tests/test_reference_tree.c)
target_link_libraries(test_reference_tree PRIVATE gazpacho_superscalar)
target_compile_options(test_reference_tree PRIVATE -Wall -Wextra)
target_compile_definitions(test_reference_tree PRIVATE
  GZ_REFERENCE_FILE="${CMAKE_CURRENT_SOURCE_DIR}/tests/reference/superscalar-tree-txids.txt")
add_test(NAME reference_tree
  COMMAND test_reference_tree ${CMAKE_CURRENT_SOURCE_DIR}/tests/reference/superscalar-tree-txids.txt)

# Scale check of the planned tree shape. Built so it keeps compiling; run by hand
# (see docs/notes/tree-scale-check.md), not registered with CTest.
add_executable(tree_shapes tests/scale/tree_shapes.c)
target_link_libraries(tree_shapes PRIVATE gazpacho_superscalar)
target_compile_options(tree_shapes PRIVATE -Wall -Wextra -Werror)

# --- Gazpacho core: new code, portable C with no system calls -----------------
# -Werror applies to new code only; the imported files above keep their own flags.
set(GZ_NEW_CODE_WARNINGS -Wall -Wextra -Werror)
# A mutation run (tools/mutate-node.py) builds deliberate faults: a variable
# a fault leaves unused must not stop the build.
# The diagnostic trace's build default (spec/diagnostics.md 3.2, DG-O2).
# LAUNCH NOTE: ON during development, in every build type and on every
# network, so every run is fully traced. At launch this flips to OFF for
# mainnet release builds. Mainnet is never on by default whatever this says
# (gzp_diag_default_on; DG-T20). The diag_default_report test prints it.
option(GZ_DIAG_DEFAULT_ON "Diagnostic mode on by default (development; LAUNCH NOTE: off for mainnet release)" ON)
message(STATUS "GZ_DIAG_DEFAULT_ON=${GZ_DIAG_DEFAULT_ON}")
# DG-T6a (spec/diagnostics.md 10.2): the reference build, every trace hook
# compiled out (gazpacho-test-diagout), that the mode OFF is compared with.
option(GZ_DIAG_COMPILED_OUT_VARIANT "Also build gazpacho-test-diagout, the test program with the trace compiled out (DG-T6a)" ON)
option(GZ_MUTATION_BUILD "Warnings do not stop the build (mutation runs only)" OFF)
if(GZ_MUTATION_BUILD)
  list(APPEND GZ_NEW_CODE_WARNINGS -Wno-error)
endif()

# The core is strict C11 (no GNU extensions), freestanding, with no
# variable-length arrays and no floating point or vector registers.
# tools/check-core-isolation.sh checks the result.
# -fno-common: a global left to the linker is refused by the isolation check
# as well (tests/isolation/cases.c, case 36).
set(GZ_CORE_FLAGS -pedantic -Wvla -ffreestanding -fno-common)
# -mgeneral-regs-only (no floating-point or vector registers, so the isolation
# check need not reason about them) exists only on x86 and AArch64.
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|i[0-9]86|AMD64|aarch64|arm64")
  list(APPEND GZ_CORE_FLAGS -mgeneral-regs-only)
endif()
set(GZ_CORE_SOURCES
  ${CMAKE_CURRENT_SOURCE_DIR}/core/gazpacho/action.c
  ${CMAKE_CURRENT_SOURCE_DIR}/core/gazpacho/runner.c
  ${CMAKE_CURRENT_SOURCE_DIR}/core/gazpacho/envelope.c
  ${CMAKE_CURRENT_SOURCE_DIR}/core/gazpacho/explain.c
  ${CMAKE_CURRENT_SOURCE_DIR}/core/gazpacho/sparse.c
  ${CMAKE_CURRENT_SOURCE_DIR}/core/gazpacho/autospend.c)
add_library(gazpacho_core STATIC ${GZ_CORE_SOURCES})
set_target_properties(gazpacho_core PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core/gazpacho/include)
target_compile_options(gazpacho_core PRIVATE ${GZ_NEW_CODE_WARNINGS} ${GZ_CORE_FLAGS})

# --- The solo tree's switch, in test builds only (docs/design-2026-12/SOLO-SWITCHES.md 7, step 7; D-switch1-3 (b),
# the owner's answer of 2027-01-01). The libraries that hold the solo tree's locks are built twice:
#   gazpacho_tree, gazpacho_signer, gazpacho_funding                the ones every program people install links:
#                                                                   unchanged, each lock shut
#   gazpacho_tree_solo, gazpacho_signer_solo, gazpacho_funding_solo the test builds' own copies, the same sources
#                                                                   compiled with GZ_SOLO_TEST_BUILD
# A library that stands on one of the three names gazpacho_<it>_pick, which is the release library for every target
# but one marked with gz_solo_copies(): that one gets the copy, in what it compiles against and in what it links.
# So no target links both, and a target nobody marked gets the release library. Each copy holds a marker
# (gz_tree_solo_copy, gz_sg_solo_copy, gz_fund_solo_copy) which the code above it asks for, so a marked target that
# reached a release library would not link; the ctest solo_copies_linked reads every link line of the build for the
# other direction, and tests/program/release_build.py finds no marker in the release program.
# The macro comes with the copies' mark GZ_SOLO_COPY_NOT_A_RELEASE, both on one line of core/tree/CMakeLists.txt: the
# macro without the mark is a compile error (gazpacho/tree.h), and either in a flag stops the configure (D-switch8-1).
# What the macro may do in a public header: add functions and change constants of the three libraries, never a type.
# The libraries between (gazpacho_exit, gazpacho_lobby, gazpacho_close and others) are compiled once, without it, and
# linked beside the copies: a field that only the copies had would be read at another place there. A header that puts
# the macro inside a type, or a type inside its block, fails tests/exit/check_solo_unreachable.py.
foreach(it tree signer funding)
  add_library(gazpacho_${it}_pick INTERFACE)
  target_link_libraries(gazpacho_${it}_pick INTERFACE
                        $<IF:$<BOOL:$<TARGET_PROPERTY:GZ_SOLO_COPIES>>,gazpacho_${it}_solo,gazpacho_${it}>)
endforeach()
function(gz_solo_copies)
  set_target_properties(${ARGN} PROPERTIES GZ_SOLO_COPIES ON)
endfunction()

# --- The composite node (core/node): the node behind gz_node_start and
# gz_node_handle, with its engines. Two builds: gazpacho_node (release, the
# node part alone until P4.2) and gazpacho_node_test (GZ_TEST_KINDS: the test
# engine and the slot stand-in). docs/notes/composite-node.md.
add_subdirectory(core/node)

# --- Simulator: deterministic harness around the core. Never linked into it. ---
add_library(gazpacho_sim STATIC sim/rng.c sim/sim.c)
target_include_directories(gazpacho_sim PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/sim)
target_link_libraries(gazpacho_sim PUBLIC gazpacho_node_test)
target_compile_options(gazpacho_sim PRIVATE ${GZ_NEW_CODE_WARNINGS})

# Found here, before the first test that needs it: a test registered under if(GZ_PYTHON3) further up than the first
# find_program was missing on a first configure and there on the second (rev449b M-1; ci_first_configure checks it).
find_program(GZ_PYTHON3 python3)
function(gz_add_test name source library)
  add_executable(test_${name} ${source})
  target_link_libraries(test_${name} PRIVATE ${library})
  target_compile_options(test_${name} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME ${name} COMMAND test_${name} ${ARGN})
endfunction()

gz_add_test(action    tests/core/test_action.c    gazpacho_core)
gz_add_test(runner    tests/core/test_runner.c    gazpacho_core)
# DG-2 (docs/notes/diag-explain.md): the side list, the helpers, the invariants.
gz_add_test(explain   tests/core/test_explain.c   gazpacho_core)
gz_add_test(feecap    tests/core/test_feecap.c    gazpacho_core)   # B0-10, row 239
gz_add_test(pset      tests/core/test_pset.c      gazpacho_core)   # SIGNING-64.md 7.1, E-SETS
# spec/safety-rule.md 3b (owner ruling 9): the register of automatic pre-signed spends; ax_register checks it
# against the spec's table and the pre-signing map's automatic set (tools/check-ax-register.py, with its self-test;
# registered after find_package(Python3) below)
gz_add_test(autospend tests/core/test_autospend.c gazpacho_core)
# Sparse snapshots (spec/journal.md 9.5, JOURNAL-STEP1 T1.1 and T1.6's codec part): the codec's round trips, every
# malformed input refused corrupt, another struct's refused version; with the two saved structs and their layout tags.
gz_add_test(sparse    tests/core/test_sparse.c    gazpacho_core)
target_link_libraries(test_sparse PRIVATE gazpacho_payment gazpacho_channel)
# The composite node (core/node), P4.1: the frame, routing, timers, brackets,
# sizing, poisoning, and a hostile peer that never causes a node error. The
# tests see the composite's internals (core/node/internal.h), so they are
# built with the test library's GZ_TEST_KINDS.
foreach(name node node_route node_conns node_timers node_handoff node_sizing node_hostile node_lobby node_exit_host)
  gz_add_test(${name} tests/node/test_${name}.c gazpacho_node_test)
  target_include_directories(test_${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core/node)
  target_compile_definitions(test_${name} PRIVATE GZ_TEST_KINDS)
endforeach()
# J-1 (spec/journal.md 9.2a): the node's release_ladder record, written and read (vector J7, every malformed
# record refused).
gz_add_test(node_j1 tests/node/test_node_j1.c gazpacho_node_test)
target_include_directories(test_node_j1 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core/node)
target_compile_definitions(test_node_j1 PRIVATE GZ_TEST_KINDS)
target_link_libraries(test_node_j1 PRIVATE secp256k1)
target_include_directories(test_node_j1 PRIVATE ${secp256k1-zkp_SOURCE_DIR}/include)
# spec/safety-rule.md 3b, AX-R4 (audit M-388-1): the same test with the register compiled without AX-2, the claim
# ladder (GZ_AX_TEST_DROP, a test build only): the replay of a release_ladder answers version_mismatch first, in
# the start's read-only pass and at the load. The register's object comes before the libraries.
add_executable(test_node_j1_ax_drop2 tests/node/test_node_j1.c core/gazpacho/autospend.c)
target_link_libraries(test_node_j1_ax_drop2 PRIVATE gazpacho_node_test secp256k1)
target_include_directories(test_node_j1_ax_drop2 PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core/node
                           ${secp256k1-zkp_SOURCE_DIR}/include)
target_compile_options(test_node_j1_ax_drop2 PRIVATE ${GZ_NEW_CODE_WARNINGS})
target_compile_definitions(test_node_j1_ax_drop2 PRIVATE GZ_TEST_KINDS GZ_AX_TEST_DROP=2)
add_test(NAME ax_drop_node_j1_2 COMMAND test_node_j1_ax_drop2)
# The exit engines in the composite (P4, core half): a T1 tree built with the
# test keys, so the import's crypto provider too.
gz_add_test(node_exit tests/node/test_node_exit.c gazpacho_node_test)
target_link_libraries(test_node_exit PRIVATE gazpacho_tree_import)
target_include_directories(test_node_exit PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core/node)
target_compile_definitions(test_node_exit PRIVATE GZ_TEST_KINDS)
target_link_libraries(test_node_exit PRIVATE secp256k1)
# HH-48 (docs/design-2026-12/SOLO-SWITCHES.md rows 13 and 14): no funding is signed without a saved plan to get the host's
# money back, over a whole host node and a solo tree's real round.
gz_add_test(node_planfirst tests/node/test_node_planfirst.c gazpacho_node_test)
target_include_directories(test_node_planfirst PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core/node ${secp256k1-zkp_SOURCE_DIR}/include)
target_compile_definitions(test_node_planfirst PRIVATE GZ_TEST_KINDS)
target_link_libraries(test_node_planfirst PRIVATE secp256k1 gazpacho_tree_import)
# The same round over the library a release links: refused, always, and every other form as before.
gz_add_test(node_planfirst_release tests/node/test_node_planfirst.c gazpacho_node)
target_include_directories(test_node_planfirst_release PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core/node ${secp256k1-zkp_SOURCE_DIR}/include)
target_link_libraries(test_node_planfirst_release PRIVATE secp256k1 gazpacho_tree_import)
set_tests_properties(node_planfirst node_planfirst_release PROPERTIES LABELS hostile)
# The release node: no test engine, and kind 32767 is just an unknown kind.
gz_add_test(node_release tests/node/test_node_release.c gazpacho_node)
# The lobby in the composite (P4.2): whole nodes, a host and its members with
# real lobbies in their slots and the signing stand-in, wired in one process,
# with real signatures (secp256k1 through the crypto port).
target_link_libraries(test_node_lobby PRIVATE secp256k1 gazpacho_tree_import)   # the zero-balance gate's real trees
target_include_directories(test_node_lobby PRIVATE ${secp256k1-zkp_SOURCE_DIR}/include)
# The program's view (program/view.c) beside the node: what node 1's own notices make of GET /status's attention
# list, through the program's real path (re-reviews of #137, round 5).
target_sources(test_node_lobby PRIVATE program/view.c)
# HH-27: a member is asked for a second tree on a funding output that ended funded, not live (safety-rule.md C7).
add_test(NAME hostile_reuse_outpoint COMMAND test_node_lobby reuse_outpoint)
set_tests_properties(hostile_reuse_outpoint PROPERTIES LABELS hostile)
target_link_libraries(test_node_lobby PRIVATE gazpacho_api)   # gz_attention_tier: the list's order by tier (round 6)
target_include_directories(test_node_lobby PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/ports/api/include)
target_include_directories(test_node_release PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core/node)
# HH-32 (terms.md 9 "The join rule") on whole nodes: refused at the join, and again on the rate asked to sign.
add_test(NAME hostile_hh32_join_rate COMMAND test_node_lobby join-rate)
set_tests_properties(hostile_hh32_join_rate PROPERTIES LABELS "hostile")
# HH-38 (terms.md 9 "The claim delay") on whole nodes: refused at the join, and again before anything is signed.
add_test(NAME hostile_hh38_claim_delay COMMAND test_node_lobby claim-delay)
set_tests_properties(hostile_hh38_claim_delay PROPERTIES LABELS "hostile")
# The host's role of the exit table in the composite (P5 steps 4 to 6): real BIP 340 signatures on the round's tree.
target_link_libraries(test_node_exit_host PRIVATE secp256k1 gazpacho_tree)
target_include_directories(test_node_exit_host PRIVATE ${secp256k1-zkp_SOURCE_DIR}/include)
# The host's design-2 recovery run by the composite (recslot.c; docs/design-2026-12/HOST-RECOVERY.md part 2), over the
# engine test's own model world; its random worlds are the hostile suite's HH-40.
gz_add_test(node_hostrec tests/node/test_node_hostrec.c gazpacho_node_test)
target_compile_definitions(test_node_hostrec PRIVATE GZ_TEST_KINDS)
target_link_libraries(test_node_hostrec PRIVATE secp256k1 gazpacho_tree_import)
target_include_directories(test_node_hostrec PRIVATE ${secp256k1-zkp_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR}/core/node)
add_test(NAME hostile_hh40_host_recovery_program COMMAND test_node_hostrec hostile)
# rev449a L-2: the same source at the recovery's limits, two factories of eight members (the product's tree for eight:
# five transactions) acting in one block; run once.
gz_add_test(node_hostrec_wide tests/node/test_node_hostrec.c gazpacho_node_test)
target_compile_definitions(test_node_hostrec_wide PRIVATE GZ_TEST_KINDS NM=8u NN=5u)
target_link_libraries(test_node_hostrec_wide PRIVATE secp256k1 gazpacho_tree_import)
target_include_directories(test_node_hostrec_wide PRIVATE ${secp256k1-zkp_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR}/core/node)
set_tests_properties(hostile_hh40_host_recovery_program PROPERTIES LABELS hostile)
# The same on a real regtest node (GZ_BITCOIN_BIN; skipped without it): every round a start of the host's whole node from
# its journal, the life of core/exit's exit_hostrec_regtest, every satoshi read from the blocks.
add_executable(hostrec_node_regtest tests/regtest/hostrec_node_regtest.c program/runclock.c)   # the program's own run clock
target_compile_definitions(hostrec_node_regtest PRIVATE GZ_TEST_KINDS GZP_TEST_BUILD=1)
target_include_directories(hostrec_node_regtest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core/node)
target_compile_options(hostrec_node_regtest PRIVATE ${GZ_NEW_CODE_WARNINGS})
target_link_libraries(hostrec_node_regtest PRIVATE gazpacho_node_test gazpacho_channel gazpacho_tree_import
                      gazpacho_signer_exit_test_keys)
if(GZ_PYTHON3)
  add_test(NAME node_hostrec_regtest
    COMMAND ${GZ_PYTHON3} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/regtest/hostrec_regtest.py $<TARGET_FILE:hostrec_node_regtest>
            ${CMAKE_CURRENT_BINARY_DIR}/hostrec_node_regtest_work --node)
  # A run of blocks mined in seconds under the host's own rules for a tip: the program's clock moved with them, or not.
  add_test(NAME node_run_clock_regtest
    COMMAND ${GZ_PYTHON3} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/regtest/hostrec_regtest.py $<TARGET_FILE:hostrec_node_regtest>
            ${CMAKE_CURRENT_BINARY_DIR}/run_clock_regtest_work --node --clock)
  set_tests_properties(node_hostrec_regtest node_run_clock_regtest PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
endif()
# The cooperative close in the composite (closeslot.c; spec/close.md, S14's node half): a host and two
# members, whole nodes with their signing engines, real keys and real MuSig2, messages carried by the test.
gz_add_test(node_close tests/node/test_node_close.c gazpacho_node_test)
target_compile_definitions(test_node_close PRIVATE GZ_TEST_KINDS)
target_link_libraries(test_node_close PRIVATE secp256k1)
target_include_directories(test_node_close PRIVATE ${secp256k1-zkp_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR}/core/node)
# Slice 3, piece S3-4 (docs/SLICE-3-PLAN.md 7.2, 7.3): the member's close request and watch duty as the node asks
# the two cores (core/node/leave.c); and the host's hostile moves through the same wiring (HH-19, HH-20).
gz_add_test(node_leave tests/node/test_node_leave.c gazpacho_node_test)
target_include_directories(test_node_leave PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core/node)
add_test(NAME hostile_leave COMMAND test_node_leave hostile)
set_tests_properties(hostile_leave PROPERTIES LABELS hostile)
# HH-29 (SL2-B9 B9c): a channel's terms against its factory's, alone (node_lobby runs it with everything else)
add_test(NAME hostile_channel_terms COMMAND test_node_lobby terms)
set_tests_properties(hostile_channel_terms PROPERTIES LABELS hostile)
# HH-33 (SL2-B9 B9b): the first channel's opening inside its creation round, both roles attacked, alone
add_test(NAME hostile_channel_opening COMMAND test_node_lobby opening)
set_tests_properties(hostile_channel_opening PROPERTIES LABELS hostile)
# HH-33, its second part: channel_ready once the factory is Live, both roles attacked and killed, alone
add_test(NAME hostile_channel_ready COMMAND test_node_lobby ready)
set_tests_properties(hostile_channel_ready PROPERTIES LABELS hostile)
# HH-42 (P4; safety-rule.md 3a): the zero-balance gate on a held solo round: an item of the path withheld or damaged,
# a signature of another attempt, member, lobby or amount, alone (node_lobby runs it with everything else; the deeper
# trees are tree_zero_balance_gate's)
add_test(NAME hostile_solo_gate COMMAND test_node_lobby solo-gate)
set_tests_properties(hostile_solo_gate PROPERTIES LABELS hostile)
# Whose exit starts at the end date, of several completed attempts of one lobby (docs/notes/d2-open.md 6.5): every line of
# the rule's table and 400 random runs of a member over a late, silent, wrong or reorganised chain view.
add_test(NAME node_exit_choice COMMAND test_node_lobby exit-choice)
# The solo tree's channel in the node (channel.md CN-1a; tests/node/chan_solo.h): the same whole nodes on one real
# solo tree, each member's channel on its own output of its last tree transaction. hostile_solo_channel (HH-44) runs over the
# test library with the solo rebuild switched on (gazpacho_node_test_solo); node_solo_locked over the library every
# program links, where a solo-tree factory gives a channel no terms (the order rule, SOLO-TREE.md 6).
add_executable(test_node_solo tests/node/test_node_lobby.c tests/node/test_node_planfirst.c program/view.c)
target_link_libraries(test_node_solo PRIVATE gazpacho_node_test_solo secp256k1 gazpacho_tree_import gazpacho_api)
target_include_directories(test_node_solo PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core/node ${secp256k1-zkp_SOURCE_DIR}/include
                           ${CMAKE_CURRENT_SOURCE_DIR}/ports/api/include)
target_compile_options(test_node_solo PRIVATE ${GZ_NEW_CODE_WARNINGS})
target_compile_definitions(test_node_solo PRIVATE GZ_TEST_KINDS GZ_CT_SOLO=1)
gz_solo_copies(test_node_solo)
target_compile_definitions(test_node_solo PRIVATE PLAN_AND_WALK)
add_test(NAME hostile_solo_channel COMMAND test_node_solo solo)
set_tests_properties(hostile_solo_channel PROPERTIES LABELS hostile)
# Payments on, opened by the zero-balance gate alone (docs/notes/d2-open.md 10; tests/node/chan_pay_on.h; HH-47): the same
# library, two members' channels of one transaction, killed at every record of a payment.
# In two halves, each well under the longest test's time in memcheck.
add_test(NAME hostile_payments_on COMMAND test_node_solo pay-on 1)
add_test(NAME hostile_payments_on_lost COMMAND test_node_solo pay-on 2)
set_tests_properties(hostile_payments_on hostile_payments_on_lost PROPERTIES LABELS hostile)
# The host's plan and the member's end-date walk, each asked once and in this order, on the two sides of one round
# (tests/node/test_node_planfirst.c, built into the program that loads a solo tree).
add_test(NAME node_plan_and_walk COMMAND test_node_solo plan-and-walk)
add_test(NAME node_solo_locked COMMAND test_node_lobby solo)
# The zero-balance gate's last question (safety-rule.md 3a; tests/node/solo_gate.h sgn_walk): a credit only while the exit
# engine holds the plan and the payouts of this funding. The same cases as hostile_solo_gate, over the library that can
# make such a plan; over the one every program links, hostile_solo_gate finds no credit at all.
# The one test of the gate that sees a credit given, so the hostile list requires it (HH-42; REQUIRED in
# tools/check-hostile-cases.py): a gate that refused everybody would pass every other.
add_test(NAME node_solo_gate_walk COMMAND test_node_solo solo-gate)
set_tests_properties(node_solo_gate_walk PROPERTIES LABELS hostile)
# Its member's end date in the whole node (exit.md 6.4a; tests/node/solo_walk.h): paid once at E over kills, a lying
# source, a reorganisation, a full journal, a locked wallet and a second attempt; and that the library every program
# links holds no payouts and no plan for a solo tree.
add_test(NAME hostile_solo_node COMMAND test_node_solo solo-walk)
set_tests_properties(hostile_solo_node PROPERTIES LABELS hostile)
add_test(NAME node_solo_walk_locked COMMAND test_node_lobby solo-walk)
# The builder version at a start (HH-50; spec/journal.md 9.4; tests/node/verstart.h): a factory whose tree_profile does not
# fit its proposal, or that newer software made, is kept to its exit, that one alone. Over the library every program
# links (versions to 2), and over the one that loads a solo tree (to 3).
add_test(NAME hostile_version_start COMMAND test_node_lobby verstart)
add_test(NAME hostile_version_start_solo COMMAND test_node_solo verstart)
set_tests_properties(hostile_version_start hostile_version_start_solo PROPERTIES LABELS hostile)
# The switch at the member's node (SOLO-SWITCHES.md 7, step 7: row 4; THREAT-MODEL-2 HH-49): in the test builds' node a
# new design-2 proposal is the solo tree or it is refused by name before the rules; over the library every program
# people install links that line is never said.
add_test(NAME hostile_solo_switch COMMAND test_node_solo solo-switch)
set_tests_properties(hostile_solo_switch PROPERTIES LABELS hostile)
add_test(NAME node_solo_switch_locked COMMAND test_node_lobby solo-switch)
# Hostile peer events in a fuzz target: never an error from the node.
if(GZ_LIBFUZZER)
  add_executable(fuzz_node tests/node/fuzz_node.c)
  target_link_options(fuzz_node PRIVATE -fsanitize=fuzzer)
else()
  add_executable(fuzz_node tests/node/fuzz_node.c tests/net/fuzz_main.c)
  add_test(NAME node_fuzz COMMAND fuzz_node 20000)
endif()
target_link_libraries(fuzz_node PRIVATE gazpacho_node_test)
target_include_directories(fuzz_node PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core/node)
target_compile_definitions(fuzz_node PRIVATE GZ_TEST_KINDS)
target_compile_options(fuzz_node PRIVATE ${GZ_NEW_CODE_WARNINGS})

# The registry's release (UNWATCH, step P4.5).
add_executable(test_watch_release tests/node/test_watch_release.c)
target_link_libraries(test_watch_release PRIVATE gazpacho_node_test)
target_include_directories(test_watch_release PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core/node)
target_compile_definitions(test_watch_release PRIVATE GZ_TEST_KINDS)
target_compile_options(test_watch_release PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME node_watch_release COMMAND test_watch_release)
# The local-API engine's records and the slots' in a journal (P6a): a start is OK or CORRUPT.
if(GZ_LIBFUZZER)
  add_executable(fuzz_api tests/node/fuzz_api.c)
  target_link_options(fuzz_api PRIVATE -fsanitize=fuzzer)
else()
  add_executable(fuzz_api tests/node/fuzz_api.c tests/net/fuzz_main.c)
  add_test(NAME node_api_fuzz COMMAND fuzz_api 20000)
endif()
target_link_libraries(fuzz_api PRIVATE gazpacho_node_test)
target_include_directories(fuzz_api PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core/node)
target_compile_definitions(fuzz_api PRIVATE GZ_TEST_KINDS)
target_compile_options(fuzz_api PRIVATE ${GZ_NEW_CODE_WARNINGS})
gz_add_test(rng       tests/sim/test_rng.c        gazpacho_sim)
gz_add_test(sim       tests/sim/test_sim.c        gazpacho_sim)
# One fixed seed must give the trace digest written in the test: compares
# separate processes and both build configurations, not only two simulators
# in one process.
gz_add_test(sim_known_trace tests/sim/test_sim_known.c gazpacho_sim)
# 1,000 seeds with every fault at a moderate rate, then the extreme profiles
# (see tests/sim/test_sim_seeds.c): 100 seeds of 300 steps each. Profile 6
# (64 nodes, a crash in three steps of ten) runs 100 seeds in a plain build
# and 25 under the sanitizers (and under valgrind: ci.yml): since the
# composite, every crash is followed by 63 hellos and their answers.
gz_add_test(sim_seeds tests/sim/test_sim_seeds.c  gazpacho_sim 1000 400 1 0)
foreach(profile RANGE 1 10)
  set(profile_seeds 100)
  if(profile EQUAL 6 AND (GZ_SANITIZE OR CMAKE_C_FLAGS MATCHES "-fsanitize="))
    set(profile_seeds 25)
  endif()
  add_test(NAME sim_profile_${profile} COMMAND test_sim_seeds ${profile_seeds} 300 1 ${profile})
endforeach()

# What the compiled core can reach and remember, and proof that the check
# refuses an object that breaks each rule.
if(GZ_SANITIZE OR CMAKE_C_FLAGS MATCHES "-fsanitize=")
  set(GZ_ISOLATION_MODE --sanitized)    # the checkers add writable sections of their own
endif()
# The source scan preprocesses with the build's own flags (and, in the script,
# again as release, debug and sanitizer builds).
string(TOUPPER "${CMAKE_BUILD_TYPE}" GZ_BUILD_TYPE_UPPER)
string(JOIN " " GZ_CORE_SCAN_FLAGS ${CMAKE_C_FLAGS} ${CMAKE_C_FLAGS_${GZ_BUILD_TYPE_UPPER}} -std=c11 ${GZ_CORE_FLAGS}
       -I${CMAKE_CURRENT_SOURCE_DIR}/core/gazpacho/include)
add_test(NAME core_isolation
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-core-isolation.sh ${GZ_ISOLATION_MODE}
          $<TARGET_FILE:gazpacho_core> --sources ${CMAKE_C_COMPILER} ${GZ_CORE_SCAN_FLAGS} ${GZ_CORE_SOURCES})
# core/node, release and test builds, each checked with the core in one
# archive (its calls into the core are calls inside the library).
string(JOIN " " GZ_NODE_SCAN_FLAGS ${GZ_CORE_SCAN_FLAGS} -I${CMAKE_CURRENT_SOURCE_DIR}/core/node/include
       -I${CMAKE_CURRENT_SOURCE_DIR}/core/node -I${CMAKE_CURRENT_SOURCE_DIR}/core/lobby/include
       -I${CMAKE_CURRENT_SOURCE_DIR}/core/tree/include -I${CMAKE_CURRENT_SOURCE_DIR}/core/signing/include
       -I${CMAKE_CURRENT_SOURCE_DIR}/core/funding/include -I${CMAKE_CURRENT_SOURCE_DIR}/core/channel/include
       -I${CMAKE_CURRENT_SOURCE_DIR}/core/payment/include -I${CMAKE_CURRENT_SOURCE_DIR}/core/onion/include
       -I${CMAKE_CURRENT_SOURCE_DIR}/core/exit/include -I${CMAKE_CURRENT_SOURCE_DIR}/core/close/include
       -I${CMAKE_CURRENT_SOURCE_DIR}/core/lock/include
       -I${secp256k1-zkp_SOURCE_DIR}/include)
# With the signing engine (P4.3) the node calls into secp256k1-zkp: the
# signing engine's exact list of calls, the channel library's public-key
# arithmetic (no secret key: SL2-E1a), and nothing else.
add_test(NAME node_isolation
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-core-isolation.sh ${GZ_ISOLATION_MODE}
          --allow ${CMAKE_CURRENT_SOURCE_DIR}/tools/signing-allowed-calls.txt
          --allow ${CMAKE_CURRENT_SOURCE_DIR}/tools/channel-allowed-calls.txt
          --allow ${CMAKE_CURRENT_SOURCE_DIR}/tools/onion-allowed-calls.txt
          --allow ${CMAKE_CURRENT_SOURCE_DIR}/tools/payment-allowed-calls.txt
          $<TARGET_FILE:gazpacho_node_isolation_release> --sources ${CMAKE_C_COMPILER} ${GZ_NODE_SCAN_FLAGS}
          ${GZ_NODE_SOURCES})
add_test(NAME node_test_isolation
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-core-isolation.sh ${GZ_ISOLATION_MODE}
          --allow ${CMAKE_CURRENT_SOURCE_DIR}/tools/signing-allowed-calls.txt
          --allow ${CMAKE_CURRENT_SOURCE_DIR}/tools/channel-allowed-calls.txt
          --allow ${CMAKE_CURRENT_SOURCE_DIR}/tools/onion-allowed-calls.txt
          --allow ${CMAKE_CURRENT_SOURCE_DIR}/tools/payment-allowed-calls.txt
          $<TARGET_FILE:gazpacho_node_isolation_test> --sources ${CMAKE_C_COMPILER}
          "${GZ_NODE_SCAN_FLAGS} -DGZ_TEST_KINDS" ${GZ_NODE_SOURCES})
add_library(isolation_sneaky OBJECT tests/isolation/sneaky.c)
string(JOIN " " GZ_CORE_FLAGS_TEXT -std=c11 ${GZ_NEW_CODE_WARNINGS} ${GZ_CORE_FLAGS})
add_test(NAME core_isolation_refuses_sneaky_object
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/isolation/check-sneaky.sh
          ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-core-isolation.sh
          $<TARGET_OBJECTS:isolation_sneaky>
          ${CMAKE_C_COMPILER}
          ${CMAKE_CURRENT_SOURCE_DIR}/tests/isolation
          ${CMAKE_CURRENT_BINARY_DIR}
          ${GZ_CORE_FLAGS_TEXT})

# --- Signing round engine (core/signing): portable C11 like the core, sans-I/O,
# calling only secp256k1-zkp (an exact allow-list) and the core's action list.
set(GZ_SIGNING_SOURCES
  ${CMAKE_CURRENT_SOURCE_DIR}/core/signing/signing.c
  ${CMAKE_CURRENT_SOURCE_DIR}/core/signing/sign_tx.c
  ${CMAKE_CURRENT_SOURCE_DIR}/core/signing/round_msg.c)
add_library(gazpacho_signing STATIC ${GZ_SIGNING_SOURCES})
set_target_properties(gazpacho_signing PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_signing PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core/signing/include
  ${CMAKE_CURRENT_SOURCE_DIR}/core/tree/include)
target_link_libraries(gazpacho_signing PUBLIC gazpacho_core secp256k1)
target_compile_options(gazpacho_signing PRIVATE ${GZ_NEW_CODE_WARNINGS} ${GZ_CORE_FLAGS})

add_executable(test_signing tests/signing/test_signing.c)
target_link_libraries(test_signing PRIVATE gazpacho_signing gazpacho_sim gazpacho_superscalar gazpacho_tree gazpacho_tree_import gazpacho_exit)
target_compile_options(test_signing PRIVATE ${GZ_NEW_CODE_WARNINGS})
# One CTest test per section, so they run in parallel and each stays inside
# CI's per-test limit; the two longest ("model" and "errors") as their two
# halves (model-1 and model-2, errors-1 and errors-2: tests/signing/test_signing.c
# runs the whole section for its own name, a half for these). In one piece,
# signing_route_errors took 483 s and signing_route_model 390 s of their 600
# in the gcc ASan+UBSan build (tools/ctest-weights-gcc-on.json), and
# signing_port_errors 756 s of 900 under MemorySanitizer
# (tools/msan-weights.json). The test name is the section's with "_" for "-"
# (signing_errors_1). tests/tools/test_signing_sections.py checks this list
# against the program's sections.
# errors-2 is test_many_rounds alone: 1,000 rounds in one harness, one after
# another (the identifiers it must keep refusing grow with every round), so
# it cannot be split; it is nearly all of "errors" (128 of 133 s natively,
# 2026-12-25). Its own limit, GZ_SIGNING_ERRORS_2_TIMEOUT, is set per build
# from its measured time (the largest of errors-2 and errors-2 explained in
# tools/ctest-weights-*.json and tools/msan-weights.json): 113 s gcc plain,
# 108 s clang plain, 461 s gcc ASan+UBSan, 203 s clang ASan+UBSan, 751 s
# MemorySanitizer. 1,500 s under MemorySanitizer only (751 s is 83 % of 900,
# 50 % of 1,500); 900 s in every other build (ASan+UBSan 51 %, plain 13 %;
# the Debug build is not measured, so not below 900), so a hang there is
# stopped in 15 minutes, not 25. errors-1 keeps the jobs' 600 s.
set(GZ_SIGNING_SECTIONS blocks decoders golden model-1 model-2 faults honest t1 crashes restores errors-1 errors-2 g1 g2)
if(CMAKE_C_FLAGS MATCHES "-fsanitize=memory")
  set(GZ_SIGNING_ERRORS_2_TIMEOUT 1500)
else()
  set(GZ_SIGNING_ERRORS_2_TIMEOUT 900)
endif()
foreach(section ${GZ_SIGNING_SECTIONS})
  string(REPLACE "-" "_" tname "${section}")
  add_test(NAME signing_${tname} COMMAND test_signing ${section})
endforeach()
set_tests_properties(signing_errors_2 PROPERTIES TIMEOUT ${GZ_SIGNING_ERRORS_2_TIMEOUT})
# DG-2 (docs/notes/diag-explain.md 6.4, DG-T24 for the signing engine): the
# same sections with explanations on. The golden digests and every assertion
# must hold unchanged, and every step keeps the invariants of 6.3.
foreach(section golden model-1 model-2 faults honest t1 crashes restores errors-1 errors-2 g1 g2)
  string(REPLACE "-" "_" tname "${section}")
  add_test(NAME signing_${tname}_explained COMMAND test_signing ${section})
  set_tests_properties(signing_${tname}_explained PROPERTIES ENVIRONMENT "GZ_TEST_EXPLAIN=1")
endforeach()
set_tests_properties(signing_errors_2_explained PROPERTIES TIMEOUT ${GZ_SIGNING_ERRORS_2_TIMEOUT})
# The same engine tests on the engine's signer port (S1-A A1a part 2): every nonce and signature behind the
# port, made by the signer's stand-in (gazpacho_signer_sign_standin), with no key hook at all.
add_executable(test_signing_port tests/signing/test_signing.c)
target_compile_definitions(test_signing_port PRIVATE W_SIGNER_PORT)
target_link_libraries(test_signing_port PRIVATE gazpacho_signer_sign_standin gazpacho_signing gazpacho_sim gazpacho_superscalar gazpacho_tree gazpacho_tree_import gazpacho_exit)
target_compile_options(test_signing_port PRIVATE ${GZ_NEW_CODE_WARNINGS})
foreach(section ${GZ_SIGNING_SECTIONS} port)
  string(REPLACE "-" "_" tname "${section}")
  add_test(NAME signing_port_${tname} COMMAND test_signing_port ${section})
endforeach()
set_tests_properties(signing_port_errors_2 PROPERTIES TIMEOUT ${GZ_SIGNING_ERRORS_2_TIMEOUT})
# Routing by purpose (close_on_keys, INTERIM until A1b, D-s1a1b-13; rebuilt_ack_on_keys, INTERIM until A4,
# D-s1a1b-19): the port and the key hook both set, as the node sets them; every creation round signs through the
# port, but for the ack of a round rebuilt after its partials, which goes to the key hook. Every section, as the
# port's build; the golden scenarios pinned apart.
add_executable(test_signing_route tests/signing/test_signing.c)
target_compile_definitions(test_signing_route PRIVATE W_SIGNER_PORT W_ROUTE)
target_link_libraries(test_signing_route PRIVATE gazpacho_signer_sign_standin gazpacho_signing gazpacho_sim gazpacho_superscalar gazpacho_tree gazpacho_tree_import gazpacho_exit)
target_compile_options(test_signing_route PRIVATE ${GZ_NEW_CODE_WARNINGS})
foreach(section ${GZ_SIGNING_SECTIONS} port)
  string(REPLACE "-" "_" tname "${section}")
  add_test(NAME signing_route_${tname} COMMAND test_signing_route ${section})
endforeach()
set_tests_properties(signing_route_errors_2 PROPERTIES TIMEOUT ${GZ_SIGNING_ERRORS_2_TIMEOUT})
gz_add_test(round_msg tests/signing/test_round_msg.c gazpacho_signing)
# The engine at 65 participants (Slice 2b piece 2: SIGNING-64.md 8.1, E-64's participants, E-65): 65 engines
# of about 12 MB each in one process, so not under valgrind with test_signing's sections.
add_executable(test_signing_wide tests/signing/test_signing_wide.c)
target_link_libraries(test_signing_wide PRIVATE gazpacho_signing gazpacho_sim gazpacho_superscalar gazpacho_tree gazpacho_tree_import gazpacho_exit)
target_compile_options(test_signing_wide PRIVATE ${GZ_NEW_CODE_WARNINGS} -Wno-unused-function)
add_test(NAME signing_wide COMMAND test_signing_wide participants)
# The items section ("items": E-64 at 498 and 510 items, E-SLOTS, a round of exactly I items) as one entry
# per case: in one piece it took 46 minutes under valgrind, longer than any other test. The cases are read
# from the test's own list (ITEMS_CASES), so every case gets an entry; the program fails if one of its items
# sections is missing from that list, or if its argument runs no section.
file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/tests/signing/test_signing_wide.c gz_wide_cases_line REGEX "ITEMS_CASES\\[\\] = ")
string(REGEX MATCHALL "\"items-[a-z0-9-]+\"" gz_wide_cases "${gz_wide_cases_line}")
list(LENGTH gz_wide_cases gz_wide_n)
if(gz_wide_n LESS 2)
  message(FATAL_ERROR "tests/signing/test_signing_wide.c: ITEMS_CASES not found (${gz_wide_n} cases)")
endif()
foreach(c ${gz_wide_cases})
  string(REPLACE "\"" "" arg "${c}")
  string(REPLACE "-" "_" name "${arg}")
  add_test(NAME signing_wide_${name} COMMAND test_signing_wide ${arg})
endforeach()
# fuzz_signing drives whole engines from generated journals and messages with
# its own main; it is not a libFuzzer target (tools/run-fuzz.sh runs every
# fuzz_* there is), so it is built only with the plain drivers.
if(NOT GZ_LIBFUZZER)
  add_executable(fuzz_signing tests/signing/fuzz_signing.c)
  target_link_libraries(fuzz_signing PRIVATE gazpacho_signing gazpacho_sim gazpacho_superscalar gazpacho_tree)
  target_compile_options(fuzz_signing PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME signing_fuzz COMMAND fuzz_signing 20000 20)
  # R170-3 (docs/notes/signer-process.md 9): the same fuzzing, and its count that the library's
  # illegal-argument callback never fires, with the engine on its signer port (the stand-in signer).
  add_executable(fuzz_signing_port tests/signing/fuzz_signing.c)
  target_compile_definitions(fuzz_signing_port PRIVATE W_SIGNER_PORT)
  target_link_libraries(fuzz_signing_port PRIVATE gazpacho_signer_sign_standin gazpacho_signing gazpacho_sim gazpacho_superscalar gazpacho_tree)
  target_compile_options(fuzz_signing_port PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME signing_fuzz_port COMMAND fuzz_signing_port 20000 20)
endif()
# Every round message decoder (messages.md 7), with libFuzzer or the plain driver.
if(GZ_LIBFUZZER)
  add_executable(fuzz_round_msg tests/signing/fuzz_round_msg.c)
  target_link_options(fuzz_round_msg PRIVATE -fsanitize=fuzzer)
else()
  add_executable(fuzz_round_msg tests/signing/fuzz_round_msg.c tests/net/fuzz_main.c)
  add_test(NAME signing_fuzz_round_msg COMMAND fuzz_round_msg 200000)
  add_test(NAME signing_fuzz_round_msg_seed COMMAND fuzz_round_msg ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/corpus/round_msg/propose-4)
endif()
target_link_libraries(fuzz_round_msg PRIVATE gazpacho_signing)
target_compile_options(fuzz_round_msg PRIVATE ${GZ_NEW_CODE_WARNINGS})
# No call in the library hands out a secret nonce (review A, F5): the
# simulator's inspection reads the engine's structure in the test world.
add_test(NAME signing_no_secret_export
  COMMAND sh -c "nm -g \"$1\" > /dev/null && ! nm -g \"$1\" | grep -i -e inspect -e secnonce" sh $<TARGET_FILE:gazpacho_signing>)
add_test(NAME signing_isolation
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-core-isolation.sh ${GZ_ISOLATION_MODE}
          --allow ${CMAKE_CURRENT_SOURCE_DIR}/tools/signing-allowed-calls.txt
          $<TARGET_FILE:gazpacho_signing> --sources ${CMAKE_C_COMPILER}
          "${GZ_CORE_SCAN_FLAGS} -I${CMAKE_CURRENT_SOURCE_DIR}/core/signing/include -I${CMAKE_CURRENT_SOURCE_DIR}/core/tree/include -I${secp256k1-zkp_SOURCE_DIR}/include"
          ${GZ_SIGNING_SOURCES})

# The same tests under valgrind's memcheck with origin tracking, which sees
# what the compiler-based checkers cannot: uninitialised bytes, padding
# included, reaching a decision or an output. The tests compare or digest
# everything the core hands out, so such bytes show. Registered only where
# valgrind is installed, and not in the sanitizer build (the two do not mix).
# GZ_VALGRIND_TESTS=OFF leaves them out (the wallet break-checks do, as the
# core cannot notice a wallet fault and they would run once per fault).
option(GZ_VALGRIND_TESTS "Register the core tests again under valgrind, where it is installed" ON)
find_program(GZ_VALGRIND valgrind)
if(GZ_VALGRIND AND GZ_VALGRIND_TESTS AND NOT GZ_SANITIZE)
  set(GZ_MEMCHECK ${GZ_VALGRIND} --quiet --error-exitcode=9 --track-origins=yes --leak-check=full)
  foreach(name action runner rng sim sim_known_trace node node_route node_conns node_timers node_handoff node_sizing
               node_hostile node_release)
    add_test(NAME valgrind_${name} COMMAND ${GZ_MEMCHECK} $<TARGET_FILE:test_${name}>)
  endforeach()
  add_test(NAME valgrind_sim_seeds COMMAND ${GZ_MEMCHECK} $<TARGET_FILE:test_sim_seeds> 20 300 1 0)
  add_test(NAME valgrind_sim_profile_3 COMMAND ${GZ_MEMCHECK} $<TARGET_FILE:test_sim_seeds> 10 200 1 3)
  # test_signing's tiny sets, one test per section (and per half of the two
  # long ones), as signing_<section>: in one piece (valgrind_signing, every
  # section in one process, RUN_SERIAL with its own 1,200 s limit) it took up
  # to 1,059 s, 88 % of that limit (tools/ctest-weights-gcc-off.json, the
  # merge-queue runs to 2026-12-24), and reached 1,200 s on a builder's
  # machine. The sections are independent (each is its own CTest test in every
  # other build), so together the parts run exactly what it ran. By the
  # sections' shares of their memcheck times in the valgrind shards
  # (tools/valgrind-weights.json: errors 46 % of the whole, golden 17 %) and
  # the native tiny runs (errors-1 8.9 s, errors-2 6.0 s, 2026-12-25), the
  # longest parts are errors-1 (about 285 s by itself) and golden and errors-2
  # (about 180 and 200 s): under about half the jobs' 600 s alone, more beside
  # three others, so the two errors parts keep the 1,200 s limit the whole had
  # (about 25 % and 17 %); every other part keeps the jobs' 600 s. ci.yml runs
  # them, four at a time, in the gcc build's shard "serial".
  foreach(section ${GZ_SIGNING_SECTIONS})
    string(REPLACE "-" "_" tname "${section}")
    add_test(NAME valgrind_signing_${tname} COMMAND ${GZ_MEMCHECK} $<TARGET_FILE:test_signing> ${section} tiny)
  endforeach()
  set_tests_properties(valgrind_signing_errors_1 valgrind_signing_errors_2 PROPERTIES TIMEOUT 1200)
  add_test(NAME valgrind_round_msg COMMAND ${GZ_MEMCHECK} $<TARGET_FILE:test_round_msg>)
endif()

# --- Transport (ports/net): BOLT 8 and BOLT 1, outside the core ----------------
# Strict C11 like the core, but not freestanding: conn.c uses POSIX sockets.
# noise.c and frame.c do no input or output (spec/transport.md).
add_library(gazpacho_net STATIC ports/net/noise.c ports/net/frame.c ports/net/conn.c ports/net/wipe.c
            ports/net/envelope.c ports/net/lnmsg.c ports/net/peers.c)
set_target_properties(gazpacho_net PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_net PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/ports/net)
target_link_libraries(gazpacho_net PUBLIC secp256k1 OpenSSL::Crypto)
target_compile_options(gazpacho_net PRIVATE ${GZ_NEW_CODE_WARNINGS} -pedantic -Wvla)

add_executable(gz-net tools/gz-net/gz-net.c)
target_link_libraries(gz-net PRIVATE gazpacho_net)
target_compile_options(gz-net PRIVATE ${GZ_NEW_CODE_WARNINGS})

gz_add_test(net_noise tests/net/test_noise.c gazpacho_net)
gz_add_test(net_frame tests/net/test_frame.c gazpacho_net 20000)
gz_add_test(net_conn  tests/net/test_conn.c  gazpacho_net)
# The member's pin guard and interrupted reads and writes, under injected
# faults (GNU ld's --wrap): faults the real system does not make on demand.
gz_add_test(net_conn_faults tests/net/test_conn_faults.c gazpacho_net)
target_link_options(test_net_conn_faults PRIVATE "LINKER:--wrap=gz_noise_remote_static,--wrap=recv,--wrap=send")
gz_add_test(net_envelope tests/net/test_envelope.c gazpacho_net)
gz_add_test(net_lnmsg tests/net/test_lnmsg.c gazpacho_net)
gz_add_test(net_peers tests/net/test_peers.c gazpacho_net)
# Kind 32767 (test traffic, contract v2 section 7) exists only in a build
# with GZ_TEST_KINDS: a second copy of the library for its test, so the
# library everything else links never knows it.
add_library(gazpacho_net_testkinds STATIC ports/net/noise.c ports/net/frame.c ports/net/conn.c ports/net/wipe.c
            ports/net/envelope.c ports/net/lnmsg.c ports/net/peers.c)
set_target_properties(gazpacho_net_testkinds PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_net_testkinds PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/ports/net)
target_compile_definitions(gazpacho_net_testkinds PUBLIC GZ_TEST_KINDS)
target_link_libraries(gazpacho_net_testkinds PUBLIC secp256k1 OpenSSL::Crypto)
target_compile_options(gazpacho_net_testkinds PRIVATE ${GZ_NEW_CODE_WARNINGS} -pedantic -Wvla)
gz_add_test(net_test_kind tests/net/test_testkind.c gazpacho_net_testkinds)
# ports/net and gz-net include no core header (contract v2, section 12).
add_test(NAME net_no_core_headers COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-net-no-core.sh
         ${CMAKE_C_COMPILER} ${secp256k1-zkp_SOURCE_DIR}/include)
# Every wipe of a stack secret is counted, and HMAC is made to fail on demand
# (GNU ld's --wrap; review of PR 10, section 6).
gz_add_test(net_wipes tests/net/test_wipes.c gazpacho_net)
target_link_options(test_net_wipes PRIVATE "LINKER:--wrap=gz_net_wipe,--wrap=HMAC")
# A peer for gz-net's tests: unknown even and odd messages, a wrong pong.
add_executable(net_peer tests/net/net_peer.c)
target_link_libraries(net_peer PRIVATE gazpacho_net)
target_compile_options(net_peer PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME net_gz_net COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/net/test_gz_net.sh
         $<TARGET_FILE:gz-net> $<TARGET_FILE:net_peer>)
# Two processes hold a lobby connection with pings: 4 s at a 100 ms ping in
# CI; with -DGZ_LONG_TESTS=ON also six minutes at messages.md's 15 s ping and
# 30 s pong timeout (not run in CI).
add_test(NAME net_keepalive COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/net/test_keepalive.sh
         $<TARGET_FILE:gz-net> 4 100 1000)
option(GZ_LONG_TESTS "Register the long keep-alive test (six minutes)" OFF)
if(GZ_LONG_TESTS)
  add_test(NAME net_keepalive_long COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/net/test_keepalive.sh
           $<TARGET_FILE:gz-net> 360 15000 30000)
  set_tests_properties(net_keepalive_long PROPERTIES TIMEOUT 600 LABELS slow)
endif()
# gz-net against an independent Python BOLT 8 peer (the PR 10 reviewer's),
# in both roles past key rotation. Opt-in: needs python3 and `cryptography`.
# It should run in the automated checks wherever `cryptography` is installed
# (review of PR 10, round 2, N6; for the CI hardening work).
option(GZ_INTEROP_PY "Run gz-net against the independent Python BOLT 8 peer" OFF)
if(GZ_INTEROP_PY)
  add_test(NAME net_interop_py COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/net/interop/run.sh
           $<TARGET_FILE:gz-net> ${CMAKE_CURRENT_SOURCE_DIR}/tests/net/interop/bolt8_peer.py)
endif()
# Fuzz targets. Normally with the plain driver, as CTest tests; with
# -DGZ_LIBFUZZER=ON (clang; the option is declared at the top), linked with
# libFuzzer instead and run by tools/run-fuzz.sh (docs/notes/ci.md).
# fuzz_envelope runs fewer plain-driver inputs: some build 65,000-byte parts.
foreach(target noise tlv envelope)
  if(GZ_LIBFUZZER)
    add_executable(fuzz_${target} tests/net/fuzz_${target}.c)
    target_link_options(fuzz_${target} PRIVATE -fsanitize=fuzzer)
  elseif(target STREQUAL "envelope")
    add_executable(fuzz_${target} tests/net/fuzz_${target}.c tests/net/fuzz_main.c)
    add_test(NAME net_fuzz_${target} COMMAND fuzz_${target} 5000)
  else()
    add_executable(fuzz_${target} tests/net/fuzz_${target}.c tests/net/fuzz_main.c)
    add_test(NAME net_fuzz_${target} COMMAND fuzz_${target} 200000)
  endif()
  target_link_libraries(fuzz_${target} PRIVATE gazpacho_net)
  target_compile_options(fuzz_${target} PRIVATE ${GZ_NEW_CODE_WARNINGS})
endforeach()

add_subdirectory(wallet)

# --- chain view port (Esplora backend, comparing backend, gz-chain) ------------
add_subdirectory(ports/chain)
# --- Lobby engine (core/lobby): sans-I/O like the core, the same flags and ---
# --- the same isolation check. Signing and verifying go through a port.    ---
# --- The terms and SHA-256 are core/tree's (gazpacho_tree, pure core).     ---
set(GZ_LOBBY_SOURCES
  ${CMAKE_CURRENT_SOURCE_DIR}/core/lobby/act.c
  ${CMAKE_CURRENT_SOURCE_DIR}/core/lobby/fit.c
  ${CMAKE_CURRENT_SOURCE_DIR}/core/lobby/host.c
  ${CMAKE_CURRENT_SOURCE_DIR}/core/lobby/member.c
  ${CMAKE_CURRENT_SOURCE_DIR}/core/lobby/wire.c)
set(GZ_LOBBY_TREE_SOURCES
  ${CMAKE_CURRENT_SOURCE_DIR}/core/tree/sha256.c ${CMAKE_CURRENT_SOURCE_DIR}/core/tree/terms.c
  ${CMAKE_CURRENT_SOURCE_DIR}/core/tree/shape.c ${CMAKE_CURRENT_SOURCE_DIR}/core/tree/model.c
  ${CMAKE_CURRENT_SOURCE_DIR}/core/tree/checks.c ${CMAKE_CURRENT_SOURCE_DIR}/core/tree/exit.c
  ${CMAKE_CURRENT_SOURCE_DIR}/core/tree/payout.c ${CMAKE_CURRENT_SOURCE_DIR}/core/tree/gate.c
  ${CMAKE_CURRENT_SOURCE_DIR}/core/tree/crosscheck.c ${CMAKE_CURRENT_SOURCE_DIR}/core/tree/solo.c)
add_library(gazpacho_lobby STATIC ${GZ_LOBBY_SOURCES})
set_target_properties(gazpacho_lobby PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_lobby PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core/lobby/include)
target_link_libraries(gazpacho_lobby PUBLIC gazpacho_core gazpacho_tree_pick)
target_compile_options(gazpacho_lobby PRIVATE ${GZ_NEW_CODE_WARNINGS} ${GZ_CORE_FLAGS})

# --- Discovery (core/discovery): the lobby listing, its withdrawal and the ---
# --- reader's rules (spec/discovery.md 5, 9). Uses the lobby's tree sources. ---
add_subdirectory(core/discovery)

# Tests use libsecp256k1 for the crypto port (BIP 340 with the test keys).
function(gz_lobby_test name source)
  add_executable(${name} ${source})
  target_link_libraries(${name} PRIVATE gazpacho_lobby gazpacho_sim secp256k1)
  target_include_directories(${name} PRIVATE ${secp256k1-zkp_SOURCE_DIR}/include)
  target_compile_options(${name} PRIVATE ${GZ_NEW_CODE_WARNINGS})
endfunction()
gz_lobby_test(test_lobby_vectors tests/lobby/test_lobby_vectors.c)
gz_lobby_test(test_lobby         tests/lobby/test_lobby.c)
# HH-32 (THREAT-MODEL-2 5.2; terms.md 9 "The join rule"): a host that pre-pays less than the minimum R.
add_test(NAME hostile_hh32_join_offer COMMAND test_lobby join-rate)
set_tests_properties(hostile_hh32_join_offer PROPERTIES LABELS "hostile")
# HH-38 (THREAT-MODEL-2 5.2; terms.md 9 "The claim delay"): a host whose signed D is under the floor or over the ceiling.
add_test(NAME hostile_hh38_claim_offer COMMAND test_lobby claim-delay)
set_tests_properties(hostile_hh38_claim_offer PROPERTIES LABELS "hostile")
gz_lobby_test(test_lobby_sim     tests/lobby/test_lobby_sim.c)
gz_lobby_test(test_lobby_v2      tests/lobby/test_lobby_v2.c)
gz_lobby_test(test_lobby_hostile tests/lobby/test_lobby_hostile.c)
gz_lobby_test(lobby_model_driver tests/lobby/model_driver.c)
gz_lobby_test(test_lobby_d2      tests/lobby/test_lobby_d2.c)
gz_lobby_test(test_lobby_invite  tests/lobby/test_lobby_invite.c)
gz_lobby_test(test_lobby_reserve tests/lobby/test_lobby_reserve.c)
add_test(NAME lobby_vectors COMMAND test_lobby_vectors)
add_test(NAME lobby COMMAND test_lobby)
# DG-2 (docs/notes/diag-explain.md 6.4): the same tests with explanations on.
# Every assertion holds unchanged, and every unready and leave carries its
# reason's registry row (spec/rules.md, section "lobby").
add_test(NAME lobby_explained COMMAND test_lobby)
set_tests_properties(lobby_explained PROPERTIES ENVIRONMENT "GZ_TEST_EXPLAIN=1")
# Real stack frames, so a record byte left unwritten keeps the poison the test puts there.
set_tests_properties(lobby PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_stack_use_after_return=0")
# Contract v2: the largest record of every type, the signing gate, the
# accepted record, a port that will not sign, the node part's helpers.
add_test(NAME lobby_v2 COMMAND test_lobby_v2)
add_test(NAME lobby_v2_explained COMMAND test_lobby_v2)
set_tests_properties(lobby_v2_explained PROPERTIES ENVIRONMENT "GZ_TEST_EXPLAIN=1")
# The engine rule under a hostile peer: 200,000 inputs to a host and as many
# to a member, seed 1; every call GZ_OK, every restore and resume too.
add_test(NAME lobby_hostile COMMAND test_lobby_hostile 200000 1)
# B9-1 (docs/notes/d2-open.md 3.1): a design-2 seat's payout index and ready record 64, the host's rules
# (reasons 5 and 130), the retirements, switch S-A, restarts and damaged records.
add_test(NAME lobby_d2 COMMAND test_lobby_d2)
# Invitation-only lobbies (messages.md 6.3, 6.11): each refusal with its reason, a valid invitation seats as an
# open join does, spent once (two joins back to back, restarts), the limits, an open lobby unchanged, damaged records.
add_test(NAME lobby_invite COMMAND test_lobby_invite)
# The opt-in host reserve (terms.md 4.2a; messages.md 6.3 record 10): the amount and its cap beside a model of their
# own, the member's join on and off, the value kept for the seat, the host's refusal (reason 20).
add_test(NAME lobby_reserve COMMAND test_lobby_reserve)
# HH-17 (THREAT-MODEL-2 5.2): strangers without an invitation, or with a stolen spent, altered, foreign or expired
# one, among invited members and restarts; no stranger takes a seat. Pinned in tests/hostile/ctest-manifest.json.
add_test(NAME hostile_hh17_invite_seat COMMAND test_lobby_invite hostile 20000 1)
set_tests_properties(hostile_hh17_invite_seat PROPERTIES LABELS "hostile" TIMEOUT 600)
# One host and 3 to 8 members: mixed faults, crashes only, network only, none.
# 25 seeds per profile here (about two minutes under the sanitizers); the
# reports quote runs of 100 seeds per profile, made by hand.
foreach(profile RANGE 0 3)
  add_test(NAME lobby_sim_profile_${profile} COMMAND test_lobby_sim 25 ${profile})
endforeach()
# The fuzz target, as the transport's (docs/notes/ci.md): a plain driver and a
# CTest test normally; with GZ_LIBFUZZER, linked with libFuzzer for CI's job.
if(GZ_LIBFUZZER)
  add_executable(fuzz_lobby tests/lobby/fuzz_lobby.c)
  target_link_options(fuzz_lobby PRIVATE -fsanitize=fuzzer)
else()
  add_executable(fuzz_lobby tests/lobby/fuzz_lobby.c tests/lobby/fuzz_lobby_main.c)
  add_test(NAME lobby_fuzz COMMAND fuzz_lobby 200000 1)
endif()
target_link_libraries(fuzz_lobby PRIVATE gazpacho_lobby gazpacho_sim secp256k1)
target_include_directories(fuzz_lobby PRIVATE ${secp256k1-zkp_SOURCE_DIR}/include)
target_compile_options(fuzz_lobby PRIVATE ${GZ_NEW_CODE_WARNINGS})
# The sequence target: each input is a script of signed messages from several
# keys to one host, or from the host to one member (review A, S9).
if(GZ_LIBFUZZER)
  add_executable(fuzz_lobby_seq tests/lobby/fuzz_lobby_seq.c)
  target_link_options(fuzz_lobby_seq PRIVATE -fsanitize=fuzzer)
else()
  add_executable(fuzz_lobby_seq tests/lobby/fuzz_lobby_seq.c tests/lobby/fuzz_lobby_seq_main.c)
  add_test(NAME lobby_fuzz_seq COMMAND fuzz_lobby_seq 5000 1)
endif()
target_link_libraries(fuzz_lobby_seq PRIVATE gazpacho_lobby gazpacho_sim secp256k1)
target_include_directories(fuzz_lobby_seq PRIVATE ${secp256k1-zkp_SOURCE_DIR}/include)
target_compile_options(fuzz_lobby_seq PRIVATE ${GZ_NEW_CODE_WARNINGS})
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME ax_register COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-ax-register.py
           ${CMAKE_CURRENT_SOURCE_DIR} --selftest)
endif()
if(Python3_FOUND)
  # The independent model of the start rule, the choice of signers and the
  # conditions check, compared with the engine on random cases.
  add_test(NAME lobby_model COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/lobby/lobby_model.py
           check $<TARGET_FILE:lobby_model_driver> 30000 1)
  add_test(NAME lobby_model_selftest COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/lobby/lobby_model.py selftest)
  # Every caller names every chain result code, GZ_CHAIN_NEEDS_OTHER_SOURCE included, and never takes it for
  # "not found" (D-chainwire-1): the static check over the tree, after its own planted cases
  add_test(NAME chain_results_handled COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-chain-results.py
           --selftest)
  # The independent coin ledger (docs/SLICE-1.5-PLAN.md, P1), on recorded
  # answers only: no network.
  add_test(NAME chain_ledger COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_chain_ledger.py)
  # The regtest look-alike writes package answers byte for byte as the real
  # servers' electrs does (D-pkgfix-1): against the recorded and written answers.
  add_test(NAME chain_electrs_format COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_electrs_format.py)
  # tools/slice1-run.py: the API run signs in again only after an idle sign-out; --idle-ms floor
  add_test(NAME slice1_run_idle COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_slice1_run.py)
  # tools/core-floor.py: a node below Bitcoin Core 29.2 (CVE-2025-62861) fails every regtest run; on stand-in bitcoinds
  add_test(NAME core_floor COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_core_floor.py)
  # tests/program/mine_blocks.py: no regtest script asks a node for more than 100 blocks in one call (no node is started)
  add_test(NAME mine_blocks COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_mine_blocks.py)
  # program_big_factory (nightly) says why it did not run and shows its tool's last lines (no node is started)
  add_test(NAME big_factory_says COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_big_factory_says.py)
  # tools/presign/model.py: the pre-signing map's model self-checks, and PRESIGN-MAP.md's section 3 tables are its output
  add_test(NAME presign_model COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_presign.py)
  # The mutant lists' per-feature folders (LIST.d/*.txt after LIST.txt): every tool's loader, close-rules.py and
  # tools/deep-checks.py read them, in order, refusing a stray file; on throwaway trees, nothing built
  add_test(NAME mutant_lists COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_mutant_lists.py)
  # tools/check-mutant-lists.py (CI's "mutant lists apply"): entries that do not apply, orphaned or unread triage
  # notes, and new mutants with no test of their runner are refused, by file and line; on throwaway trees, then this tree
  add_test(NAME check_mutant_lists COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_check_mutant_lists.py)
  # The deep-checks queue (tools/deep-checks.py queue): the nightly run never waits, no two runs wait for each
  # other, a re-run queues by its new start; a dry run against a stand-in gh (GitHub is not called)
  add_test(NAME deep_checks_queue COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_deep_checks_queue.py)
  # A mutation runner that runs no mutant (its baseline or preparation failed) is a "broken" shard, named first in the
  # summary, which then fails; the storage runner builds the sources and fuzz targets the storage CMake file lists
  add_test(NAME deep_checks_broken COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_deep_checks_broken.py)
  # The deep checks' summary fails when any job that was due failed, was cancelled, timed out or did not start, and names
  # it; a suite not due that night is listed as such: on recorded runs (2026-12-27: 16 red signing shards), nothing built
  add_test(NAME deep_checks_summary COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_deep_checks_summary.py)
  # The deep checks' regtest selection (tools/deep-checks.py regtest-tests): a test needs a node when its script, or a
  # module it imports from its folder, reads GZ_BITCOIN_BIN (tower_regtest_late); never an opt-in live test
  add_test(NAME deep_checks_regtest COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_deep_checks_regtest.py)
  # CI's valgrind shards by measured time (tools/valgrind-tests.py, tools/valgrind-weights.json): each test in
  # exactly one shard, the shards' manifests checked, the committed weights within 30 minutes a shard at 4
  # shards; stand-in ctest and valgrind, nothing built
  add_test(NAME memcheck_shards COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_memcheck_shards.py)
  # CI's MemorySanitizer shards by measured time (tools/msan-shard.py, tools/msan-weights.json): each test in
  # exactly one shard, a fixture's tests together, the manifests checked, the committed weights within 20 minutes
  # of tests a shard at ci.yml's shard count and, with the setup, 70% of the job's limit, the required "clang
  # MemorySanitizer" aggregating them; a stand-in
  # ctest, nothing built
  add_test(NAME msan_shards COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_msan_shards.py)
  # CI's gcc and clang ctest shards (tools/ctest-shard.py, tools/ctest-weights-*.json): each test in exactly one
  # shard, a fixture's tests together, the old name-order split unchanged without weights, the split by time
  # within its greedy bound and spreading the program tests' port lock, each build's weights wired to ci.yml at
  # its matrix's shard count and within 70% of the job's limit, a PROCESSORS 2 test counted as two; the weights
  # refreshed from a run's logs job by job; a stand-in ctest and gh, nothing built
  add_test(NAME ctest_shards COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_ctest_shards.py)
  # A test's time in a CI run against its own limit and its weight (tools/check-test-times.py, run by ci.yml
  # after every sharded ctest run): over 80 % fails, over 60 % or twice the weight warns, the exception file is
  # checked and empty; nothing built
  add_test(NAME check_test_times COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_check_test_times.py)
  # A CI job's time in a run against its own timeout-minutes (tools/ci-job-headroom.py, run by
  # nightly-alarm.yml after each merge-queue and nightly run,
  # docs/notes/ci.md): over 70 % fails, over 60 % is listed, every job of ci.yml has a limit; made-up runs and a
  # stand-in gh, nothing built
  add_test(NAME ci_job_headroom COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_ci_job_headroom.py)
  # The exit mutants' parts (tools/mutate-exit.py --part, exit_mutants_1 to _14): every mutant in exactly one part,
  # by its name alone; nothing built
  add_test(NAME exit_mutant_parts COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_exit_mutant_parts.py)
  # GZ_SIGNING_SECTIONS against test_signing's sections and parts: every section registered once, whole or as
  # its halves
  add_test(NAME signing_sections COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_signing_sections.py)
  # Every mutation tool's build inputs on this configured build (tools/check-mutant-lists.py --build): each
  # mutant's C file is compiled into a target its tool builds and runs, or into its scratch build; what a tool
  # links from a build is built by its deep-checks.py preparation, and every program it runs is one it builds; the
  # exit configuration's targets exist
  add_test(NAME mutant_inputs COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-mutant-lists.py
           ${CMAKE_CURRENT_SOURCE_DIR} --build ${CMAKE_BINARY_DIR})
  # That check's own tests, on throwaway trees and builds; nothing built
  add_test(NAME mutant_inputs_check COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_mutant_inputs.py)
  # CI's node mutant shards by measured time (tools/mutate-node.py --shard, tools/node-mutant-weights.json): each
  # listed mutant in exactly one shard, the manifests check, the committed weights within 35 minutes a shard at 12
  # shards, the weights refreshed from log time stamps; nothing built
  add_test(NAME node_mutant_shards COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_node_mutant_shards.py)
  # CI's "which checks?" (tools/ci-changes.py): the pull request classes, the docs-only merge group (heavy tier
  # skipped), every error running everything, the documents ctests read, and the workflows' draft and heavy
  # conditions; throwaway git repositories, nothing built
  add_test(NAME ci_changes COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_ci_changes.py)
  # rev449b M-1: no test stands under if(VAR) before the find_program that sets VAR, where a first configure (CI's
  # only one) would leave it out; and the check's own test.
  add_test(NAME ci_first_configure COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-first-configure.py
           ${CMAKE_CURRENT_SOURCE_DIR})
  add_test(NAME ci_first_configure_selftest
           COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-first-configure.py --self-test)
  # CI's shared third-party sources (.github/actions/ci-sources): a wrong commit, a missing object, a changed
  # file or tarball are refused, a missing copy is fetched, a download that fails twice works on the third try,
  # and every job that configures the project takes its sources that way; stand-in repositories, nothing built
  add_test(NAME ci_sources COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_ci_sources.py)
  # CI's review check for changes to CI and the hostile suite's guards (tools/check-ci-change-label.py; review B of
  # #358, M-R6, M-R8): a fake changed-files list with and without an approved head, the commit status
  # ci-change-reviewed bound to the head commit (an older commit's, a fast-forward, a force-push back and forth),
  # pull request and merge group events against a stand-in GitHub API, and its step in ci.yml; nothing built
  add_test(NAME ci_change_label COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_check_ci_change_label.py)
  # Cancelling superseded pull-request runs (ci.yml, deep-checks.yml: pull_request only, one pull request's group)
  # and the red-nightly alarm (nightly-alarm.yml, tools/nightly-alarm.py): ci.yml asks for nothing beyond what
  # ci-label.yml grants, the issue job runs only when NIGHTLY_ALARM_ISSUE is 'true', and the tool against a stand-in
  # gh; nothing built
  add_test(NAME ci_cancel_alarm COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_ci_cancel_alarm.py)
  # CI's signer mutant shards, the same way (tools/mutate-signer.py --shard, tools/signer-mutant-weights.json): each
  # listed mutant in exactly one shard, the shard count written once (the matrix of signer-mutants-shard), the
  # committed weights' worst shard within 60% of the job's 45 minutes and measured for the list, --plan, the manifests check, the tool run on
  # the check-tags.py mutants (no build)
  add_test(NAME signer_mutant_shards COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_signer_mutant_shards.py)
  # The zero-balance gate (safety-rule.md 12): its required tests stay, run here from this build and report at
  # least their floors of checks, and channel code lands only gated and with its INTERIM test; then the check
  # itself on throwaway trees.
  add_test(NAME zero_balance_gate_guard COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-zero-balance-gate.py
           ${CMAKE_CURRENT_SOURCE_DIR} --build ${CMAKE_BINARY_DIR})
  add_test(NAME zero_balance_gate_guard_selftest
           COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_check_zero_balance_gate.py)
  # No two fields of one record type share a number (C428, after C365's record codes): every field table
  # in the sources, and the check itself on throwaway trees.
  add_test(NAME journal_fields_unique COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-field-numbers.py
           ${CMAKE_CURRENT_SOURCE_DIR} --expect T_PROFILE --expect P_RELEASED --expect S1_TX --expect CHF_SPARSE --expect PRF_SPARSE --expect CHF_SECRET)
  # The layout tags (spec/journal.md 9.5; JOURNAL-STEP1 D-jstep1-3, D-jstep1-4): the committed
  # gazpacho/layout_tags.h is what tools/gen-layout-tags.py writes from clang's record layout; and T1.6's tag and
  # build parts on copies of the payment header. CI runs the check again against the base branch (--base-ref).
  find_program(GZ_LAYOUT_CLANG NAMES clang clang-18 clang-19 clang-20 clang-21)
  if(GZ_LAYOUT_CLANG)
    add_test(NAME layout_tags_current COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-layout-tags.py
             --cc ${GZ_LAYOUT_CLANG} -I ${secp256k1-zkp_SOURCE_DIR}/include)
    add_test(NAME layout_tags_selftest COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_layout_tags.py
             -I ${secp256k1-zkp_SOURCE_DIR}/include)
    set_tests_properties(layout_tags_selftest PROPERTIES ENVIRONMENT "GZ_LAYOUT_CC=${GZ_LAYOUT_CLANG}")
  endif()
  add_test(NAME journal_fields_unique_selftest
           COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_check_field_numbers.py)
  # The decision tools (tools/decisions/: decgate, regdoc, dectrack) on made-up fixtures: labels found, the register's
  # gaps named, rows built in its format and appended only on request, never inside a git tree; a stand-in gh
  add_test(NAME decision_tools COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_decisions.py)
  # The after-1.0 register (docs/AFTER-1.0.md): a pull request's decision lines that defer something name an AF
  # row the register holds, and the register's own rows are numbered, sourced and given a status (tools/afterlist);
  # throwaway registers and bodies, then this tree's register; nothing built, no network
  add_test(NAME afterlist_check COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/tools/test_afterlist.py)
endif()
# The lobby calls the core (gz_action_list_add), so the check runs on the two
# built together: the pair may call nothing outside itself.
add_library(gazpacho_lobby_with_core STATIC ${GZ_CORE_SOURCES} ${GZ_LOBBY_SOURCES} ${GZ_LOBBY_TREE_SOURCES})
set_target_properties(gazpacho_lobby_with_core PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_lobby_with_core PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core/gazpacho/include
                           ${CMAKE_CURRENT_SOURCE_DIR}/core/lobby/include ${CMAKE_CURRENT_SOURCE_DIR}/core/tree/include)
target_compile_options(gazpacho_lobby_with_core PRIVATE ${GZ_NEW_CODE_WARNINGS} ${GZ_CORE_FLAGS})
string(JOIN " " GZ_LOBBY_SCAN_FLAGS ${GZ_CORE_SCAN_FLAGS} -I${CMAKE_CURRENT_SOURCE_DIR}/core/lobby/include
       -I${CMAKE_CURRENT_SOURCE_DIR}/core/tree/include)
add_test(NAME lobby_isolation
  COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-core-isolation.sh ${GZ_ISOLATION_MODE}
          $<TARGET_FILE:gazpacho_lobby_with_core> --sources ${CMAKE_C_COMPILER} ${GZ_LOBBY_SCAN_FLAGS} ${GZ_LOBBY_SOURCES})
if(GZ_VALGRIND AND NOT GZ_SANITIZE)
  add_test(NAME valgrind_lobby_vectors COMMAND ${GZ_MEMCHECK} $<TARGET_FILE:test_lobby_vectors>)
  add_test(NAME valgrind_lobby COMMAND ${GZ_MEMCHECK} $<TARGET_FILE:test_lobby>)
  add_test(NAME valgrind_lobby_v2 COMMAND ${GZ_MEMCHECK} $<TARGET_FILE:test_lobby_v2>)
  add_test(NAME valgrind_lobby_hostile COMMAND ${GZ_MEMCHECK} $<TARGET_FILE:test_lobby_hostile> 3000 2)
  add_test(NAME valgrind_lobby_invite COMMAND ${GZ_MEMCHECK} $<TARGET_FILE:test_lobby_invite>)
  add_test(NAME valgrind_lobby_reserve COMMAND ${GZ_MEMCHECK} $<TARGET_FILE:test_lobby_reserve>)
  if(NOT GZ_LIBFUZZER)
    add_test(NAME valgrind_lobby_fuzz COMMAND ${GZ_MEMCHECK} $<TARGET_FILE:fuzz_lobby> 3000 2)
    add_test(NAME valgrind_lobby_fuzz_seq COMMAND ${GZ_MEMCHECK} $<TARGET_FILE:fuzz_lobby_seq> 300 2)
  endif()
endif()

# --- Storage journal (spec/journal.md): the outer layer's file storage. -------
# POSIX file I/O, so it is not part of the core and not under its isolation
# check. Everything it asks of the operating system goes through a table the
# tests replace (tests/journal/memfs.c) to fail or crash at any write or sync.
add_library(gazpacho_journal STATIC ports/storage/journal.c)
set_target_properties(gazpacho_journal PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_journal PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/ports/storage)
target_link_libraries(gazpacho_journal PUBLIC gazpacho_core gazpacho_superscalar)
target_compile_options(gazpacho_journal PRIVATE ${GZ_NEW_CODE_WARNINGS} -pedantic -Wvla)

add_executable(gz-journal tools/gz-journal.c)
target_link_libraries(gz-journal PRIVATE gazpacho_journal)
target_compile_options(gz-journal PRIVATE ${GZ_NEW_CODE_WARNINGS})

add_library(gazpacho_journal_testfs STATIC tests/journal/memfs.c)
target_link_libraries(gazpacho_journal_testfs PUBLIC gazpacho_journal)
target_compile_options(gazpacho_journal_testfs PRIVATE ${GZ_NEW_CODE_WARNINGS})

gz_add_test(journal       tests/journal/test_journal.c       gazpacho_journal_testfs)
gz_add_test(journal_edges tests/journal/test_journal_edges.c gazpacho_journal_testfs)
# Crash before every write and sync point, power-loss settles, process kills,
# the real node; and the "rule removed" run that must find a loss.
gz_add_test(journal_crash tests/journal/test_journal_crash.c gazpacho_journal_testfs)
target_link_libraries(test_journal_crash PRIVATE gazpacho_node_test) # the composite with its test engine
gz_add_test(journal_fuzz  tests/journal/test_journal_fuzz.c  gazpacho_journal_testfs 100000 1)
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
  # No two record types share a journal code: spec/journal.md's registry, every record constant in the
  # sources and the journal's known-type list (exit_hold first took payouts_held's 0x0007001a).
  add_test(NAME journal_record_codes
    COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/journal/record_codes.py ${CMAKE_CURRENT_SOURCE_DIR})
  # 10,000 random journals against the independent reader written from the spec.
  add_test(NAME journal_crosscheck
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/journal/crosscheck.py
            $<TARGET_FILE:gz-journal> 10000 1)
  # Every journal record type number is used once (spec/journal.md 9 and the code's constants).
  add_test(NAME journal_codes_unique
    COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/check-journal-codes.py ${CMAKE_CURRENT_SOURCE_DIR})
  # The tool's verdicts and exit codes; its dump never prints record bytes.
  add_test(NAME journal_tool
    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/journal/test_tool.py
            $<TARGET_FILE:gz-journal>)
endif()
# The restore marker, pull mode (program/store.h's complete()) and the fence.
gz_add_test(journal_restore tests/journal/test_journal_restore.c gazpacho_journal_testfs)
target_link_libraries(test_journal_restore PRIVATE gazpacho_node_test)
# Review A's findings: a failed sync the way Linux fails one, the import's
# order, the folder lock, the start counter, the hard limit with two marks,
# a kept guard batch, 2^63, flushes with no runner or from on_confirmed.
gz_add_test(journal_review  tests/journal/test_journal_review.c  gazpacho_journal_testfs)
# Review B: journal.lock removed or replaced during an import (200 rounds of
# two processes), the import's floor, the name's durability, an unreadable
# marker, the O_DIRECT fallback, the reader after a failure, the guard.
gz_add_test(journal_review_b tests/journal/test_journal_review_b.c gazpacho_journal_testfs)
# The journal with its own allocations failing: journal.c is compiled into
# this test with malloc, calloc and realloc routed through the test's hook.
add_executable(test_journal_alloc tests/journal/test_journal_alloc.c tests/journal/journal_alloc_hook.c)
target_link_libraries(test_journal_alloc PRIVATE gazpacho_journal_testfs)
target_compile_options(test_journal_alloc PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME journal_alloc COMMAND test_journal_alloc)
# The journal's own SHA-256, called directly: the test includes journal.c for
# its static functions, so the library's copy of that file is not linked in.
gz_add_test(journal_sha tests/journal/test_journal_sha.c gazpacho_journal)
# Review B's stateful model of the whole API and its scan-and-open target
# against an independent reader: libFuzzer targets with GZ_LIBFUZZER, plain
# drivers (and tests) otherwise.
foreach(target journal_model journal_open)
  add_executable(fuzz_${target} tests/journal/fuzz_${target}.c)
  target_link_libraries(fuzz_${target} PRIVATE gazpacho_journal_testfs)
  target_compile_options(fuzz_${target} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  if(GZ_LIBFUZZER)
    target_compile_definitions(fuzz_${target} PRIVATE LIBFUZZER)
    target_link_options(fuzz_${target} PRIVATE -fsanitize=fuzzer)
  endif()
endforeach()
if(NOT GZ_LIBFUZZER)
  add_test(NAME journal_fuzz_model COMMAND fuzz_journal_model 2000 1)
  # The model's saved cases, replayed one run each: inputs on which the model
  # or the journal was once wrong. The same files start libFuzzer's corpus.
  file(GLOB GZ_JOURNAL_MODEL_CASES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/corpus/journal_model/*)
  add_test(NAME journal_model_cases COMMAND fuzz_journal_model cases ${GZ_JOURNAL_MODEL_CASES})
  add_test(NAME journal_fuzz_open  COMMAND fuzz_journal_open 20000 1)
endif()
# Under valgrind: every journal test runs in the valgrind job
# (tools/valgrind-tests.py, which takes journal_fuzz on a smaller case).

# --- trees from terms and the creation checks (core/tree) ---
add_subdirectory(core/tree)
# The test oracle for design 2's payouts (#508 at 6e79b537, test-only).
add_subdirectory(tests/oracle)
add_subdirectory(core/funding)
add_subdirectory(core/exit)
add_subdirectory(core/channel)
add_subdirectory(core/onion)
add_subdirectory(core/payment)
add_subdirectory(core/close)
add_subdirectory(core/lock)

# --- storage encryption (ports/storage/crypto): libsodium, outside the core ---
add_subdirectory(ports/storage/crypto)

# --- the key-less watchtower (core/tower, its tests and program/tower) ---
add_subdirectory(core/tower)
add_subdirectory(program/tower)
add_subdirectory(tests/tower)

# --- Signing engine: white-box tests of the guards no public input reaches ---
# (tests/signing/test_signing_wb.c compiles core/signing/signing.c into itself),
# and the engine's outcome into the lobby host, built only with the lobby engine.
add_executable(test_signing_wb tests/signing/test_signing_wb.c core/signing/sign_tx.c core/signing/round_msg.c)
set_target_properties(test_signing_wb PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(test_signing_wb PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core/signing/include
                           ${CMAKE_CURRENT_SOURCE_DIR}/core/tree/include ${secp256k1-zkp_SOURCE_DIR}/include)
target_link_libraries(test_signing_wb PRIVATE gazpacho_core secp256k1 gazpacho_sim gazpacho_superscalar gazpacho_tree)
target_compile_options(test_signing_wb PRIVATE ${GZ_NEW_CODE_WARNINGS} -Wno-unused-function)
# Three entries, so that none nears its time limit (under valgrind the whole program was projected at about 1,470 s):
# the checks of the surviving mutants (tests/signing/wb_survivors*.h), those of the safety lines (wb_safety.h), and
# the rest.
add_test(NAME signing_wb COMMAND test_signing_wb main)
add_test(NAME signing_wb_survivors COMMAND test_signing_wb survivors)
add_test(NAME signing_wb_safety COMMAND test_signing_wb safety)

# The cooperative close's round (purpose 4, spec/close.md 6.3 to 6.6) through the engine, white-box as
# above, with the close library's member checks (core/close) as the builder and the at-signing hook.
add_executable(test_close_round tests/signing/test_close_round.c core/signing/sign_tx.c core/signing/round_msg.c
               core/close/close.c)
set_target_properties(test_close_round PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(test_close_round PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core/signing/include
                           ${CMAKE_CURRENT_SOURCE_DIR}/core/close/include
                           ${CMAKE_CURRENT_SOURCE_DIR}/core/tree/include ${secp256k1-zkp_SOURCE_DIR}/include)
target_link_libraries(test_close_round PRIVATE gazpacho_core secp256k1 gazpacho_sim gazpacho_superscalar gazpacho_tree)
target_compile_options(test_close_round PRIVATE ${GZ_NEW_CODE_WARNINGS} -Wno-unused-function)
add_test(NAME close_round COMMAND test_close_round)
# The same close rounds with the signer port (its stand-in) beside the key hook, routed by purpose: every close
# signs through the key hook alone (close_on_keys, INTERIM until A1b, D-s1a1b-13).
add_executable(test_close_round_route tests/signing/test_close_round.c core/signing/sign_tx.c core/signing/round_msg.c
               core/close/close.c)
set_target_properties(test_close_round_route PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(test_close_round_route PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core/signing/include
                           ${CMAKE_CURRENT_SOURCE_DIR}/core/close/include
                           ${CMAKE_CURRENT_SOURCE_DIR}/core/tree/include ${secp256k1-zkp_SOURCE_DIR}/include)
target_link_libraries(test_close_round_route PRIVATE gazpacho_signer_sign_standin gazpacho_core secp256k1 gazpacho_sim gazpacho_superscalar gazpacho_tree)
target_compile_options(test_close_round_route PRIVATE ${GZ_NEW_CODE_WARNINGS} -Wno-unused-function)
target_compile_definitions(test_close_round_route PRIVATE W_SIGNER_PORT W_ROUTE)
add_test(NAME close_round_route COMMAND test_close_round_route)
# Review A of #281, M-pre-1 (D-s2b-3-1): the close paying 16 and 64 members (795 and 2,859 bytes) signs.
foreach(cm 16 64)
  add_executable(test_close_round_paid${cm} tests/signing/test_close_round.c core/signing/sign_tx.c core/signing/round_msg.c
                 core/close/close.c)
  set_target_properties(test_close_round_paid${cm} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  target_include_directories(test_close_round_paid${cm} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core/signing/include
                             ${CMAKE_CURRENT_SOURCE_DIR}/core/close/include
                             ${CMAKE_CURRENT_SOURCE_DIR}/core/tree/include ${secp256k1-zkp_SOURCE_DIR}/include)
  target_link_libraries(test_close_round_paid${cm} PRIVATE gazpacho_core secp256k1 gazpacho_sim gazpacho_superscalar gazpacho_tree)
  target_compile_options(test_close_round_paid${cm} PRIVATE ${GZ_NEW_CODE_WARNINGS} -Wno-unused-function)
  target_compile_definitions(test_close_round_paid${cm} PRIVATE CM=${cm} W_MAX_NODES=65 H_MAX=65 C_PAID_ONLY)
  add_test(NAME close_round_paid${cm} COMMAND test_close_round_paid${cm})
endforeach()

# BIP 327's vectors (the pinned library's copy, src/modules/musig/vectors.h)
# through the calls the engine makes.
add_executable(test_bip327 tests/signing/test_bip327.c)
target_include_directories(test_bip327 PRIVATE ${secp256k1-zkp_SOURCE_DIR}/include ${secp256k1-zkp_SOURCE_DIR}/src)
target_link_libraries(test_bip327 PRIVATE secp256k1)
target_compile_options(test_bip327 PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME signing_bip327 COMMAND test_bip327)

# BIP 341's wallet vectors through the engine's own Taproot code (the tweak
# check_def makes every output key with, and the signature hash's last step).
add_executable(test_bip341 tests/signing/test_bip341.c)
target_link_libraries(test_bip341 PRIVATE gazpacho_signing)
target_compile_options(test_bip341 PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME signing_bip341 COMMAND test_bip341)

# Constant time of the engine's own code around secrets, under memcheck
# (tests/signing/test_signing_ctime.c): built where valgrind's headers are,
# run where valgrind is and nothing is sanitized (as storage_ctime).
include(CheckIncludeFile)
check_include_file(valgrind/memcheck.h GZ_SIGN_HAVE_MEMCHECK_H)
if(GZ_SIGN_HAVE_MEMCHECK_H)
  add_executable(test_signing_ctime tests/signing/test_signing_ctime.c core/signing/sign_tx.c core/signing/round_msg.c)
  set_target_properties(test_signing_ctime PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  target_include_directories(test_signing_ctime PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/core/signing/include
                             ${CMAKE_CURRENT_SOURCE_DIR}/core/tree/include ${secp256k1-zkp_SOURCE_DIR}/include)
  target_link_libraries(test_signing_ctime PRIVATE gazpacho_core secp256k1 gazpacho_sim gazpacho_superscalar gazpacho_tree)
  target_compile_options(test_signing_ctime PRIVATE ${GZ_NEW_CODE_WARNINGS} -Wno-unused-function)
  if(GZ_VALGRIND AND NOT GZ_SANITIZE AND NOT CMAKE_C_FLAGS MATCHES "-fsanitize")
    add_test(NAME signing_ctime COMMAND ${GZ_VALGRIND} --quiet --error-exitcode=9 --track-origins=yes $<TARGET_FILE:test_signing_ctime>)
  endif()
endif()

# The engine's start over any journal, then messages (tests/signing/fuzz_signing_replay.c):
# libFuzzer in CI's fuzz job, the plain driver and the seeds here.
if(GZ_LIBFUZZER)
  add_executable(fuzz_signing_replay tests/signing/fuzz_signing_replay.c)
  target_link_options(fuzz_signing_replay PRIVATE -fsanitize=fuzzer)
else()
  add_executable(fuzz_signing_replay tests/signing/fuzz_signing_replay.c tests/net/fuzz_main.c)
  add_test(NAME signing_fuzz_replay COMMAND fuzz_signing_replay 20000)
  file(GLOB GZ_REPLAY_SEEDS ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/corpus/signing_replay/*)
  if(GZ_REPLAY_SEEDS)
    add_test(NAME signing_fuzz_replay_seeds COMMAND fuzz_signing_replay ${GZ_REPLAY_SEEDS})
  endif()
endif()
target_link_libraries(fuzz_signing_replay PRIVATE gazpacho_signing gazpacho_sim gazpacho_superscalar gazpacho_tree)
target_compile_options(fuzz_signing_replay PRIVATE ${GZ_NEW_CODE_WARNINGS} -Wno-unused-function)

# --- the local API server (spec/local-api.md), its fake backend and tests ------
add_subdirectory(ports/api)

# --- the signer (docs/notes/signer.md): the one library that holds secrets and signs ---
add_subdirectory(signer)
# (After signer/: GZ_SIGNER_HAVE_MEMCHECK_H is set there.)
# The mutation suites' scopes (tools/mutant-scope.json, read by "which checks?" in a merge group): configures
# throwaway trees as tools/mutate-node.py and tools/mutate-signer.py do, walks CMake's target graph from their
# test targets (every linked target, source and included header) and fails if a folder they depend on is not in
# the suite's scope. Plain Release builds where the signer's constant-time test exists (every target the signer
# tool builds); the dependencies' sources come from this build's FetchContent folder, so nothing is downloaded.
if(Python3_FOUND AND CMAKE_BUILD_TYPE STREQUAL "Release" AND NOT GZ_SANITIZE AND NOT GZ_LIBFUZZER
   AND NOT CMAKE_C_FLAGS MATCHES "-fsanitize" AND GZ_SIGNER_HAVE_MEMCHECK_H)
  add_test(NAME ci_mutant_scope COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/ci-mutant-scope.py
           check ${CMAKE_CURRENT_SOURCE_DIR} --deps ${FETCHCONTENT_BASE_DIR})
  set_tests_properties(ci_mutant_scope PROPERTIES TIMEOUT 600)
endif()

# --- the gazpacho program (stream S11): executor, port adapters, executables ----
add_subdirectory(program)

# --- The solo tree's switch, what the build made of it (tests/isolation/check_solo_copies.py; SOLO-SWITCHES.md 7, step
# 7): no target but the test builds' copies and the programs over them is compiled with their macro or links one of
# them, none links a library and its copy together, and the solo test program links no library people install in a
# copy's place. Read from the link lines and the compiler's flags of this build folder; with its self-test.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
  add_test(NAME solo_copies_linked
    COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/isolation/check_solo_copies.py ${CMAKE_BINARY_DIR})
  add_test(NAME solo_copies_linked_selftest
    COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/isolation/check_solo_copies.py --self-test)
  # The same macro given by a flag (rev472a M1; D-switch8-1): each way to give it to the whole build stops the
  # configure, and every source of what people install that would read it stops the compiler. With its own faults.
  add_test(NAME solo_flag_refused
    COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/isolation/check_solo_refused.py
            ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_BINARY_DIR})
  set_tests_properties(solo_flag_refused PROPERTIES TIMEOUT 900)
endif()

# Audit e2e, H1: the auditor's two-trees-on-one-outpoint scenario (tests/signing/test_c7_audit.c).
add_executable(test_c7_audit tests/signing/test_c7_audit.c)
target_link_libraries(test_c7_audit PRIVATE gazpacho_signing gazpacho_sim gazpacho_superscalar gazpacho_tree gazpacho_tree_import gazpacho_exit)
add_test(NAME signing_c7_audit COMMAND test_c7_audit)

# The signing tests keep harnesses and worlds on the stack, and compilers inline test functions into main:
# under clang's ASan, which gives every local its own slot, test_signing_wb's main once needed 21.6 MB of
# the default 8 MiB stack (review B of #281, M-1). No function of theirs may need more than 4 MiB, in any
# build (tests/signing/world.h's W_STACK_MAX keeps the structures small).
foreach(t test_signing test_signing_wide test_signing_wb test_close_round test_bip327 test_bip341 test_signing_ctime test_c7_audit
          fuzz_signing fuzz_signing_replay fuzz_round_msg)
  if(TARGET ${t})
    target_compile_options(${t} PRIVATE "$<IF:$<C_COMPILER_ID:GNU>,-Werror=frame-larger-than=4194304,-Wframe-larger-than=4194304>"
                                        "$<$<NOT:$<C_COMPILER_ID:GNU>>:-Werror=frame-larger-than>")
  endif()
endforeach()

# --- K20 at configure time and in every shipped binary (review A of #71, H3, N1).
include(${CMAKE_CURRENT_SOURCE_DIR}/signer/vectors_guard.cmake)

# --- diagnostics DG-6 (spec/diagnostics.md 6.2-6.4): one place per boundary,
# no raw I/O outside a boundary (on the program's objects, so it runs after the
# build), no silent new types; each with its self-test (DG-T15, DG-T16).
find_package(Python3 COMPONENTS Interpreter)
find_program(GZ_DIAG_NM nm)
if(Python3_Interpreter_FOUND)
  add_test(NAME diag_check_coverage
    COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tools/check-diag-coverage.py ${CMAKE_SOURCE_DIR})
  add_test(NAME diag_check_coverage_selftest
    COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tools/check-diag-coverage.py ${CMAKE_SOURCE_DIR} --self-test)
  # DG-T10 at the level of types: the spec's field tables and the code's table agree both ways,
  # but for the listed types not built yet (a list that may only shrink).
  add_test(NAME diag_check_schema
    COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tests/program/diag_schema.py ${CMAKE_SOURCE_DIR})
  add_test(NAME diag_check_hooks COMMAND sh ${CMAKE_SOURCE_DIR}/tools/check-diag-hooks.sh ${CMAKE_SOURCE_DIR})
  # DG-2 (docs/notes/diag-explain.md 6.2, 6.5, 6.7; DG-T27): the rule registry
  # and its generated files agree, every row has a reach, and no reason, verdict
  # or missing label lives outside a helper. The comparison with main's registry
  # (2.5) needs the history: CI runs check-rules.py --base origin/main itself.
  add_test(NAME rules_check
    COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tools/check-rules.py --base none --tags-report)
  add_test(NAME rules_check_selftest COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tools/check-rules.py --self-test)
  add_test(NAME rules_explain_check COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tools/check-explain.py)
  add_test(NAME rules_explain_selftest COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_SOURCE_DIR}/tools/check-explain.py --self-test)
  add_test(NAME diag_check_hooks_selftest
    COMMAND sh ${CMAKE_SOURCE_DIR}/tools/check-diag-hooks.sh ${CMAKE_SOURCE_DIR} --self-test)
endif()
if(GZ_DIAG_NM)
  add_test(NAME diag_check_io COMMAND sh ${CMAKE_SOURCE_DIR}/tools/check-diag-io.sh ${CMAKE_SOURCE_DIR} ${CMAKE_BINARY_DIR})
  add_test(NAME diag_check_io_selftest COMMAND sh ${CMAKE_SOURCE_DIR}/tools/check-diag-io.sh ${CMAKE_SOURCE_DIR} --self-test)
  set_tests_properties(diag_check_io_selftest PROPERTIES ENVIRONMENT "CC=${CMAKE_C_COMPILER}")
endif()

# --- The test oracle in no library but its own, no program but its driver (DESIGN-2-BUILD.md 2.4 (c)).
include(${CMAKE_CURRENT_SOURCE_DIR}/tests/oracle/oracle_guard.cmake)

# The tower's benchmarks (GZ_TOWER_BENCH, declared at the top): built only when asked.
if(GZ_TOWER_BENCH)
  add_subdirectory(tests/tower/bench)
endif()

# Last, when every folder and target is there: none but the test builds' copies has the solo tree's switch (D-switch8-1).
gz_solo_refuse_targets()
