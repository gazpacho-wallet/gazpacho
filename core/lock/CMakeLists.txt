# The idle lock's controller (spec/local-api.md 4.10; B0-4, B0-13): the
# timer, the holds and the lock moment of IL-5, as a pure core the program
# drives on its loop thread. Built on tentative owner decisions (2026-12-07).
#
#   gazpacho_lock  pure core: strict C11, freestanding, no allocation, no I/O,
#                  no writable data, no clock (the caller passes the time);
#                  checked by tools/check-core-isolation.sh (test lock_isolation)
set(GZ_IL_DIR ${CMAKE_CURRENT_SOURCE_DIR})
add_library(gazpacho_lock STATIC ${GZ_IL_DIR}/idle_lock.c)
set_target_properties(gazpacho_lock PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_lock PUBLIC ${GZ_IL_DIR}/include)
target_compile_options(gazpacho_lock PRIVATE ${GZ_NEW_CODE_WARNINGS} ${GZ_CORE_FLAGS})

string(JOIN " " GZ_IL_SCAN_FLAGS ${CMAKE_C_FLAGS} ${CMAKE_C_FLAGS_${GZ_BUILD_TYPE_UPPER}} -std=c11 ${GZ_CORE_FLAGS}
       -I${GZ_IL_DIR}/include)
add_test(NAME lock_isolation
  COMMAND sh ${PROJECT_SOURCE_DIR}/tools/check-core-isolation.sh ${GZ_ISOLATION_MODE}
          $<TARGET_FILE:gazpacho_lock> --sources ${CMAKE_C_COMPILER} ${GZ_IL_SCAN_FLAGS} ${GZ_IL_DIR}/idle_lock.c)

add_executable(test_idle_lock ${PROJECT_SOURCE_DIR}/tests/lock/test_idle_lock.c)
target_link_libraries(test_idle_lock PRIVATE gazpacho_lock)
target_compile_options(test_idle_lock PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME test_idle_lock COMMAND test_idle_lock)
