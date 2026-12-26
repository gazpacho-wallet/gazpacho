# The Electrum-protocol backend of the chain port, its stream transport and
# its tests. Added from ports/chain/CMakeLists.txt (add_subdirectory), which
# provides gazpacho_chain, GZ_CHAIN_WARNINGS, CURL_FOUND and GZ_CHAIN_TESTS.

add_library(gazpacho_chain_electrum STATIC electrum.c electrum_parse.c)
target_include_directories(gazpacho_chain_electrum PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(gazpacho_chain_electrum PUBLIC gazpacho_chain OpenSSL::Crypto)
target_compile_options(gazpacho_chain_electrum PRIVATE ${GZ_CHAIN_WARNINGS})

# The TCP/TLS stream over libcurl (the HTTPS transport's library and TLS).
if(CURL_FOUND)
  add_library(gazpacho_chain_electrum_curl STATIC stream_curl.c)
  target_link_libraries(gazpacho_chain_electrum_curl PUBLIC gazpacho_chain_electrum gazpacho_chain_curl CURL::libcurl
                        Threads::Threads)
  target_compile_options(gazpacho_chain_electrum_curl PRIVATE ${GZ_CHAIN_WARNINGS})
endif()

if(GZ_CHAIN_TESTS)
  # A scripted fake Electrum server behind gz_stream, in the test process:
  # no network. Hostile cases first (README.md, "Tests").
  add_library(gazpacho_chain_electrum_fake STATIC tests/fake_electrum.c)
  target_link_libraries(gazpacho_chain_electrum_fake PUBLIC gazpacho_chain_electrum)
  target_compile_options(gazpacho_chain_electrum_fake PRIVATE ${GZ_CHAIN_WARNINGS})

  add_executable(chain_test_electrum tests/test_electrum.c)
  target_link_libraries(chain_test_electrum PRIVATE gazpacho_chain_electrum_fake)
  target_compile_options(chain_test_electrum PRIVATE ${GZ_CHAIN_WARNINGS})
  add_test(NAME chain_electrum COMMAND chain_test_electrum)
  # The same binary's lying, stalling and refused servers as a case of the
  # hostile suite (tests/hostile/ctest-manifest.json lists it).
  add_test(NAME hostile_electrum_servers COMMAND chain_test_electrum hostile)
  set_tests_properties(hostile_electrum_servers PROPERTIES LABELS "hostile" TIMEOUT 300)

  # Live: the real backend over the real libcurl stream (TLS) against a
  # small Electrum-protocol server on 127.0.0.1 in front of a Bitcoin Core
  # regtest node (GZ_BITCOIN_BIN); the server then lies one way at a time.
  # Skipped (77) without GZ_BITCOIN_BIN or the openssl command.
  find_package(Python3 COMPONENTS Interpreter)
  if(CURL_FOUND AND Python3_Interpreter_FOUND)
    add_executable(chain_live_electrum tests/live_electrum.c)
    target_link_libraries(chain_live_electrum PRIVATE gazpacho_chain_electrum_curl)
    target_compile_options(chain_live_electrum PRIVATE ${GZ_CHAIN_WARNINGS})
    add_test(NAME chain_electrum_live
      COMMAND ${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tests/electrum_regtest.py
              $<TARGET_FILE:chain_live_electrum> ${CMAKE_CURRENT_BINARY_DIR}/electrum-live)
    set_tests_properties(chain_electrum_live PROPERTIES LABELS "slow" TIMEOUT 300 SKIP_RETURN_CODE 77)
  endif()

  # The reply parser against arbitrary bytes (the project's fuzz pattern:
  # a plain driver as a CTest test, libFuzzer with -DGZ_LIBFUZZER=ON).
  if(GZ_LIBFUZZER)
    add_executable(fuzz_electrum_parse tests/fuzz_electrum_parse.c)
    target_link_options(fuzz_electrum_parse PRIVATE -fsanitize=fuzzer)
  else()
    add_executable(fuzz_electrum_parse tests/fuzz_electrum_parse.c ../tests/fuzz_main.c)
    add_test(NAME chain_fuzz_electrum COMMAND fuzz_electrum_parse 200000)
  endif()
  target_link_libraries(fuzz_electrum_parse PRIVATE gazpacho_chain_electrum)
  target_compile_options(fuzz_electrum_parse PRIVATE ${GZ_CHAIN_WARNINGS})
endif()
