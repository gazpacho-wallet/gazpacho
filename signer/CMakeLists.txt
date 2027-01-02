# The signer (docs/notes/signer.md): the one library that holds secret keys
# and signs, with typed operations only. Stage 1: the interface, the tables
# of section 3, slots and envelope signatures; the rest refuses until S4.
# Added by add_subdirectory(signer) in the top-level CMakeLists.txt, after
# core/signing, core/tree and wallet/.

set(GZ_SIGNER_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set(GZ_ROOT_DIR ${CMAKE_CURRENT_SOURCE_DIR}/..)

add_library(gazpacho_signer STATIC signer.c policy.c sweep.c hold.c channel.c chan_sign.c chan_balance.c chan_pay.c tower_session.c
            round.c rebuild.c decode.c chan_sweep.c)
set_target_properties(gazpacho_signer PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_signer PUBLIC ${GZ_SIGNER_DIR}/include
  PRIVATE ${GZ_ROOT_DIR}/core/lobby/include)
# gz_rmsg_hash (core/signing/round_msg.c), BIP 32 (wallet), the wallet's
# transaction types (wallet/tx), core/tree's rules (gz_tree_build: host_sweep
# rebuilds the tree it holds), secp256k1-zkp.
# gazpacho_signer_tower: the tower kinds' table, for a member's session keys
# (tower_session.c, signer-process.md 5.9).
# gazpacho_lobby: the lobby's own decoder, for the records that commit a
# party (decode.c, signer-process.md 5.10 P-2).
target_link_libraries(gazpacho_signer PUBLIC gazpacho_signing gazpacho_wallet_keys gazpacho_wallet_tx gazpacho_tree_pick
                      gazpacho_channel gazpacho_superscalar gazpacho_signer_tower gazpacho_lobby secp256k1)
target_compile_options(gazpacho_signer PRIVATE ${GZ_NEW_CODE_WARNINGS} -pedantic -Wvla)

# The test builds' own copy of the signer (top-level CMakeLists.txt, "The solo tree's switch"; D-switch1-3 (b), the
# owner's answer of 2027-01-01): the same sources with GZ_SOLO_TEST_BUILD, under which a creation round may name the
# solo tree (round.c shape_of, rebuild.c sg_rebuild) and the hold keeps one (hold.c). It differs in nothing else, and
# every test and every mutant of the signer runs against both (gz_signer_solo_twin below, tools/mutate-signer.py).
# No program people install links it (tests/isolation/check_solo_copies.py, tests/program/release_build.py).
add_library(gazpacho_signer_solo STATIC signer.c policy.c sweep.c hold.c channel.c chan_sign.c chan_balance.c chan_pay.c
            tower_session.c round.c rebuild.c decode.c chan_sweep.c)
set_target_properties(gazpacho_signer_solo PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_signer_solo PUBLIC ${GZ_SIGNER_DIR}/include
  PRIVATE ${GZ_ROOT_DIR}/core/lobby/include)
target_link_libraries(gazpacho_signer_solo PUBLIC gazpacho_signing gazpacho_wallet_keys gazpacho_wallet_tx gazpacho_tree_pick
                      gazpacho_channel gazpacho_superscalar gazpacho_signer_tower gazpacho_lobby secp256k1)
target_compile_options(gazpacho_signer_solo PRIVATE ${GZ_NEW_CODE_WARNINGS} -pedantic -Wvla)
gz_solo_copies(gazpacho_signer_solo)

# Every test of the signer runs against both copies: gz_sg_twin(), written under a test's add_test() with the same
# words, registers the same command on the test's twin (NAME solocopy_<name>, the executable <target>_solocopy),
# which gz_signer_solo_twin() builds at the end of this file from the test's own sources, options and libraries, with GZ_SOLO_TEST_BUILD and the copies in the place of the
# release libraries.
function(gz_sg_twin)
  cmake_parse_arguments(T "" "NAME" "COMMAND" ${ARGN})
  list(POP_FRONT T_COMMAND exe)
  add_test(NAME solocopy_${T_NAME} COMMAND ${exe}_solocopy ${T_COMMAND})
  set_property(GLOBAL APPEND PROPERTY GZ_SG_TWIN_TARGETS ${exe})
endfunction()
function(gz_signer_solo_twin t)
  set(twin ${t}_solocopy)
  get_target_property(src ${t} SOURCES)
  add_executable(${twin} ${src})
  foreach(prop C_STANDARD C_STANDARD_REQUIRED C_EXTENSIONS INCLUDE_DIRECTORIES COMPILE_OPTIONS COMPILE_DEFINITIONS)
    get_target_property(v ${t} ${prop})
    if(NOT v STREQUAL "v-NOTFOUND")
      set_property(TARGET ${twin} PROPERTY ${prop} "${v}")
    endif()
  endforeach()
  get_target_property(libs ${t} LINK_LIBRARIES)
  set(out)
  foreach(l ${libs})
    if(l STREQUAL "gazpacho_tree" OR l STREQUAL "gazpacho_signer" OR l STREQUAL "gazpacho_signer_vectors")
      list(APPEND out ${l}_solo)
    else()
      list(APPEND out ${l})
    endif()
  endforeach()
  target_link_libraries(${twin} PRIVATE ${out})
  target_compile_definitions(${twin} PRIVATE GZ_SOLO_TEST_BUILD=1)
  gz_solo_copies(${twin})
endfunction()

# The tower keys (gazpacho/signer_tower.h; spec/watchtower.md WT-8, gap G25):
# the tower's static key and a member's session keys sign tower messages
# here only, typed by kind and role. Its own small library, so the tower
# program and core/tower link it without the wallet's signer: secp256k1 and
# libsodium only.
add_library(gazpacho_signer_tower STATIC tower.c)
set_target_properties(gazpacho_signer_tower PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_signer_tower PUBLIC ${GZ_SIGNER_DIR}/include)
target_link_libraries(gazpacho_signer_tower PUBLIC secp256k1 gz_sodium)
target_compile_options(gazpacho_signer_tower PRIVATE ${GZ_NEW_CODE_WARNINGS} -pedantic -Wvla)
add_executable(test_signer_tower tests/test_signer_tower.c)
target_link_libraries(test_signer_tower PRIVATE gazpacho_signer_tower)
target_compile_options(test_signer_tower PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME signer_tower COMMAND test_signer_tower)
# Test-only: member requests signed by fixed test secrets, for tests/tower
# (the engine, scheduler and store tests play many members). Never shipped.
add_library(gazpacho_signer_tower_test_keys STATIC tests/tw_test_keys.c)
set_target_properties(gazpacho_signer_tower_test_keys PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_signer_tower_test_keys PUBLIC ${GZ_SIGNER_DIR}/tests)
target_link_libraries(gazpacho_signer_tower_test_keys PUBLIC gazpacho_signer_tower)
target_compile_options(gazpacho_signer_tower_test_keys PRIVATE ${GZ_NEW_CODE_WARNINGS})
# Test-only: BIP 340 signatures by fixed test secrets for the tower's
# benchmarks (tests/tower/bench), built only with -DGZ_TOWER_BENCH=ON. Never shipped.
if(GZ_TOWER_BENCH)
  add_library(gazpacho_signer_bench_keys STATIC tests/bench_keys.c)
  target_include_directories(gazpacho_signer_bench_keys PUBLIC ${GZ_SIGNER_DIR}/tests)
  target_link_libraries(gazpacho_signer_bench_keys PUBLIC secp256k1 gz_sodium)
  target_compile_options(gazpacho_signer_bench_keys PRIVATE ${GZ_NEW_CODE_WARNINGS})
endif()
# A member's session keys and the backup root on the wallet's signer
# (signer-process.md 5.9, SP-8), against the key vectors of keys_ref.py.
add_executable(test_signer_tower_session tests/test_signer_tower_session.c)
target_link_libraries(test_signer_tower_session PRIVATE gazpacho_signer)
target_include_directories(test_signer_tower_session PRIVATE ${GZ_ROOT_DIR}/tests/program)
target_compile_options(test_signer_tower_session PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME signer_tower_session COMMAND test_signer_tower_session)
gz_sg_twin(NAME signer_tower_session COMMAND test_signer_tower_session)

# The vectors build: the same sources with GZ_SG_VECTORS (other entry-point
# names) plus vectors_aux.c, the only source with a fixed-aux path, so that
# test vectors compare byte for byte. Linked by tests only (review B of #71, M2).
add_library(gazpacho_signer_vectors STATIC signer.c policy.c sweep.c hold.c channel.c chan_sign.c chan_balance.c vectors_aux.c
            round.c rebuild.c decode.c)
set_target_properties(gazpacho_signer_vectors PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_signer_vectors PUBLIC ${GZ_SIGNER_DIR}/include
  PRIVATE ${GZ_ROOT_DIR}/core/lobby/include)
target_compile_definitions(gazpacho_signer_vectors PRIVATE GZ_SG_VECTORS GZ_SG_VECTORS_BUILD_TARGET)
target_link_libraries(gazpacho_signer_vectors PUBLIC gazpacho_signing gazpacho_wallet_keys gazpacho_wallet_tx
                      gazpacho_tree_pick gazpacho_channel gazpacho_lobby secp256k1)
target_compile_options(gazpacho_signer_vectors PRIVATE ${GZ_NEW_CODE_WARNINGS} -pedantic -Wvla)
# The vectors build of the test builds' own copy: for test_signer_vectors_solocopy alone.
add_library(gazpacho_signer_vectors_solo STATIC signer.c policy.c sweep.c hold.c channel.c chan_sign.c chan_balance.c
            vectors_aux.c round.c rebuild.c decode.c)
set_target_properties(gazpacho_signer_vectors_solo PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_signer_vectors_solo PUBLIC ${GZ_SIGNER_DIR}/include
  PRIVATE ${GZ_ROOT_DIR}/core/lobby/include)
target_compile_definitions(gazpacho_signer_vectors_solo PRIVATE GZ_SG_VECTORS GZ_SG_VECTORS_BUILD_TARGET)
target_link_libraries(gazpacho_signer_vectors_solo PUBLIC gazpacho_signing gazpacho_wallet_keys gazpacho_wallet_tx
                      gazpacho_tree_pick gazpacho_channel gazpacho_lobby secp256k1)
target_compile_options(gazpacho_signer_vectors_solo PRIVATE ${GZ_NEW_CODE_WARNINGS} -pedantic -Wvla)
gz_solo_copies(gazpacho_signer_vectors_solo)

# Test signing for tests/regtest/exit_regtest.c (core/exit): the test keys of
# terms.md 11 and every signature that regtest driver needs, kept under
# signer/ (docs/notes/signer.md 7.1). Linked by the regtest drivers only (also
# tests/regtest/solo_regtest.c, core/channel); never shipped.
add_library(gazpacho_signer_exit_test_keys STATIC tests/exit_test_keys.c)
set_target_properties(gazpacho_signer_exit_test_keys PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_signer_exit_test_keys PUBLIC ${GZ_SIGNER_DIR}/tests)
target_link_libraries(gazpacho_signer_exit_test_keys PUBLIC gazpacho_superscalar secp256k1)
target_compile_options(gazpacho_signer_exit_test_keys PRIVATE ${GZ_NEW_CODE_WARNINGS})

# TEST ONLY: signer purpose 0x0612's operation (chan_sweep.c), which is OFF: the
# shipped library above compiles chan_sweep.c to the refusing entry
# gz_sg_ch_sweep alone (D-sweeps-1: the owner has not allowed the purpose).
# This library compiles the same file with GZ_SWEEP_TEST_HOOK, which gives the
# operation under the name gzst_sg_ch_sweep and not the shipped entry, and the
# drivers' way to it (tests/sweep_test_hook.h). Linked by core/exit's
# test_sweep_build and sweep_regtest only; never shipped
# (tests/program/release_build.py). GZ_SWEEP_TEST_HOOK is defined on this
# target and on the white-box tests test_signer_msweep and test_signer_hold_solo
# alone: sweep_test_hook.c refuses to compile anywhere else.
add_library(gazpacho_signer_sweep_test_hook STATIC tests/sweep_test_hook.c chan_sweep.c)
set_target_properties(gazpacho_signer_sweep_test_hook PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_signer_sweep_test_hook PUBLIC ${GZ_SIGNER_DIR}/tests
  PRIVATE ${GZ_SIGNER_DIR} ${GZ_ROOT_DIR}/core/lobby/include)
target_compile_definitions(gazpacho_signer_sweep_test_hook PRIVATE GZ_SWEEP_TEST_HOOK=1)
target_link_libraries(gazpacho_signer_sweep_test_hook PUBLIC gazpacho_signer_pick gazpacho_wallet_sweep gazpacho_wallet_keys secp256k1)
target_compile_options(gazpacho_signer_sweep_test_hook PRIVATE ${GZ_NEW_CODE_WARNINGS})

# The stand-in tree hold (tests/standin_hold.h; [MILESTONE-ONLY] MT-54): the
# channel tests' stand-in leaves and the test program's stand-in opening hold
# their one pair for the bind's TH-4 check until the opening runs inside the
# creation round (SL2-B9 B9-5). Test builds only; never shipped
# (tests/program/release_build.py).
add_library(gazpacho_signer_test_hold STATIC tests/standin_hold.c)
set_target_properties(gazpacho_signer_test_hold PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_signer_test_hold PUBLIC ${GZ_SIGNER_DIR}/tests
  PRIVATE ${GZ_SIGNER_DIR} ${GZ_ROOT_DIR}/core/lobby/include)
target_link_libraries(gazpacho_signer_test_hold PUBLIC gazpacho_signer_pick)
target_compile_options(gazpacho_signer_test_hold PRIVATE ${GZ_NEW_CODE_WARNINGS})

# Test checks for tests/program/test_lobby_keys.c (G35, B0-5): a secret's
# public key and the seed's master key, kept under signer/ (docs/notes/signer.md
# 7.1). Linked by that test only; never shipped.
add_library(gazpacho_signer_lobby_test_keys STATIC tests/lobby_test_keys.c)
set_target_properties(gazpacho_signer_lobby_test_keys PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_signer_lobby_test_keys PUBLIC ${GZ_SIGNER_DIR}/tests)
target_link_libraries(gazpacho_signer_lobby_test_keys PUBLIC gazpacho_wallet_keys secp256k1)
target_compile_options(gazpacho_signer_lobby_test_keys PRIVATE ${GZ_NEW_CODE_WARNINGS})

# The node-key ECDH for the onion differential (tests/onion/onion_diff_tool.c,
# gate B0-9), kept under signer/ (docs/notes/signer.md 7.1). Linked by that
# tool only; never shipped.
add_library(gazpacho_signer_onion_test_ecdh STATIC tests/onion_test_ecdh.c)
set_target_properties(gazpacho_signer_onion_test_ecdh PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_signer_onion_test_ecdh PUBLIC ${GZ_SIGNER_DIR}/tests)
target_link_libraries(gazpacho_signer_onion_test_ecdh PUBLIC secp256k1)
target_compile_options(gazpacho_signer_onion_test_ecdh PRIVATE ${GZ_NEW_CODE_WARNINGS})

# The signing engine's signer port for the engine's own tests (sign_standin.h,
# S1-A A1a part 2): nonces, partials and envelope signatures behind
# core/signing's gz_sign_signer_t, kept under signer/ (docs/notes/signer.md
# 7.1). Linked by test_signing_port and fuzz_signing_port only; never shipped.
add_library(gazpacho_signer_sign_standin STATIC tests/sign_standin.c)
set_target_properties(gazpacho_signer_sign_standin PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_signer_sign_standin PUBLIC ${GZ_SIGNER_DIR}/tests)
target_link_libraries(gazpacho_signer_sign_standin PUBLIC gazpacho_signing secp256k1)
target_compile_options(gazpacho_signer_sign_standin PRIVATE ${GZ_NEW_CODE_WARNINGS})

# The fake host node's invoice signing and test keys (tests/payment/fake_node.c,
# spec/host-node.md HN-9), kept under signer/ (docs/notes/signer.md 7.1).
# Linked by the payment tests only; never shipped.
add_library(gazpacho_signer_fake_node_keys STATIC tests/fake_node_keys.c)
set_target_properties(gazpacho_signer_fake_node_keys PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_include_directories(gazpacho_signer_fake_node_keys PUBLIC ${GZ_SIGNER_DIR}/tests)
target_link_libraries(gazpacho_signer_fake_node_keys PUBLIC gazpacho_superscalar secp256k1)
target_compile_options(gazpacho_signer_fake_node_keys PRIVATE ${GZ_NEW_CODE_WARNINGS})

# test_signer: the production library (fresh aux_rand always).
# test_signer_vectors: the vectors build, the deterministic vectors exactly.
add_executable(test_signer tests/test_signer.c)
target_link_libraries(test_signer PRIVATE gazpacho_signer)
target_compile_options(test_signer PRIVATE ${GZ_NEW_CODE_WARNINGS})
target_compile_definitions(test_signer PRIVATE GZ_SIGNER_VECTORS="${GZ_SIGNER_DIR}/tests/vectors.txt")
add_test(NAME signer COMMAND test_signer ${GZ_SIGNER_DIR}/tests/vectors.txt)
gz_sg_twin(NAME signer COMMAND test_signer ${GZ_SIGNER_DIR}/tests/vectors.txt)
add_executable(test_signer_vectors tests/test_signer.c)
target_link_libraries(test_signer_vectors PRIVATE gazpacho_signer_vectors)
target_compile_options(test_signer_vectors PRIVATE ${GZ_NEW_CODE_WARNINGS})
target_compile_definitions(test_signer_vectors PRIVATE GZ_SG_VECTORS GZ_SG_VECTORS_BUILD_TARGET
  GZ_SIGNER_VECTORS="${GZ_SIGNER_DIR}/tests/vectors.txt")
add_test(NAME signer_vectors COMMAND test_signer_vectors ${GZ_SIGNER_DIR}/tests/vectors.txt)
gz_sg_twin(NAME signer_vectors COMMAND test_signer_vectors ${GZ_SIGNER_DIR}/tests/vectors.txt)

# The host's timeout sweep (signer.md 2.3, Slice 1.5 P5, INTERIM): its outcome
# and refusal tests over T1's tree rebuilt by core/tree (gazpacho_tree_import
# for the test's MuSig2 key aggregation only), the production library.
add_executable(test_signer_sweep tests/test_signer_sweep.c)
target_link_libraries(test_signer_sweep PRIVATE gazpacho_signer gazpacho_tree_import)
target_compile_options(test_signer_sweep PRIVATE ${GZ_NEW_CODE_WARNINGS})
target_compile_definitions(test_signer_sweep PRIVATE GZ_SIGNER_VECTORS="${GZ_SIGNER_DIR}/tests/vectors.txt")
add_test(NAME signer_sweep COMMAND test_signer_sweep ${GZ_SIGNER_DIR}/tests/vectors.txt)
gz_sg_twin(NAME signer_sweep COMMAND test_signer_sweep ${GZ_SIGNER_DIR}/tests/vectors.txt)

# The checks behind the hold's rebuild (the profile, the 5% share and the
# dust limit on a changed tree, the tree's shape, the key's self-check),
# white box: the signer's sources compiled in, as test_signer_ctime does.
add_executable(test_signer_sweep_raw tests/test_signer_sweep_raw.c policy.c hold.c channel.c chan_sign.c chan_balance.c round.c rebuild.c
               decode.c)
set_target_properties(test_signer_sweep_raw PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_include_directories(test_signer_sweep_raw PRIVATE ${GZ_SIGNER_DIR}/include ${GZ_ROOT_DIR}/core/lobby/include
                           ${GZ_ROOT_DIR}/wallet/include)
target_link_libraries(test_signer_sweep_raw PRIVATE gazpacho_signing gazpacho_wallet_keys gazpacho_wallet_tx
                      gazpacho_tree_import gazpacho_channel gazpacho_lobby secp256k1)
target_compile_options(test_signer_sweep_raw PRIVATE ${GZ_NEW_CODE_WARNINGS} -Wno-unused-function)
add_test(NAME signer_sweep_raw COMMAND test_signer_sweep_raw)
gz_sg_twin(NAME signer_sweep_raw COMMAND test_signer_sweep_raw)

# The same sweeps on a real Bitcoin Core regtest node (GZ_BITCOIN_BIN: the
# folder holding bitcoind and bitcoin-cli; skipped without it): the tree,
# with the signer's factory key as the host's, signed by the test keys and the
# test seed's own derivation of that key, published and mined; each sweep
# refused as non-final before its height and mined from it.
add_executable(signer_sweep_regtest tests/sweep_regtest.c)
target_link_libraries(signer_sweep_regtest PRIVATE gazpacho_signer gazpacho_tree_import)
target_compile_options(signer_sweep_regtest PRIVATE ${GZ_NEW_CODE_WARNINGS})

# The channel's keys and secrets (SL2-B2, channel.md 3.1 to 3.3, keys.md 12):
# white box, channel.c compiled in with the production library's other
# sources, against core/channel's vectors (tools/channel-vectors.py). The
# rule-off builds (channel_rules.h: 6 SECRET, 7 PCS_SEED) show each loss.
set(GZ_SG_CH_SRC signer.c policy.c sweep.c hold.c channel.c chan_sign.c chan_balance.c chan_pay.c round.c rebuild.c decode.c
    tests/standin_hold.c)
add_executable(test_signer_channel tests/test_signer_channel.c ${GZ_SG_CH_SRC})
set_target_properties(test_signer_channel PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_include_directories(test_signer_channel PRIVATE ${GZ_SIGNER_DIR} ${GZ_SIGNER_DIR}/include ${GZ_SIGNER_DIR}/tests
                           ${GZ_ROOT_DIR}/core/lobby/include ${GZ_ROOT_DIR}/tests ${GZ_ROOT_DIR}/tests/channel)
target_link_libraries(test_signer_channel PRIVATE gazpacho_signing gazpacho_wallet_keys gazpacho_wallet_tx gazpacho_tree
                      gazpacho_channel gazpacho_lobby secp256k1)
target_compile_options(test_signer_channel PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME signer_channel COMMAND test_signer_channel ${GZ_ROOT_DIR}/tests/channel/vectors.txt)
gz_sg_twin(NAME signer_channel COMMAND test_signer_channel ${GZ_ROOT_DIR}/tests/channel/vectors.txt)
foreach(rule 6 7)
  add_executable(test_signer_channel_off${rule} tests/test_signer_channel.c ${GZ_SG_CH_SRC})
  set_target_properties(test_signer_channel_off${rule} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
  target_include_directories(test_signer_channel_off${rule} PRIVATE ${GZ_SIGNER_DIR} ${GZ_SIGNER_DIR}/include ${GZ_SIGNER_DIR}/tests
                             ${GZ_ROOT_DIR}/core/lobby/include ${GZ_ROOT_DIR}/tests ${GZ_ROOT_DIR}/tests/channel)
  target_link_libraries(test_signer_channel_off${rule} PRIVATE gazpacho_signing gazpacho_wallet_keys gazpacho_wallet_tx
                        gazpacho_tree gazpacho_channel gazpacho_lobby secp256k1)
  target_compile_options(test_signer_channel_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  target_compile_definitions(test_signer_channel_off${rule} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  add_test(NAME signer_channel_off${rule} COMMAND test_signer_channel_off${rule} ${GZ_ROOT_DIR}/tests/channel/vectors.txt)
  gz_sg_twin(NAME signer_channel_off${rule} COMMAND test_signer_channel_off${rule} ${GZ_ROOT_DIR}/tests/channel/vectors.txt)
endforeach()

# The commitments' MuSig2 signatures (SL2-B3: CN-7 to CN-10, CN-13, CH-1),
# white box, with rules 8 CH1, 9 NONCE_ONCE and 10 REVEAL each built off.
# Rule 35 CLAIM_DELAY is the channel builder's (CE-1): its build compiles the
# channel's sources in too, so the builder leaves the host's HTLC-timeout at
# nSequence 1 and only the signer's RULE-SG:CLAIM_DELAY_TX refuses it.
set(GZ_SG_CH_OFF35_SRC)
foreach(f chan_tx chan_script chan_commit chan_htlc chan_engine chan_penalty chan_watch chan_pfile chan_copy chan_claim
          chan_rungs chan_fee)
  list(APPEND GZ_SG_CH_OFF35_SRC ${GZ_ROOT_DIR}/core/channel/${f}.c)
endforeach()
foreach(rule 0 8 9 10 35)
  if(rule EQUAL 0)
    set(t test_signer_chan_sign)
  else()
    set(t test_signer_chan_sign_off${rule})
  endif()
  if(rule EQUAL 35)
    add_executable(${t} tests/test_signer_chan_sign.c ${GZ_SG_CH_SRC} ${GZ_SG_CH_OFF35_SRC})
  else()
    add_executable(${t} tests/test_signer_chan_sign.c ${GZ_SG_CH_SRC})
  endif()
  set_target_properties(${t} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
  target_include_directories(${t} PRIVATE ${GZ_SIGNER_DIR} ${GZ_SIGNER_DIR}/include ${GZ_SIGNER_DIR}/tests
                             ${GZ_ROOT_DIR}/core/lobby/include ${GZ_ROOT_DIR}/tests ${GZ_ROOT_DIR}/tests/channel)
  target_link_libraries(${t} PRIVATE gazpacho_signing gazpacho_wallet_keys gazpacho_wallet_tx gazpacho_tree
                        gazpacho_channel gazpacho_lobby secp256k1)
  target_compile_options(${t} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  if(NOT rule EQUAL 0)
    target_compile_definitions(${t} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  endif()
  add_test(NAME ${t} COMMAND ${t})
  gz_sg_twin(NAME ${t} COMMAND ${t})
endforeach()

# The member's balance in the signer (S1-A piece A5; signer-process.md P-5: SP-14, the cap, the bind after a
# restart), white box, with the two channel engines over it; its hostile half alone is the hostile suite's HH-28
# (docs/design-2026-12/THREAT-MODEL-2.md 5.2). Rule 37 SG_BALANCE built off shows the loss it prevents.
foreach(rule 0 37)
  if(rule EQUAL 0)
    set(t test_signer_balance)
  else()
    set(t test_signer_balance_off${rule})
  endif()
  add_executable(${t} tests/test_signer_balance.c ${GZ_SG_CH_SRC})
  set_target_properties(${t} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
  target_include_directories(${t} PRIVATE ${GZ_SIGNER_DIR} ${GZ_SIGNER_DIR}/include ${GZ_SIGNER_DIR}/tests
                             ${GZ_ROOT_DIR}/core/lobby/include ${GZ_ROOT_DIR}/tests ${GZ_ROOT_DIR}/tests/channel)
  target_link_libraries(${t} PRIVATE gazpacho_signing gazpacho_wallet_keys gazpacho_wallet_tx gazpacho_tree
                        gazpacho_channel gazpacho_lobby secp256k1)
  target_compile_options(${t} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  if(NOT rule EQUAL 0)
    target_compile_definitions(${t} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  endif()
  add_test(NAME ${t} COMMAND ${t})
  gz_sg_twin(NAME ${t} COMMAND ${t})
endforeach()
foreach(side host member)
  add_test(NAME signer_balance_kill_${side} COMMAND test_signer_balance kill ${side})
  gz_sg_twin(NAME signer_balance_kill_${side} COMMAND test_signer_balance kill ${side})
endforeach()
# Two honest programs at and around the cap, 40 random histories (test_signer_balance.c race): none fails the channel.
# The study of a change runs thousands: test_signer_balance race FROM TO.
add_test(NAME signer_balance_race COMMAND test_signer_balance race 0 40)
gz_sg_twin(NAME signer_balance_race COMMAND test_signer_balance race 0 40)
# Refused payments (channel.md 7.4, 12.1; rule 38): random histories of two honest programs, of a hacked host and of a
# hacked member, a few of each here. The study of a change runs thousands: test_refusal_histories WHO FROM TO.
add_executable(test_refusal_histories tests/test_refusal_histories.c ${GZ_SG_CH_SRC})
set_target_properties(test_refusal_histories PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_include_directories(test_refusal_histories PRIVATE ${GZ_SIGNER_DIR} ${GZ_SIGNER_DIR}/include ${GZ_SIGNER_DIR}/tests
                           ${GZ_ROOT_DIR}/core/lobby/include ${GZ_ROOT_DIR}/tests ${GZ_ROOT_DIR}/tests/channel)
target_link_libraries(test_refusal_histories PRIVATE gazpacho_signing gazpacho_wallet_keys gazpacho_wallet_tx gazpacho_tree
                      gazpacho_channel gazpacho_lobby secp256k1)
target_compile_options(test_refusal_histories PRIVATE ${GZ_NEW_CODE_WARNINGS})
# The honest range holds seed 458, whose version is overtaken by the member's own update.
add_test(NAME refusal_histories COMMAND test_refusal_histories honest 440 500)
gz_sg_twin(NAME refusal_histories COMMAND test_refusal_histories honest 440 500)
add_test(NAME refusal_hacked_host COMMAND test_refusal_histories host 0 60)
gz_sg_twin(NAME refusal_hacked_host COMMAND test_refusal_histories host 0 60)
add_test(NAME refusal_hacked_member COMMAND test_refusal_histories member 0 60)
gz_sg_twin(NAME refusal_hacked_member COMMAND test_refusal_histories member 0 60)
add_test(NAME hostile_signer_balance COMMAND test_signer_balance hostile)
gz_sg_twin(NAME hostile_signer_balance COMMAND test_signer_balance hostile)
set_tests_properties(hostile_signer_balance PROPERTIES LABELS hostile)

# Signer purpose 0x0612, the member's sweep of its own delayed outputs (chan_sweep.c), which is OFF (D-sweeps-1).
# test_signer_msweep: the operation behind the refusal, white box, compiled with GZ_SWEEP_TEST_HOOK (the only way
# it is reached): the destination index by the signer's own receive mark and pins, its record through an unbind
# and what a restart forgets until piece A4 (MT-85), its own sweep ceiling and absolute fee limit, only its own
# delayed outputs of its own completed commitment at the delay it computes, the second stages by the same rule.
# test_signer_msweep_off: the SHIPPED library refuses the very request that test signs. signer_msweep_off_guard:
# the shipped library holds the refusing entry and nothing of the operation; the test library cannot stand in.
add_executable(test_signer_msweep tests/test_signer_msweep.c ${GZ_SG_CH_SRC} chan_sweep.c)
set_target_properties(test_signer_msweep PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_include_directories(test_signer_msweep PRIVATE ${GZ_SIGNER_DIR} ${GZ_SIGNER_DIR}/include ${GZ_SIGNER_DIR}/tests
                           ${GZ_ROOT_DIR}/core/lobby/include ${GZ_ROOT_DIR}/tests ${GZ_ROOT_DIR}/tests/channel)
target_link_libraries(test_signer_msweep PRIVATE gazpacho_wallet_sweep gazpacho_signing gazpacho_wallet_keys gazpacho_wallet_tx
                      gazpacho_tree gazpacho_channel gazpacho_lobby secp256k1)
target_compile_options(test_signer_msweep PRIVATE ${GZ_NEW_CODE_WARNINGS})
target_compile_definitions(test_signer_msweep PRIVATE GZ_SWEEP_TEST_HOOK=1)
add_test(NAME signer_msweep COMMAND test_signer_msweep)
gz_sg_twin(NAME signer_msweep COMMAND test_signer_msweep)
add_test(NAME hostile_signer_msweep COMMAND test_signer_msweep hostile)
gz_sg_twin(NAME hostile_signer_msweep COMMAND test_signer_msweep hostile)
set_tests_properties(hostile_signer_msweep PROPERTIES LABELS hostile)
add_executable(test_signer_msweep_off tests/test_signer_msweep_off.c)
set_target_properties(test_signer_msweep_off PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_include_directories(test_signer_msweep_off PRIVATE ${GZ_ROOT_DIR}/tests ${GZ_ROOT_DIR}/tests/channel)
target_link_libraries(test_signer_msweep_off PRIVATE gazpacho_signer_test_hold gazpacho_signer gazpacho_wallet_sweep
                      gazpacho_wallet_keys secp256k1)
target_compile_options(test_signer_msweep_off PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME signer_msweep_off COMMAND test_signer_msweep_off)
gz_sg_twin(NAME signer_msweep_off COMMAND test_signer_msweep_off)
add_test(NAME signer_msweep_off_guard
  COMMAND sh ${GZ_SIGNER_DIR}/tests/msweep_off_guard.sh $<TARGET_FILE:gazpacho_signer>
          $<TARGET_FILE:gazpacho_signer_sweep_test_hook>)
# The guard's own test: the two libraries the other way round must fail it.
add_test(NAME signer_msweep_off_guard_selftest
  COMMAND sh ${GZ_SIGNER_DIR}/tests/msweep_off_guard.sh --expect-fail $<TARGET_FILE:gazpacho_signer_sweep_test_hook>
          $<TARGET_FILE:gazpacho_signer>)

# spec/safety-rule.md 3b (AX-R4; owner ruling 9): the register of automatic families compiled without AX-1, then
# without AX-2, then without AX-17 (GZ_AX_TEST_DROP, test builds only): the signer refuses that family first, nothing
# signed, and the watch engine refuses the penalties without AX-1. The register's object comes before the libraries, so
# every call to gz_ax_admit in this program reaches the reduced register.
foreach(drop 1 2 17)
  set(t test_signer_ax_drop${drop})
  add_executable(${t} tests/test_signer_chan_sign.c ${GZ_SG_CH_SRC} ${GZ_ROOT_DIR}/core/gazpacho/autospend.c)
  set_target_properties(${t} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
  target_include_directories(${t} PRIVATE ${GZ_SIGNER_DIR} ${GZ_SIGNER_DIR}/include ${GZ_SIGNER_DIR}/tests
                             ${GZ_ROOT_DIR}/core/lobby/include ${GZ_ROOT_DIR}/tests ${GZ_ROOT_DIR}/tests/channel)
  target_link_libraries(${t} PRIVATE gazpacho_signing gazpacho_wallet_keys gazpacho_wallet_tx gazpacho_tree
                        gazpacho_channel gazpacho_lobby secp256k1)
  target_compile_options(${t} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  target_compile_definitions(${t} PRIVATE GZ_AX_TEST_DROP=${drop})
  add_test(NAME ax_drop_signer_${drop} COMMAND ${t})
  gz_sg_twin(NAME ax_drop_signer_${drop} COMMAND ${t})
endforeach()

# The tree hold for both roles (SL2-B9 B9-3; docs/notes/d2-open.md 7, TH-1
# to TH-6, test T4 at the signer): a design-2 creation round's proposal and
# terms, built and signed by a host signer, held by the host and four member
# signers, rebuilt by the test with core/tree; every bind through it, each
# TH refusal, a restart, and a host and a member in two processes exchanging
# only bytes. White box, the signer's sources compiled in.
add_executable(test_signer_hold tests/test_signer_hold.c ${GZ_SG_CH_SRC})
set_target_properties(test_signer_hold PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_include_directories(test_signer_hold PRIVATE ${GZ_SIGNER_DIR} ${GZ_SIGNER_DIR}/include ${GZ_SIGNER_DIR}/tests
                           ${GZ_ROOT_DIR}/core/lobby/include ${GZ_ROOT_DIR}/tests)
target_link_libraries(test_signer_hold PRIVATE gazpacho_signing gazpacho_wallet_keys gazpacho_wallet_tx gazpacho_tree
                      gazpacho_tree_import gazpacho_channel gazpacho_onion gazpacho_superscalar gazpacho_lobby secp256k1)
target_compile_options(test_signer_hold PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME signer_hold COMMAND test_signer_hold)
gz_sg_twin(NAME signer_hold COMMAND test_signer_hold)
# HH-38 (THREAT-MODEL-2 5.2; terms.md 9 "The claim delay"): a hacked member program hands the signer another D than the
# host-signed terms', and who can spend the payment at each height, by amounts, against a model of its own.
add_test(NAME hostile_hh38_claim_signer COMMAND test_signer_hold claim-delay)
gz_sg_twin(NAME hostile_hh38_claim_signer COMMAND test_signer_hold claim-delay)
set_tests_properties(hostile_hh38_claim_signer PROPERTIES LABELS "hostile")
# solo-3 (SOLO-TREE.md 6, RS-6): the same test with the solo tree's hold
# switched on (GZ_SG_SOLO_HOLD). The product build above holds no solo
# factory before the exit piece (solo-4: GZ_TREE_BUILDER_VERSION_MAX 3), the
# order rule, which test_signer_hold asserts; this build runs RS-6, one
# wallet holding a rule-1 factory and a solo factory. It also compiles the
# sweep's operation (GZ_SWEEP_TEST_HOOK, off in the product), to show that the
# solo hold's terms and the sweep's rules each refuse alone in one signer.
add_executable(test_signer_hold_solo tests/test_signer_hold.c ${GZ_SG_CH_SRC} chan_sweep.c)
set_target_properties(test_signer_hold_solo PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_include_directories(test_signer_hold_solo PRIVATE ${GZ_SIGNER_DIR} ${GZ_SIGNER_DIR}/include ${GZ_SIGNER_DIR}/tests
                           ${GZ_ROOT_DIR}/core/lobby/include ${GZ_ROOT_DIR}/tests)
target_link_libraries(test_signer_hold_solo PRIVATE gazpacho_wallet_sweep gazpacho_signing gazpacho_wallet_keys gazpacho_wallet_tx gazpacho_tree
                      gazpacho_tree_import gazpacho_channel gazpacho_onion gazpacho_superscalar gazpacho_lobby secp256k1)
target_compile_options(test_signer_hold_solo PRIVATE ${GZ_NEW_CODE_WARNINGS})
# The switch on a line of its own, which tests/exit/check_solo_unreachable.py knows whole.
target_compile_definitions(test_signer_hold_solo PRIVATE GZ_SG_SOLO_HOLD=1)
target_compile_definitions(test_signer_hold_solo PRIVATE GZ_SWEEP_TEST_HOOK=1)
add_test(NAME signer_hold_solo COMMAND test_signer_hold_solo)
gz_sg_twin(NAME signer_hold_solo COMMAND test_signer_hold_solo)

# The round operations and the creation checks in the signer (S1-A piece
# A1a part 1; docs/notes/signer-process.md 5.10 P-1a, 5.11, 5.12, 9): an
# honest design-2 round signed by a host and four member signers, the final
# signatures verified over the test's own core/tree build; then each check
# refused with the program's own checks absent (SP-10, SP-10b, SP-10c,
# SP-10e, SP-10g, SP-10h, SP-19, R170-1, R170-2). White box, the signer's
# sources compiled in with the test-only hook of R170-2 (GZ_SG_TEST_HOOKS),
# which no library build has.
add_executable(test_signer_round tests/test_signer_round.c ${GZ_SG_CH_SRC})
set_target_properties(test_signer_round PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_include_directories(test_signer_round PRIVATE ${GZ_SIGNER_DIR} ${GZ_SIGNER_DIR}/include ${GZ_SIGNER_DIR}/tests
                           ${GZ_ROOT_DIR}/core/lobby/include ${GZ_ROOT_DIR}/tests)
target_link_libraries(test_signer_round PRIVATE gazpacho_signing gazpacho_wallet_keys gazpacho_wallet_tx gazpacho_tree
                      gazpacho_tree_import gazpacho_channel gazpacho_onion gazpacho_superscalar gazpacho_lobby secp256k1)
target_compile_options(test_signer_round PRIVATE ${GZ_NEW_CODE_WARNINGS})
target_compile_definitions(test_signer_round PRIVATE GZ_SG_TEST_HOOKS)
add_test(NAME signer_round COMMAND test_signer_round)
gz_sg_twin(NAME signer_round COMMAND test_signer_round)
# spec/safety-rule.md 3b and 3b.1 (review b H-1): the same round test with the register compiled without AX-9, the
# INTERIM round still signing: a design-2 round, which signs the distribution, is refused by every party.
add_executable(test_signer_round_ax_drop9 tests/test_signer_round.c ${GZ_SG_CH_SRC} ${GZ_ROOT_DIR}/core/gazpacho/autospend.c)
set_target_properties(test_signer_round_ax_drop9 PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_include_directories(test_signer_round_ax_drop9 PRIVATE ${GZ_SIGNER_DIR} ${GZ_SIGNER_DIR}/include ${GZ_SIGNER_DIR}/tests
                           ${GZ_ROOT_DIR}/core/lobby/include ${GZ_ROOT_DIR}/tests)
target_link_libraries(test_signer_round_ax_drop9 PRIVATE gazpacho_signing gazpacho_wallet_keys gazpacho_wallet_tx gazpacho_tree
                      gazpacho_tree_import gazpacho_channel gazpacho_onion gazpacho_superscalar gazpacho_lobby secp256k1)
target_compile_options(test_signer_round_ax_drop9 PRIVATE ${GZ_NEW_CODE_WARNINGS})
target_compile_definitions(test_signer_round_ax_drop9 PRIVATE GZ_SG_TEST_HOOKS GZ_AX_TEST_DROP=9)
add_test(NAME ax_drop_signer_9 COMMAND test_signer_round_ax_drop9)
gz_sg_twin(NAME ax_drop_signer_9 COMMAND test_signer_round_ax_drop9)

# The vectors the test reads, recomputed by an independent pure-Python
# implementation (tools/signer-vectors.py).
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
  add_test(NAME signer_vectors_py
    COMMAND ${Python3_EXECUTABLE} -I ${GZ_ROOT_DIR}/tools/signer-vectors.py --check ${GZ_SIGNER_DIR}/tests/vectors.txt)
endif()

# The same test under memcheck where valgrind is (the valgrind shards also
# run every compiled test), and the constant-time test: built where
# valgrind's headers are, run where valgrind is and nothing is sanitized.
if(GZ_VALGRIND AND GZ_VALGRIND_TESTS AND NOT GZ_SANITIZE)
  add_test(NAME valgrind_signer COMMAND ${GZ_MEMCHECK} $<TARGET_FILE:test_signer> ${GZ_SIGNER_DIR}/tests/vectors.txt)
  add_test(NAME valgrind_signer_vectors COMMAND ${GZ_MEMCHECK} $<TARGET_FILE:test_signer_vectors> ${GZ_SIGNER_DIR}/tests/vectors.txt)
  add_test(NAME valgrind_signer_sweep COMMAND ${GZ_MEMCHECK} $<TARGET_FILE:test_signer_sweep> ${GZ_SIGNER_DIR}/tests/vectors.txt)
endif()
include(CheckIncludeFile)
check_include_file(valgrind/memcheck.h GZ_SIGNER_HAVE_MEMCHECK_H)
if(GZ_SIGNER_HAVE_MEMCHECK_H)
  add_executable(test_signer_ctime tests/test_signer_ctime.c tests/ctime_bip32.c policy.c hold.c channel.c chan_sign.c chan_balance.c
                 round.c rebuild.c decode.c)
  set_target_properties(test_signer_ctime PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS ON)
  target_include_directories(test_signer_ctime PRIVATE ${GZ_SIGNER_DIR}/include ${GZ_ROOT_DIR}/core/lobby/include
                             ${GZ_ROOT_DIR}/wallet/include)
  target_link_libraries(test_signer_ctime PRIVATE gazpacho_signing gazpacho_wallet_keys gazpacho_wallet_tx secp256k1
                        gazpacho_tree_import gazpacho_channel gazpacho_lobby)
  target_compile_options(test_signer_ctime PRIVATE ${GZ_NEW_CODE_WARNINGS} -Wno-unused-function)
  set_property(GLOBAL APPEND PROPERTY GZ_SG_TWIN_TARGETS test_signer_ctime)
  if(GZ_VALGRIND AND NOT GZ_SANITIZE AND NOT CMAKE_C_FLAGS MATCHES "-fsanitize")
    add_test(NAME signer_ctime COMMAND ${GZ_VALGRIND} --quiet --error-exitcode=9 --track-origins=yes
             $<TARGET_FILE:test_signer_ctime>)
    add_test(NAME solocopy_signer_ctime COMMAND ${GZ_VALGRIND} --quiet --error-exitcode=9 --track-origins=yes
             $<TARGET_FILE:test_signer_ctime_solocopy>)
  endif()
endif()

# The CI checks of signer.md 7 and their own tests (tools/, report mode in S1).
if(Python3_Interpreter_FOUND)
  add_test(NAME signer_sweep_regtest
    COMMAND ${Python3_EXECUTABLE} -I ${GZ_SIGNER_DIR}/tests/sweep_regtest.py $<TARGET_FILE:signer_sweep_regtest>
            ${CMAKE_CURRENT_BINARY_DIR}/sweep_regtest)
  set_tests_properties(signer_sweep_regtest PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
  add_test(NAME signer_check_tags_selftest
    COMMAND ${Python3_EXECUTABLE} -I ${GZ_ROOT_DIR}/tests/tools/test_check_tags.py)
  add_test(NAME signer_boundary_selftest
    COMMAND ${Python3_EXECUTABLE} -I ${GZ_ROOT_DIR}/tests/tools/test_check_signer_boundary.py)
endif()

# The vectors build cannot stand in for the production one (review A of #71,
# H3): other entry-point names and a marker, checked in the archives here,
# and (top-level CMakeLists.txt, gz_signer_vectors_guard) refused by CMake if
# any target but test_signer_vectors links it.
add_test(NAME signer_link_guard
  COMMAND sh ${GZ_SIGNER_DIR}/tests/link_guard.sh $<TARGET_FILE:gazpacho_signer> $<TARGET_FILE:gazpacho_signer_vectors>)

# Regression fixtures for signer_never_ship (review A of #71): the vectors
# build brought in by forms the text check of tools/check-signer-boundary.sh
# cannot read. Each is a test library (never linked by anything); the nm
# check must find the marker or a gz_sgv_ name in each.
set(ns_root ${GZ_ROOT_DIR})
add_library(test_ns_var STATIC ${ns_root}/signer/vectors_aux.c)                 # ${S}/signer/...
file(GLOB ns_glob ${GZ_SIGNER_DIR}/vectors_a*.c)
add_library(test_ns_glob STATIC ${ns_glob})                                     # file(GLOB)
string(CONCAT ns_concat ${GZ_SIGNER_DIR} "/vectors_" "aux.c")
add_library(test_ns_concat STATIC ${ns_concat})                                 # string(CONCAT)
add_library(test_ns_paste STATIC tests/ns_paste.c)                              # split token pasting
foreach(ns test_ns_var test_ns_glob test_ns_concat test_ns_paste)
  target_link_libraries(${ns} PRIVATE gazpacho_signer)   # for its include paths only
  target_include_directories(${ns} PRIVATE ${GZ_SIGNER_DIR} ${GZ_ROOT_DIR}/core/lobby/include)
  target_compile_definitions(${ns} PRIVATE GZ_SG_VECTORS GZ_SG_VECTORS_BUILD_TARGET)
  add_test(NAME signer_never_ship_fixture_${ns}
    COMMAND sh ${GZ_SIGNER_DIR}/tests/never_ship.sh --expect-marker $<TARGET_FILE:${ns}>)
endforeach()

# The node key (SL2-E2a, keys.md 12.1): the member's per channel and the
# host's long-term key; BOLT 4's shared secret and a two-hop onion peeled by
# both signers (core/onion); the member's invoice through the import's
# bolt11_encode. Rule 27 (INVOICE) off shows the key signing outside its row.
foreach(rule 0 27)
  if(rule EQUAL 0)
    set(_t test_signer_chan_pay)
  else()
    set(_t test_signer_chan_pay_off${rule})
  endif()
  add_executable(${_t} tests/test_signer_chan_pay.c ${GZ_SG_CH_SRC})
  set_target_properties(${_t} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
  target_include_directories(${_t} PRIVATE ${GZ_SIGNER_DIR} ${GZ_SIGNER_DIR}/include ${GZ_SIGNER_DIR}/tests
                             ${GZ_ROOT_DIR}/core/lobby/include ${GZ_ROOT_DIR}/tests)
  target_link_libraries(${_t} PRIVATE gazpacho_signing gazpacho_wallet_keys gazpacho_wallet_tx gazpacho_tree
                        gazpacho_channel gazpacho_onion gazpacho_superscalar gazpacho_lobby secp256k1)
  target_compile_options(${_t} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  if(NOT rule EQUAL 0)
    target_compile_definitions(${_t} PRIVATE GZ_CH_RULE_OFF=${rule} GZ_CH_TEST_RULE_OFF_BUILD)
  endif()
  string(REPLACE "test_" "" _n ${_t})
  add_test(NAME ${_n} COMMAND ${_t})
  gz_sg_twin(NAME ${_n} COMMAND ${_t})
endforeach()

# The twins of the signer's tests (gz_sg_twin above): one executable a test target, against the test builds' own
# copies. test_signer_tower is not among them: gazpacho_signer_tower is one library, no lock in it.
get_property(GZ_SG_TWINS GLOBAL PROPERTY GZ_SG_TWIN_TARGETS)
list(REMOVE_DUPLICATES GZ_SG_TWINS)
foreach(t ${GZ_SG_TWINS})
  gz_signer_solo_twin(${t})
endforeach()
