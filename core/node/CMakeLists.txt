# The composite node (docs/notes/composite-node.md). Strict C11, freestanding,
# with the core's flags: the isolation check covers it like any core library
# (its tests are registered in the top-level CMakeLists.txt).
#
#   gazpacho_node       release: the node part alone (the lobby comes in P4.2)
#   gazpacho_node_test  GZ_TEST_KINDS: the test engine (the old placeholder
#                       ping, areas 0x7e57 and 0x7e58) and the slot stand-in
set(GZ_NODE_SOURCES
  ${CMAKE_CURRENT_SOURCE_DIR}/composite.c
  ${CMAKE_CURRENT_SOURCE_DIR}/handoff.c
  ${CMAKE_CURRENT_SOURCE_DIR}/route.c
  ${CMAKE_CURRENT_SOURCE_DIR}/timers.c
  ${CMAKE_CURRENT_SOURCE_DIR}/watches.c
  ${CMAKE_CURRENT_SOURCE_DIR}/nodepart.c
  ${CMAKE_CURRENT_SOURCE_DIR}/test_engine.c
  ${CMAKE_CURRENT_SOURCE_DIR}/test_slot.c
  ${CMAKE_CURRENT_SOURCE_DIR}/lobbyslot.c
  ${CMAKE_CURRENT_SOURCE_DIR}/discovery.c
  ${CMAKE_CURRENT_SOURCE_DIR}/signslot.c
  ${CMAKE_CURRENT_SOURCE_DIR}/fundslot.c
  ${CMAKE_CURRENT_SOURCE_DIR}/exitslot.c
  ${CMAKE_CURRENT_SOURCE_DIR}/closeslot.c
  ${CMAKE_CURRENT_SOURCE_DIR}/recslot.c
  ${CMAKE_CURRENT_SOURCE_DIR}/view.c ${CMAKE_CURRENT_SOURCE_DIR}/api.c ${CMAKE_CURRENT_SOURCE_DIR}/activity.c
  ${CMAKE_CURRENT_SOURCE_DIR}/zbgate.c
  ${CMAKE_CURRENT_SOURCE_DIR}/chanpart.c
  ${CMAKE_CURRENT_SOURCE_DIR}/leave.c
  ${CMAKE_CURRENT_SOURCE_DIR}/chanterms.c
  ${CMAKE_CURRENT_SOURCE_DIR}/verstart.c
  PARENT_SCOPE)
set(GZ_NODE_SOURCES_HERE
  composite.c handoff.c route.c timers.c watches.c nodepart.c test_engine.c test_slot.c lobbyslot.c signslot.c fundslot.c view.c
  api.c discovery.c exitslot.c closeslot.c recslot.c activity.c zbgate.c chanpart.c leave.c chanterms.c verstart.c)

