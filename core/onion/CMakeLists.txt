# The BOLT 4 onion (spec/payment.md PM-6; docs/SLICE-2-PLAN.md SL2-C4b).
# Built on tentative owner decisions (2026-12-07).
#
#   gazpacho_onion   pure core: strict C11, freestanding, no allocation, no
#                    I/O, no writable data; checked by
#                    tools/check-core-isolation.sh (test onion_isolation).
#                    ChaCha20 and HMAC-SHA256 its own, SHA-256 core/signing's,
#                    secp256k1-zkp for the build's ECDH and the blinding.

set(GZ_ONION_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set(GZ_ONION_TESTS ${PROJECT_SOURCE_DIR}/tests/onion)
set(GZ_ONION_SOURCES ${GZ_ONION_DIR}/onion.c)

add_library(gazpacho_onion STATIC ${GZ_ONION_SOURCES})
set_target_properties(gazpacho_onion PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_onion PUBLIC ${GZ_ONION_DIR}/include)
target_link_libraries(gazpacho_onion PUBLIC gazpacho_signing secp256k1)
target_compile_options(gazpacho_onion PRIVATE ${GZ_NEW_CODE_WARNINGS} ${GZ_CORE_FLAGS})

string(JOIN " " GZ_ONION_SCAN_FLAGS ${CMAKE_C_FLAGS} ${CMAKE_C_FLAGS_${GZ_BUILD_TYPE_UPPER}} -std=c11 ${GZ_CORE_FLAGS}
       -I${GZ_ONION_DIR}/include -I${PROJECT_SOURCE_DIR}/core/signing/include -I${PROJECT_SOURCE_DIR}/core/tree/include
       -I${PROJECT_SOURCE_DIR}/core/gazpacho/include -I${secp256k1-zkp_SOURCE_DIR}/include)
add_test(NAME onion_isolation
  COMMAND sh ${PROJECT_SOURCE_DIR}/tools/check-core-isolation.sh ${GZ_ISOLATION_MODE}
          --allow ${PROJECT_SOURCE_DIR}/tools/onion-allowed-calls.txt
          $<TARGET_FILE:gazpacho_onion> --sources ${CMAKE_C_COMPILER} ${GZ_ONION_SCAN_FLAGS} ${GZ_ONION_SOURCES})

# BOLT 4's test vector (bolt04/onion-test.json), RFC 4231's HMAC vectors,
# ChaCha20 against OpenSSL's, the payload's BOLT 1 rules. Each rule of
# gazpacho/onion_rules.h switched off in a build of its own shows what it
# stops.
add_executable(test_onion ${GZ_ONION_TESTS}/test_onion.c)
target_link_libraries(test_onion PRIVATE gazpacho_onion OpenSSL::Crypto)
target_compile_options(test_onion PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME onion COMMAND test_onion)
foreach(rule 1 2 3 4)
  add_executable(test_onion_off${rule} ${GZ_ONION_TESTS}/test_onion.c ${GZ_ONION_SOURCES})
  set_target_properties(test_onion_off${rule} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
  target_include_directories(test_onion_off${rule} PRIVATE ${GZ_ONION_DIR}/include)
  target_link_libraries(test_onion_off${rule} PRIVATE gazpacho_signing secp256k1 OpenSSL::Crypto)
  target_compile_definitions(test_onion_off${rule} PRIVATE GZ_ONION_RULE_OFF=${rule} GZ_ONION_TEST_RULE_OFF_BUILD)
  target_compile_options(test_onion_off${rule} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME onion_off${rule} COMMAND test_onion_off${rule})
endforeach()

# The differential (gate B0-9, row 247): random onions built and peeled by
# this code and by Electrum's (vendored in tests/onion/electrum, pinned by
# hash), compared byte for byte both ways, with tampered and crafted packets
# and the hop payload's TLV reader and writer. onion_diff is the short run
# (a fixed seed); deep-checks runs a long one with a fresh seed nightly.
add_executable(onion_diff_tool ${GZ_ONION_TESTS}/onion_diff_tool.c)
# The test node key's ECDH is made under signer/tests (the signer boundary).
target_link_libraries(onion_diff_tool PRIVATE gazpacho_onion gazpacho_signer_onion_test_ecdh)
target_compile_options(onion_diff_tool PRIVATE ${GZ_NEW_CODE_WARNINGS})
if(Python3_FOUND)
  add_test(NAME onion_diff
    COMMAND ${Python3_EXECUTABLE} -I ${GZ_ONION_TESTS}/onion_diff.py $<TARGET_FILE:onion_diff_tool>
            --seed 247 --cases 24 --tlv 2000)
  set_tests_properties(onion_diff PROPERTIES LABELS "onion")
endif()
