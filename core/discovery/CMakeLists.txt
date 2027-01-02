# Discovery, piece 1 (spec/discovery.md 5 and 9; docs/full-scope/07-discovery.md
# 13, design C row): the lobby listing, its withdrawal and the coin anchor, and
# the reader that decides which listings are shown. Piece 2 (3, 6.1, 6.3 to
# 6.5, 14): bit 449 and the native queries, kinds 129 to 135, host and asker
# (gazpacho/query.h).
#
#   gazpacho_discovery   pure core: strict C11, freestanding, no allocation, no
#                        I/O; the terms and SHA-256 are core/tree's; chain
#                        facts come through a port, and it signs nothing: a
#                        builder takes the signature as an input and verifies
#                        it (gazpacho/listing.h)
set(GZ_DISC_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set(GZ_DISC_TESTS ${PROJECT_SOURCE_DIR}/tests/discovery)
set(GZ_DISC_SOURCES ${GZ_DISC_DIR}/listing.c ${GZ_DISC_DIR}/reader.c ${GZ_DISC_DIR}/query.c)

add_library(gazpacho_discovery STATIC ${GZ_DISC_SOURCES})
set_target_properties(gazpacho_discovery PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_discovery PUBLIC ${GZ_DISC_DIR}/include)
target_link_libraries(gazpacho_discovery PUBLIC gazpacho_tree_pick)
target_compile_options(gazpacho_discovery PRIVATE ${GZ_NEW_CODE_WARNINGS} ${GZ_CORE_FLAGS})

# The isolation check, as the lobby's: the library with the core/tree sources
# it calls in one archive, so its calls into them are calls inside it.
add_library(gazpacho_discovery_isolation STATIC ${GZ_DISC_SOURCES} ${GZ_LOBBY_TREE_SOURCES})
set_target_properties(gazpacho_discovery_isolation PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_discovery_isolation PRIVATE ${GZ_DISC_DIR}/include
                           ${PROJECT_SOURCE_DIR}/core/tree/include ${PROJECT_SOURCE_DIR}/core/gazpacho/include)
target_compile_options(gazpacho_discovery_isolation PRIVATE ${GZ_NEW_CODE_WARNINGS} ${GZ_CORE_FLAGS})
string(JOIN " " GZ_DISC_SCAN_FLAGS ${GZ_CORE_SCAN_FLAGS} -I${GZ_DISC_DIR}/include
       -I${PROJECT_SOURCE_DIR}/core/tree/include)
add_test(NAME discovery_isolation
  COMMAND sh ${PROJECT_SOURCE_DIR}/tools/check-core-isolation.sh ${GZ_ISOLATION_MODE}
          $<TARGET_FILE:gazpacho_discovery_isolation> --sources ${CMAKE_C_COMPILER} ${GZ_DISC_SCAN_FLAGS} ${GZ_DISC_SOURCES})

# The vectors and the reader's rules, with real signatures by the test keys,
# all of them made by tools/disc-vectors.py (tests/discovery/disc_sigs.h): the
# test signs nothing and uses secp256k1-zkp for verifying and public-key
# arithmetic only. A chain table. No network.
add_executable(test_disc_listing ${GZ_DISC_TESTS}/test_listing.c)
target_link_libraries(test_disc_listing PRIVATE gazpacho_discovery gazpacho_tree_import secp256k1)
target_include_directories(test_disc_listing PRIVATE ${secp256k1-zkp_SOURCE_DIR}/include)
target_compile_options(test_disc_listing PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME disc_listing COMMAND test_disc_listing)
# Every key and signature of disc_sigs.h recomputed, independently of the C code.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_FOUND)
  add_test(NAME disc_sigs_check
    COMMAND ${Python3_EXECUTABLE} -I ${PROJECT_SOURCE_DIR}/tools/disc-vectors.py --check ${GZ_DISC_TESTS}/disc_sigs.h)
endif()
if(GZ_MEMCHECK)
  add_test(NAME valgrind_disc_listing COMMAND ${GZ_MEMCHECK} $<TARGET_FILE:test_disc_listing>)
endif()

# Piece 2, the queries (kinds 129 to 135, H1 to H6, Q1 to Q5, DQ2): vector D5,
# the host's budgets and the asker's rules, hostile first. Signatures from
# disc_sigs.h as above. No network: the two sides talk through buffers.
add_executable(test_disc_query ${GZ_DISC_TESTS}/test_query.c)
target_link_libraries(test_disc_query PRIVATE gazpacho_discovery gazpacho_tree_import secp256k1)
target_include_directories(test_disc_query PRIVATE ${secp256k1-zkp_SOURCE_DIR}/include)
target_compile_options(test_disc_query PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME disc_query COMMAND test_disc_query)
if(GZ_MEMCHECK)
  add_test(NAME valgrind_disc_query COMMAND ${GZ_MEMCHECK} $<TARGET_FILE:test_disc_query>)
endif()

# The decoders and the reader under hostile bytes (section 21: "Decoders are
# generated from the tables and fuzzed"), as the lobby's fuzz targets: a plain
# driver of mutated seeds and a CTest test normally; with GZ_LIBFUZZER, linked
# with libFuzzer (seeds in fuzz/corpus/disc_listing).
if(GZ_LIBFUZZER)
  add_executable(fuzz_disc_listing ${GZ_DISC_TESTS}/fuzz_listing.c)
  target_link_options(fuzz_disc_listing PRIVATE -fsanitize=fuzzer)
else()
  add_executable(fuzz_disc_listing ${GZ_DISC_TESTS}/fuzz_listing.c ${GZ_DISC_TESTS}/fuzz_listing_main.c)
  add_test(NAME disc_listing_fuzz COMMAND fuzz_disc_listing 200000 1)
endif()
target_link_libraries(fuzz_disc_listing PRIVATE gazpacho_discovery)
target_compile_options(fuzz_disc_listing PRIVATE ${GZ_NEW_CODE_WARNINGS})

# Piece 2's decoders and both sides of a query under hostile bytes (seeds in
# fuzz/corpus/disc_query).
if(GZ_LIBFUZZER)
  add_executable(fuzz_disc_query ${GZ_DISC_TESTS}/fuzz_query.c)
  target_link_options(fuzz_disc_query PRIVATE -fsanitize=fuzzer)
else()
  add_executable(fuzz_disc_query ${GZ_DISC_TESTS}/fuzz_query.c ${GZ_DISC_TESTS}/fuzz_listing_main.c)
  add_test(NAME disc_query_fuzz COMMAND fuzz_disc_query 200000 1)
endif()
target_link_libraries(fuzz_disc_query PRIVATE gazpacho_discovery)
target_compile_options(fuzz_disc_query PRIVATE ${GZ_NEW_CODE_WARNINGS})