foreach(variant release test)
  if(variant STREQUAL "release")
    set(lib gazpacho_node)
  else()
    set(lib gazpacho_node_test)
  endif()
  add_library(${lib} STATIC ${GZ_NODE_SOURCES_HERE})
  set_target_properties(${lib} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  target_include_directories(${lib} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
                                    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_link_libraries(${lib} PUBLIC gazpacho_core gazpacho_lobby gazpacho_signing gazpacho_funding_pick gazpacho_tree_pick gazpacho_exit
                                      gazpacho_close gazpacho_channel gazpacho_payment gazpacho_lock)
  target_compile_options(${lib} PRIVATE ${GZ_NEW_CODE_WARNINGS} ${GZ_CORE_FLAGS})
  if(variant STREQUAL "test")
    target_compile_definitions(${lib} PRIVATE GZ_TEST_KINDS)
  endif()
endforeach()

# Row 234's rule switched off (gazpacho/channel_rules.h, rule 28), for the
# program's test build gazpacho-test-off28 alone (program_composite_off28).
add_library(gazpacho_node_test_off28 STATIC ${GZ_NODE_SOURCES_HERE})
set_target_properties(gazpacho_node_test_off28 PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_node_test_off28 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
                                                   PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gazpacho_node_test_off28 PUBLIC gazpacho_core gazpacho_lobby gazpacho_signing gazpacho_funding_pick
                                                      gazpacho_tree_pick gazpacho_exit gazpacho_close gazpacho_channel
                                                      gazpacho_payment gazpacho_lock)
target_compile_options(gazpacho_node_test_off28 PRIVATE ${GZ_NEW_CODE_WARNINGS} ${GZ_CORE_FLAGS})
target_compile_definitions(gazpacho_node_test_off28 PRIVATE GZ_TEST_KINDS GZ_CH_RULE_OFF=28 GZ_CH_TEST_RULE_OFF_BUILD)

# The solo tree's channel (channel.md CN-1a; chanterms.c GZ_CT_SOLO), for the test test_node_solo alone: the test
# library with the solo rebuild switched on. No installed program links it: every product refuses a solo-tree
# factory's channel ("solo_not_loaded"); only the test builds' own program (gazpacho-test-solo) is built on it.
add_library(gazpacho_node_test_solo STATIC ${GZ_NODE_SOURCES_HERE})
set_target_properties(gazpacho_node_test_solo PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_node_test_solo PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
                                                  PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gazpacho_node_test_solo PUBLIC gazpacho_core gazpacho_lobby gazpacho_signing gazpacho_funding_pick
                                                     gazpacho_tree_pick gazpacho_exit gazpacho_close gazpacho_channel
                                                     gazpacho_payment gazpacho_lock)
target_compile_options(gazpacho_node_test_solo PRIVATE ${GZ_NEW_CODE_WARNINGS} ${GZ_CORE_FLAGS})
target_compile_definitions(gazpacho_node_test_solo PRIVATE GZ_TEST_KINDS GZ_CT_SOLO=1)
# The switch (docs/design-2026-12/SOLO-SWITCHES.md 7, step 7; D-switch1-3 (b)): this library is the test builds' node
# of the solo tree. It is compiled against the test builds' own copies (gz_solo_copies: gazpacho_tree_solo and
# gazpacho_funding_solo, so GZ_SOLO_TEST_BUILD), under which its host proposes the solo tree at R_S(root), its member
# takes no other new design-2 proposal, and the one shared rebuild has its solo branch (signslot.c). Whatever links
# it is marked with gz_solo_copies too, or it does not link: gz_tree_solo_propose is in no other library.
gz_solo_copies(gazpacho_node_test_solo)

# For the isolation check: the core and the node in one archive each, so that
# the node's calls into the core are calls inside the library.
foreach(variant release test)
  set(lib gazpacho_node_isolation_${variant})
  add_library(${lib} STATIC ${GZ_NODE_SOURCES_HERE}
              ${CMAKE_SOURCE_DIR}/core/gazpacho/action.c ${CMAKE_SOURCE_DIR}/core/gazpacho/runner.c
              ${CMAKE_SOURCE_DIR}/core/gazpacho/envelope.c ${CMAKE_SOURCE_DIR}/core/gazpacho/explain.c
              ${CMAKE_SOURCE_DIR}/core/gazpacho/sparse.c ${CMAKE_SOURCE_DIR}/core/gazpacho/autospend.c
              ${CMAKE_SOURCE_DIR}/core/lobby/act.c ${CMAKE_SOURCE_DIR}/core/lobby/fit.c
              ${CMAKE_SOURCE_DIR}/core/lobby/host.c ${CMAKE_SOURCE_DIR}/core/lobby/member.c
              ${CMAKE_SOURCE_DIR}/core/lobby/wire.c
              ${CMAKE_SOURCE_DIR}/core/tree/sha256.c ${CMAKE_SOURCE_DIR}/core/tree/terms.c
              ${CMAKE_SOURCE_DIR}/core/tree/shape.c ${CMAKE_SOURCE_DIR}/core/tree/model.c
              ${CMAKE_SOURCE_DIR}/core/tree/checks.c ${CMAKE_SOURCE_DIR}/core/tree/exit.c
              ${CMAKE_SOURCE_DIR}/core/tree/payout.c ${CMAKE_SOURCE_DIR}/core/tree/propose.c
              ${CMAKE_SOURCE_DIR}/core/tree/gate.c ${CMAKE_SOURCE_DIR}/core/tree/crosscheck.c
              ${CMAKE_SOURCE_DIR}/core/tree/solo.c
              ${CMAKE_SOURCE_DIR}/core/funding/setaside.c ${CMAKE_SOURCE_DIR}/core/funding/txsize.c
              ${CMAKE_SOURCE_DIR}/core/funding/funding.c
              ${CMAKE_SOURCE_DIR}/core/signing/signing.c ${CMAKE_SOURCE_DIR}/core/signing/sign_tx.c
              ${CMAKE_SOURCE_DIR}/core/signing/round_msg.c
              ${CMAKE_SOURCE_DIR}/core/exit/exit_engine.c ${CMAKE_SOURCE_DIR}/core/exit/exit_cycle.c
              ${CMAKE_SOURCE_DIR}/core/exit/exit_request.c ${CMAKE_SOURCE_DIR}/core/exit/exit_drain.c
              ${CMAKE_SOURCE_DIR}/core/exit/exit_force.c ${CMAKE_SOURCE_DIR}/core/exit/exit_solo.c
              ${CMAKE_SOURCE_DIR}/core/exit/exit_hostrec.c
              ${CMAKE_SOURCE_DIR}/core/exit/exit_tdl.c ${CMAKE_SOURCE_DIR}/core/channel/chan_hostpub.c
              ${CMAKE_SOURCE_DIR}/core/funding/funding.c ${CMAKE_SOURCE_DIR}/core/funding/txsize.c
              ${CMAKE_SOURCE_DIR}/core/channel/chan_tx.c ${CMAKE_SOURCE_DIR}/core/channel/chan_script.c
              ${CMAKE_SOURCE_DIR}/core/channel/chan_commit.c ${CMAKE_SOURCE_DIR}/core/channel/chan_htlc.c
              ${CMAKE_SOURCE_DIR}/core/channel/chan_engine.c ${CMAKE_SOURCE_DIR}/core/channel/chan_watch.c
              ${CMAKE_SOURCE_DIR}/core/channel/chan_penalty.c ${CMAKE_SOURCE_DIR}/core/channel/chan_pfile.c
              ${CMAKE_SOURCE_DIR}/core/channel/chan_rungs.c ${CMAKE_SOURCE_DIR}/core/channel/chan_claim.c
              ${CMAKE_SOURCE_DIR}/core/close/close.c ${CMAKE_SOURCE_DIR}/core/close/close_member.c

              ${CMAKE_SOURCE_DIR}/core/payment/pay_engine.c ${CMAKE_SOURCE_DIR}/core/payment/pay_payee.c
              ${CMAKE_SOURCE_DIR}/core/payment/pay_payer.c ${CMAKE_SOURCE_DIR}/core/payment/pay_forward.c
              ${CMAKE_SOURCE_DIR}/core/payment/pay_back.c ${CMAKE_SOURCE_DIR}/core/payment/pay_state.c
              ${CMAKE_SOURCE_DIR}/core/payment/pay_onion.c ${CMAKE_SOURCE_DIR}/core/onion/onion.c
              ${CMAKE_SOURCE_DIR}/core/payment/pay_extpay.c ${CMAKE_SOURCE_DIR}/core/payment/pay_hostpay.c ${CMAKE_SOURCE_DIR}/core/payment/pay_ext.c
              ${CMAKE_SOURCE_DIR}/core/payment/pay_node.c
              ${CMAKE_SOURCE_DIR}/core/lock/idle_lock.c)
  set_target_properties(${lib} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
  target_include_directories(${lib} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR}
                                            ${CMAKE_SOURCE_DIR}/core/gazpacho/include
                                            ${CMAKE_SOURCE_DIR}/core/lobby/include
                                            ${CMAKE_SOURCE_DIR}/core/tree/include
                                            ${CMAKE_SOURCE_DIR}/core/funding/include
                                            ${CMAKE_SOURCE_DIR}/core/signing/include
                                            ${CMAKE_SOURCE_DIR}/core/funding/include
                                            ${CMAKE_SOURCE_DIR}/core/channel/include
                                            ${CMAKE_SOURCE_DIR}/core/payment/include
                                            ${CMAKE_SOURCE_DIR}/core/onion/include
                                            ${CMAKE_SOURCE_DIR}/core/exit/include
                                            ${CMAKE_SOURCE_DIR}/core/close/include
                                            ${CMAKE_SOURCE_DIR}/core/lock/include
                                            ${secp256k1-zkp_SOURCE_DIR}/include)
  target_compile_options(${lib} PRIVATE ${GZ_NEW_CODE_WARNINGS} ${GZ_CORE_FLAGS})
  if(variant STREQUAL "test")
    target_compile_definitions(${lib} PRIVATE GZ_TEST_KINDS)
  endif()
endforeach()
