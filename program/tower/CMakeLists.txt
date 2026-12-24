# The tower program (docs/design-2026-12/TOWER-BUILD.md TB-P1 to TB-P5):
# its durable store, the Bitcoin Core port, the watch loop, the program, and
# the test client.
find_package(Threads REQUIRED)
add_library(gazpacho_tower_store STATIC twstore.c)
# The program's view of the chain (twview.h): what it saw and what spent the
# watched outpoints, looked up in O(1) by the scheduler.
add_library(gazpacho_tower_view STATIC twview.c)
target_include_directories(gazpacho_tower_view PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gazpacho_tower_view PUBLIC gazpacho_tower)
target_compile_options(gazpacho_tower_view PRIVATE ${GZ_NEW_CODE_WARNINGS})
# The tower's wire over BOLT 8 (TB-S1): the listener's and the member's link.
add_library(gazpacho_tower_link STATIC twlink.c twserve.c)
target_include_directories(gazpacho_tower_link PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gazpacho_tower_link PUBLIC gazpacho_tower gazpacho_net Threads::Threads)
target_compile_options(gazpacho_tower_link PRIVATE ${GZ_NEW_CODE_WARNINGS})
target_include_directories(gazpacho_tower_store PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gazpacho_tower_store PUBLIC gazpacho_tower)
target_compile_options(gazpacho_tower_store PRIVATE ${GZ_NEW_CODE_WARNINGS})

# The program. Two builds: gazpacho-tower (release: refuses root, no spool)
# and gazpacho-tower-test (the spool intake that stands in for the
# member-facing listener of TB-P3, and test_allow_root for root-only test
# machines). json.c is the chain port's strict tokenizer.
foreach(variant release test)
  if(variant STREQUAL "release")
    set(exe gazpacho-tower)
  else()
    set(exe gazpacho-tower-test)
  endif()
  add_executable(${exe} main.c twrpc.c)
  target_include_directories(${exe} PRIVATE ${CMAKE_SOURCE_DIR}/ports/chain)
  target_link_libraries(${exe} PRIVATE gazpacho_tower_store gazpacho_tower_view gazpacho_tower_link gazpacho_chain)
  target_compile_options(${exe} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  if(variant STREQUAL "test")
    target_compile_definitions(${exe} PRIVATE GZ_TOWER_TEST_BUILD=1)
  endif()
endforeach()

add_executable(gz-tower-client client.c twrpc.c)
target_include_directories(gz-tower-client PRIVATE ${CMAKE_SOURCE_DIR}/ports/chain)
target_link_libraries(gz-tower-client PRIVATE gazpacho_tower gazpacho_tower_member gazpacho_tower_link gazpacho_chain)
target_compile_options(gz-tower-client PRIVATE ${GZ_NEW_CODE_WARNINGS})
