# CMake generated Testfile for 
# Source directory: /root/gz/coordmerge/250/wallet/tx
# Build directory: /root/gz/coordmerge/250/build-asan/wallet/tx
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test(wallet_tx_vectors "/root/gz/coordmerge/250/build-asan/wallet/tx/test_tx_vectors")
set_tests_properties(wallet_tx_vectors PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/wallet/tx/CMakeLists.txt;19;add_test;/root/gz/coordmerge/250/wallet/tx/CMakeLists.txt;0;")
add_test(wallet_tx "/root/gz/coordmerge/250/build-asan/wallet/tx/test_tx")
set_tests_properties(wallet_tx PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/wallet/tx/CMakeLists.txt;20;add_test;/root/gz/coordmerge/250/wallet/tx/CMakeLists.txt;0;")
add_test(wallet_tx_funding_port "/root/gz/coordmerge/250/build-asan/wallet/tx/test_tx_funding_port")
set_tests_properties(wallet_tx_funding_port PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/wallet/tx/CMakeLists.txt;26;add_test;/root/gz/coordmerge/250/wallet/tx/CMakeLists.txt;0;")
add_test(wallet_tx_fuzz "/root/gz/coordmerge/250/build-asan/wallet/tx/fuzz_tx_parse" "200000")
set_tests_properties(wallet_tx_fuzz PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/wallet/tx/CMakeLists.txt;37;add_test;/root/gz/coordmerge/250/wallet/tx/CMakeLists.txt;0;")
add_test(wallet_tx_fuzz_refuses_flags "/root/gz/coordmerge/250/build-asan/wallet/tx/fuzz_tx_parse" "-max_total_time=60")
set_tests_properties(wallet_tx_fuzz_refuses_flags PROPERTIES  WILL_FAIL "TRUE" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/wallet/tx/CMakeLists.txt;38;add_test;/root/gz/coordmerge/250/wallet/tx/CMakeLists.txt;0;")
add_test(wallet_tx_header_cxx "/usr/bin/c++" "-std=c++11" "-pedantic-errors" "-Wall" "-Wextra" "-Werror" "-fsyntax-only" "-I/root/gz/coordmerge/250/wallet/tx/include" "-I/root/gz/coordmerge/250/wallet/include" "-I/root/gz/coordmerge/250/core/superscalar/include" "-I/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-src/include" "-I/usr/include" "-I/root/gz/coordmerge/250/wallet/include" "-I/root/gz/coordmerge/250/core/superscalar/include" "-I/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-src/include" "-I/usr/include" "-I/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-src/include" "/root/gz/coordmerge/250/wallet/tx/tests/header_cxx.cpp")
set_tests_properties(wallet_tx_header_cxx PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/wallet/tx/CMakeLists.txt;48;add_test;/root/gz/coordmerge/250/wallet/tx/CMakeLists.txt;0;")
add_test(wallet_tx_faults "/root/gz/coordmerge/250/build-asan/wallet/tx/test_tx_faults")
set_tests_properties(wallet_tx_faults PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/wallet/tx/CMakeLists.txt;62;add_test;/root/gz/coordmerge/250/wallet/tx/CMakeLists.txt;0;")
add_test(wallet_tx_no_io "/usr/bin/python3" "/root/gz/coordmerge/250/wallet/tests/check_no_io.py" "/root/gz/coordmerge/250/build-asan/wallet/tx/libgazpacho_wallet_tx.a" "--also-allow" "secp256k1_schnorrsig_sign32|secp256k1_schnorrsig_verify|gzw_wipe|gzw_ct_equal|gzw_bip86_output_from_master|gzw_bip86_tweaked_keypair")
set_tests_properties(wallet_tx_no_io PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/wallet/tx/CMakeLists.txt;65;add_test;/root/gz/coordmerge/250/wallet/tx/CMakeLists.txt;0;")
add_test(wallet_tx_tool "sh" "/root/gz/coordmerge/250/wallet/tx/tests/test_tool.sh" "/root/gz/coordmerge/250/build-asan/wallet/tx/gz-wallet-tx" "/root/gz/coordmerge/250/build-asan/wallet/tx/tool-test")
set_tests_properties(wallet_tx_tool PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/wallet/tx/CMakeLists.txt;77;add_test;/root/gz/coordmerge/250/wallet/tx/CMakeLists.txt;0;")
add_test(wallet_tx_tool_chain "sh" "/root/gz/coordmerge/250/wallet/tx/tests/test_tool_chain.sh" "/root/gz/coordmerge/250/build-asan/wallet/tx/gz-wallet-tx" "/root/gz/coordmerge/250/build-asan/wallet/tx/tool-chain-test")
set_tests_properties(wallet_tx_tool_chain PROPERTIES  SKIP_RETURN_CODE "77" TIMEOUT "300" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/wallet/tx/CMakeLists.txt;79;add_test;/root/gz/coordmerge/250/wallet/tx/CMakeLists.txt;0;")
