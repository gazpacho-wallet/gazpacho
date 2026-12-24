# The own-node backend of the chain port (Bitcoin Core over JSON-RPC), its
# libcurl transport and its tests. Added from ports/chain/CMakeLists.txt
# (add_subdirectory), which provides gazpacho_chain, GZ_CHAIN_WARNINGS,
# CURL_FOUND and GZ_CHAIN_TESTS.

add_library(gazpacho_chain_ownnode STATIC ownnode.c ownnode_parse.c)
target_include_directories(gazpacho_chain_ownnode PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(gazpacho_chain_ownnode PUBLIC gazpacho_chain OpenSSL::Crypto)
target_compile_options(gazpacho_chain_ownnode PRIVATE ${GZ_CHAIN_WARNINGS})

if(CURL_FOUND)
  add_library(gazpacho_chain_ownnode_curl STATIC rpc_curl.c)
  target_link_libraries(gazpacho_chain_ownnode_curl PUBLIC gazpacho_chain_ownnode CURL::libcurl)
  target_compile_options(gazpacho_chain_ownnode_curl PRIVATE ${GZ_CHAIN_WARNINGS})
endif()

if(GZ_CHAIN_TESTS)
  # A scripted fake Bitcoin Core behind gz_rpc_transport, in the test
  # process: a made-up regtest chain, no network. Hostile cases first.
  add_library(gazpacho_chain_ownnode_fake STATIC tests/fake_node.c)
  target_link_libraries(gazpacho_chain_ownnode_fake PUBLIC gazpacho_chain_ownnode)
  target_compile_options(gazpacho_chain_ownnode_fake PRIVATE ${GZ_CHAIN_WARNINGS})

  add_executable(chain_test_ownnode tests/test_ownnode.c)
  target_link_libraries(chain_test_ownnode PRIVATE gazpacho_chain_ownnode_fake)
  target_compile_options(chain_test_ownnode PRIVATE ${GZ_CHAIN_WARNINGS})
  add_test(NAME chain_ownnode COMMAND chain_test_ownnode)

  # The chain changing under one port call: a reorganisation or a block
  # landing before each request in turn, then a seeded property run.
  add_executable(chain_test_ownnode_reorg tests/test_ownnode_reorg.c)
  target_link_libraries(chain_test_ownnode_reorg PRIVATE gazpacho_chain_ownnode_fake)
  target_compile_options(chain_test_ownnode_reorg PRIVATE ${GZ_CHAIN_WARNINGS})
  add_test(NAME chain_ownnode_reorg COMMAND chain_test_ownnode_reorg)
  set_tests_properties(chain_ownnode_reorg PROPERTIES TIMEOUT 900)

  # The reply parsers and the block reader against arbitrary bytes (the
  # project's fuzz pattern: a plain driver as a CTest test, libFuzzer with
  # -DGZ_LIBFUZZER=ON).
  if(GZ_LIBFUZZER)
    add_executable(fuzz_ownnode_parse tests/fuzz_ownnode_parse.c)
    target_link_options(fuzz_ownnode_parse PRIVATE -fsanitize=fuzzer)
  else()
    add_executable(fuzz_ownnode_parse tests/fuzz_ownnode_parse.c ../tests/fuzz_main.c)
    add_test(NAME chain_fuzz_ownnode COMMAND fuzz_ownnode_parse 200000)
  endif()
  target_link_libraries(fuzz_ownnode_parse PRIVATE gazpacho_chain_ownnode)
  target_compile_options(fuzz_ownnode_parse PRIVATE ${GZ_CHAIN_WARNINGS})

  if(CURL_FOUND)
    # The regtest test: a real bitcoind (GZ_BITCOIN_BIN), started and stopped
    # by the script, driven through the real libcurl transport by a small
    # probe. Skipped (77) without GZ_BITCOIN_BIN.
    add_executable(ownnode_probe tests/ownnode_probe.c)
    target_link_libraries(ownnode_probe PRIVATE gazpacho_chain_ownnode_curl)
    target_compile_options(ownnode_probe PRIVATE ${GZ_CHAIN_WARNINGS})
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_FOUND)
      add_test(NAME chain_ownnode_regtest
        COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/ownnode_regtest.py
                $<TARGET_FILE:ownnode_probe> ${CMAKE_CURRENT_BINARY_DIR}/ownnode_regtest)
      set_tests_properties(chain_ownnode_regtest PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
      # A reorganisation made by the probe before each request of a call:
      # several hundred cases, each a new probe process and up to 6 blocks.
      add_test(NAME chain_ownnode_reorg_regtest
        COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/ownnode_regtest.py
                $<TARGET_FILE:ownnode_probe> ${CMAKE_CURRENT_BINARY_DIR}/ownnode_reorg_regtest reorg)
      set_tests_properties(chain_ownnode_reorg_regtest PROPERTIES TIMEOUT 2400 SKIP_RETURN_CODE 77)
    endif()
  endif()
endif()
