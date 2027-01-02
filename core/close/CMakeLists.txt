# The cooperative close (spec/close.md draft 3): the close transaction, the
# pause check's messages, the close profile of round_propose and the
# member's checks C40.
#
#   gazpacho_close  pure core: strict C11, freestanding, no allocation, no
#                   I/O, no writable data, no signing (signatures are only
#                   verified, through the caller's hook); checked by
#                   tools/check-core-isolation.sh (test close_isolation)

set(GZ_CLOSE_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set(GZ_CLOSE_SOURCES ${GZ_CLOSE_DIR}/close.c ${GZ_CLOSE_DIR}/close_member.c)

add_library(gazpacho_close STATIC ${GZ_CLOSE_SOURCES})
set_target_properties(gazpacho_close PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_close PUBLIC ${GZ_CLOSE_DIR}/include)
target_link_libraries(gazpacho_close PUBLIC gazpacho_core gazpacho_tree_pick gazpacho_signing)
target_compile_options(gazpacho_close PRIVATE ${GZ_NEW_CODE_WARNINGS} ${GZ_CORE_FLAGS})

string(JOIN " " GZ_CLOSE_SCAN_FLAGS ${CMAKE_C_FLAGS} ${CMAKE_C_FLAGS_${GZ_BUILD_TYPE_UPPER}} -std=c11 ${GZ_CORE_FLAGS}
       -I${GZ_CLOSE_DIR}/include -I${PROJECT_SOURCE_DIR}/core/gazpacho/include -I${PROJECT_SOURCE_DIR}/core/tree/include
       -I${PROJECT_SOURCE_DIR}/core/signing/include)
add_test(NAME close_isolation
  COMMAND sh ${PROJECT_SOURCE_DIR}/tools/check-core-isolation.sh ${GZ_ISOLATION_MODE}
          --allow ${PROJECT_SOURCE_DIR}/tools/close-allowed-calls.txt
          $<TARGET_FILE:gazpacho_close> --sources ${CMAKE_C_COMPILER} ${GZ_CLOSE_SCAN_FLAGS} ${GZ_CLOSE_SOURCES})

# Section 3, the codecs and C40 (T-CL-2, -15, -16, -17, the check halves of
# -1, -5 and -18; V-CL-1 to V-CL-6), with test keys.
add_executable(test_close ${PROJECT_SOURCE_DIR}/tests/close/test_close.c)
target_link_libraries(test_close PRIVATE gazpacho_close gazpacho_tree secp256k1)
target_compile_options(test_close PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME close_lib COMMAND test_close)
# spec/safety-rule.md 3b and 3b.1: the register compiled without AX-21, the withheld co-signed close (GZ_AX_TEST_DROP,
# a test build only): C40 refuses the honest close first. The register's object comes before the libraries.
add_executable(test_close_ax_drop21 ${PROJECT_SOURCE_DIR}/tests/close/test_close.c ${PROJECT_SOURCE_DIR}/core/gazpacho/autospend.c)
target_link_libraries(test_close_ax_drop21 PRIVATE gazpacho_close gazpacho_tree secp256k1)
target_compile_options(test_close_ax_drop21 PRIVATE ${GZ_NEW_CODE_WARNINGS})
target_compile_definitions(test_close_ax_drop21 PRIVATE GZ_AX_TEST_DROP=21)
add_test(NAME ax_drop_close_21 COMMAND test_close_ax_drop21)

# The member's side after its checks (6.1, 6.6, 7, 8): the answer and the pause, the approval, the
# held close's broadcast and watches, burial and Dead, the replay.
add_executable(test_close_member ${PROJECT_SOURCE_DIR}/tests/close/test_close_member.c)
target_link_libraries(test_close_member PRIVATE gazpacho_close gazpacho_tree secp256k1)
target_compile_options(test_close_member PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME close_member COMMAND test_close_member)
