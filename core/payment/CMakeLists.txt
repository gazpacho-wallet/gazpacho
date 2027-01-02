# The payment engine (spec/payment.md; docs/SLICE-2-PLAN.md SL2-C1 to
# SL2-C3b). Built on tentative owner decisions (2026-12-07).
#
#   gazpacho_payment   the payee, the payer and the host's forwarding, on
#                      the channel engines (core/channel). No key, no I/O;
#                      the onion and the randomness are ports, the onion's
#                      bound to core/onion by pay_onion.c (SL2-C4b).

set(GZ_PAY_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set(GZ_PAY_TESTS ${PROJECT_SOURCE_DIR}/tests/payment)
set(GZ_PAY_SOURCES ${GZ_PAY_DIR}/pay_engine.c ${GZ_PAY_DIR}/pay_payee.c ${GZ_PAY_DIR}/pay_payer.c
    ${GZ_PAY_DIR}/pay_forward.c ${GZ_PAY_DIR}/pay_back.c ${GZ_PAY_DIR}/pay_state.c ${GZ_PAY_DIR}/pay_onion.c
    ${GZ_PAY_DIR}/pay_ext.c ${GZ_PAY_DIR}/pay_node.c ${GZ_PAY_DIR}/pay_extpay.c ${GZ_PAY_DIR}/pay_hostpay.c)

add_library(gazpacho_payment STATIC ${GZ_PAY_SOURCES})
set_target_properties(gazpacho_payment PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_payment PUBLIC ${GZ_PAY_DIR}/include)
target_link_libraries(gazpacho_payment PUBLIC gazpacho_channel gazpacho_onion)
target_compile_options(gazpacho_payment PRIVATE ${GZ_NEW_CODE_WARNINGS} -pedantic -Wvla)

# The three-node simulator (payer, host, payee; tests/payment/sim_pay.h):
# one test program per piece, each with its rules switched off in builds of
# their own (gazpacho/payment_rules.h), which assert the loss each rule
# prevents. A rule-off build compiles the sources again; nothing else links
# these objects.
# gz_pay_exe: the program alone, for a test registered in parts (below).
function(gz_pay_exe name src)
  add_executable(${name} ${GZ_PAY_TESTS}/${src})
  target_link_libraries(${name} PRIVATE gazpacho_payment gazpacho_signer gazpacho_signer_test_hold)
  target_include_directories(${name} PRIVATE ${GZ_PAY_TESTS} ${PROJECT_SOURCE_DIR}/tests/channel)
  target_compile_options(${name} PRIVATE ${GZ_NEW_CODE_WARNINGS})
endfunction()
function(gz_pay_test name src)
  gz_pay_exe(${name} ${src})
  add_test(NAME ${name} COMMAND ${name})
  foreach(rule ${ARGN})
    add_executable(${name}_off${rule} ${GZ_PAY_TESTS}/${src} ${GZ_PAY_SOURCES})
    set_target_properties(${name}_off${rule} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
    target_include_directories(${name}_off${rule} PRIVATE ${GZ_PAY_DIR}/include ${GZ_PAY_TESTS}
                               ${PROJECT_SOURCE_DIR}/tests/channel)
    target_link_libraries(${name}_off${rule} PRIVATE gazpacho_channel gazpacho_onion gazpacho_signer gazpacho_signer_test_hold)
    target_compile_definitions(${name}_off${rule} PRIVATE GZ_PAY_RULE_OFF=${rule} GZ_PAY_TEST_RULE_OFF_BUILD)
    target_compile_options(${name}_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
    add_test(NAME ${name}_off${rule} COMMAND ${name}_off${rule})
  endforeach()
endfunction()

gz_pay_test(test_payment_payee test_payment_payee.c 1 2 3 4)
gz_pay_test(test_payment_payer test_payment_payer.c 5 9)
# HH-46 (THREAT-MODEL-2 5.2; payment.md PM-4a): a host and a payee that know an invoice's secret hand it out again
add_test(NAME hostile_hh46_paid_twice COMMAND test_payment_payer hh46)
set_tests_properties(hostile_hh46_paid_twice PROPERTIES LABELS hostile)
gz_pay_test(test_payment_forward test_payment_forward.c 6 7 10)
gz_pay_test(test_payment_back test_payment_back.c 8)
gz_pay_test(test_payment_guard test_payment_guard.c 11)
gz_pay_test(test_payment_states test_payment_states.c 14)
# Claim safety I-1 (CLAIM-SAFETY.md): payers through 3 or more hops still
# reach a member with the claim delay D on the host's delta, at D = 144 and 288
gz_pay_test(test_payment_route test_payment_route.c)
# SL2-E2a: every channel batch through the engine reaches the node's batch port
gz_pay_test(test_payment_batch test_payment_batch.c)
# the kill matrix (SIM-PM-10's payment cells): each node, paid and failed
foreach(node 0 1 2)
  foreach(outcome 0 1)
    add_test(NAME test_payment_back_matrix_${node}_${outcome} COMMAND test_payment_back matrix ${node} ${outcome})
  endforeach()
endforeach()
# D-heldpay-1: a node stopped at each of its actions and started without one of its channels, or both; paid, paid with two
# such starts in a row, failed
foreach(who 0 1 2 3)
  foreach(what 0 1 2)
    add_test(NAME test_payment_back_held_${who}_${what} COMMAND test_payment_back held ${who} ${what})
  endforeach()
endforeach()
# SL2-C4b: payments through the BOLT 4 onion (core/onion), end to end
gz_pay_test(test_payment_onion test_payment_onion.c)
gz_pay_test(test_payment_reuse test_payment_reuse.c 12)
gz_pay_test(test_payment_deadline test_payment_deadline.c 13)
# HH-16e (proposed for THREAT-MODEL-2 5.2; claim safety I-2, fix round 1): no
# payer-chosen expiry makes the host force a member's channel, and no member
# releases after the host's forced-exit date
add_test(NAME hostile_hh16e_payer_forced_close COMMAND test_payment_deadline hh16e)
set_tests_properties(hostile_hh16e_payer_forced_close PROPERTIES LABELS hostile)
# Job invslots (#300's LP-2): a paid or expired invoice's slot taken by a new
# invoice, never a held or open one; 17 and 100 receipts, a late duplicate, a
# restart and a reconnection at every step; 1,000 receipts as a test of its own.
# One entry per part of the default run (test_payment_slots_<part>), read from
# the test's own list (PARTS): in one piece it took up to 36 minutes under
# valgrind. The program fails if one of its parts is missing from that list,
# or if its argument runs no part; with no argument (the mutant runs) it runs
# them all.
gz_pay_exe(test_payment_slots test_payment_slots.c)
file(STRINGS ${GZ_PAY_TESTS}/test_payment_slots.c gz_slots_parts_line REGEX "PARTS\\[\\] = ")
string(REGEX MATCHALL "\"[a-z0-9-]+\"" gz_slots_parts "${gz_slots_parts_line}")
list(LENGTH gz_slots_parts gz_slots_n)
if(gz_slots_n LESS 2)
  message(FATAL_ERROR "tests/payment/test_payment_slots.c: PARTS not found (${gz_slots_n} parts)")
endif()
foreach(p ${gz_slots_parts})
  string(REPLACE "\"" "" arg "${p}")
  string(REPLACE "-" "_" name "${arg}")
  add_test(NAME test_payment_slots_${name} COMMAND test_payment_slots ${arg})
endforeach()
add_test(NAME test_payment_slots_1000 COMMAND test_payment_slots long)
set_tests_properties(test_payment_slots_1000 PROPERTIES LABELS slow TIMEOUT 1500)
# T-B0-5 items 7 to 9 (local-api.md 4.10, B0-4): the idle lock's controller
# (core/lock) over the real engines; the freeze's rule-off build (15) shows the
# release the freeze prevents
# Slice 5 piece 1 (payment.md Part 2): the signed quote and its arithmetic, a
# payment out end to end through both sides' checks to a scripted node; the
# quote is signed with the spec's host test key (signer/tests)
gz_pay_test(test_payment_ext test_payment_ext.c 7 16 17 18 19 20 21 22)
foreach(t test_payment_ext test_payment_ext_off7 test_payment_ext_off16 test_payment_ext_off17 test_payment_ext_off18
          test_payment_ext_off19 test_payment_ext_off20 test_payment_ext_off21 test_payment_ext_off22)
  target_link_libraries(${t} PRIVATE gazpacho_signer_exit_test_keys)
endforeach()
# Slice 5 piece 2 (host-node.md): the host's node port and its rules
# (gazpacho/host_node.h) against the fake node of HN-9 (tests/payment/
# fake_node.c, real BOLT 11 strings through core/superscalar's codec); each
# rule-off build runs with the fake's guard off and asserts the loss
add_library(gazpacho_payment_fake_node STATIC ${GZ_PAY_TESTS}/fake_node.c)
set_target_properties(gazpacho_payment_fake_node PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_include_directories(gazpacho_payment_fake_node PUBLIC ${GZ_PAY_DIR}/include ${GZ_PAY_TESTS})
target_link_libraries(gazpacho_payment_fake_node PUBLIC gazpacho_signer_fake_node_keys gazpacho_superscalar gazpacho_signing
                      secp256k1)
target_compile_options(gazpacho_payment_fake_node PRIVATE ${GZ_NEW_CODE_WARNINGS})
gz_pay_test(test_payment_hnode test_payment_hnode.c 23 24 25 26 27 28 29)
foreach(t test_payment_hnode test_payment_hnode_off23 test_payment_hnode_off24 test_payment_hnode_off25
          test_payment_hnode_off26 test_payment_hnode_off27 test_payment_hnode_off28
          test_payment_hnode_off29)
  target_link_libraries(${t} PRIVATE gazpacho_payment_fake_node)
endforeach()
gz_pay_test(test_payment_lock test_payment_lock.c 15)
target_link_libraries(test_payment_lock PRIVATE gazpacho_lock)
target_link_libraries(test_payment_lock_off15 PRIVATE gazpacho_lock)
# Slice 5 piece 3 (payment.md Part 2, 18 to 25): the engine's payments to and
# from the wider network, end to end in the three-node simulator with the fake
# node behind the host's port; quotes and hold invoices signed with the spec's
# host test key (signer/tests). Each rule-off build runs with the fake's guard
# off and asserts the loss
gz_pay_test(test_payment_extpay test_payment_extpay.c 30 31 32)
# The host pays a member's invoice (payment.md 15a, HP-1 to HP-10): the first
# balance of a member of a real factory. Each part is a test entry of its own.
gz_pay_exe(test_payment_hostpay test_payment_hostpay.c)
# The parts are read from the test's own list (PARTS), as test_payment_slots
# does; `random` runs in shards below.
file(STRINGS ${GZ_PAY_TESTS}/test_payment_hostpay.c gz_hostpay_line REGEX "PARTS\\[\\] = ")
string(REGEX MATCHALL "\"[a-z0-9-]+\"" gz_hostpay_parts "${gz_hostpay_line}")
list(REMOVE_ITEM gz_hostpay_parts "\"random\"")
list(LENGTH gz_hostpay_parts gz_hostpay_n)
if(gz_hostpay_n LESS 2)
  message(FATAL_ERROR "tests/payment/test_payment_hostpay.c: PARTS not found (${gz_hostpay_n} parts)")
endif()
foreach(p ${gz_hostpay_parts})
  string(REPLACE "\"" "" part "${p}")
  add_test(NAME test_payment_hostpay_${part} COMMAND test_payment_hostpay ${part})
endforeach()
# the host as payer in the simulator's random runs: seeded histories, in shards
foreach(shard 0 1 2 3)
  math(EXPR first "1 + ${shard} * 25")
  add_test(NAME test_payment_hostpay_random_${shard} COMMAND test_payment_hostpay random 25 ${first})
endforeach()
foreach(rule 5 33 34 35)
  add_executable(test_payment_hostpay_off${rule} ${GZ_PAY_TESTS}/test_payment_hostpay.c ${GZ_PAY_SOURCES})
  set_target_properties(test_payment_hostpay_off${rule} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
  target_include_directories(test_payment_hostpay_off${rule} PRIVATE ${GZ_PAY_DIR}/include ${GZ_PAY_TESTS}
                             ${PROJECT_SOURCE_DIR}/tests/channel)
  target_link_libraries(test_payment_hostpay_off${rule} PRIVATE gazpacho_channel gazpacho_onion gazpacho_signer gazpacho_signer_test_hold)
  target_compile_definitions(test_payment_hostpay_off${rule} PRIVATE GZ_PAY_RULE_OFF=${rule} GZ_PAY_TEST_RULE_OFF_BUILD)
  target_compile_options(test_payment_hostpay_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME test_payment_hostpay_off${rule} COMMAND test_payment_hostpay_off${rule})
endforeach()
# HH-16, external payer timing (THREAT-MODEL-2 5.2): the engine half, with I-2
# (claim safety part 2): HH-16b at the member's edge, HH-16d and HH-16e
# (proposed), every outcome to the msat
add_test(NAME hostile_hh16_external_timing COMMAND test_payment_extpay hh16)
set_tests_properties(hostile_hh16_external_timing PROPERTIES LABELS hostile)
foreach(t test_payment_extpay test_payment_extpay_off30 test_payment_extpay_off31 test_payment_extpay_off32)
  target_link_libraries(${t} PRIVATE gazpacho_payment_fake_node gazpacho_signer_exit_test_keys)
endforeach()
