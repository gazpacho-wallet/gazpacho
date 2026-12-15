# CMake generated Testfile for 
# Source directory: /root/gz/coordmerge/250/wallet
# Build directory: /root/gz/coordmerge/250/build-rel/wallet
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test(wallet_vectors "/root/gz/coordmerge/250/build-rel/wallet/test_wallet_vectors")
set_tests_properties(wallet_vectors PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/wallet/CMakeLists.txt;44;add_test;/root/gz/coordmerge/250/wallet/CMakeLists.txt;0;")
add_test(wallet_keys "/root/gz/coordmerge/250/build-rel/wallet/test_wallet_keys")
set_tests_properties(wallet_keys PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/wallet/CMakeLists.txt;51;add_test;/root/gz/coordmerge/250/wallet/CMakeLists.txt;0;")
add_test(wallet_rare "/root/gz/coordmerge/250/build-rel/wallet/test_wallet_rare")
set_tests_properties(wallet_rare PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/wallet/CMakeLists.txt;58;add_test;/root/gz/coordmerge/250/wallet/CMakeLists.txt;0;")
add_test(wallet_tool "sh" "/root/gz/coordmerge/250/wallet/tests/test_tool.sh" "/root/gz/coordmerge/250/build-rel/wallet/gz-wallet-keys")
set_tests_properties(wallet_tool PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/wallet/CMakeLists.txt;61;add_test;/root/gz/coordmerge/250/wallet/CMakeLists.txt;0;")
add_test(wallet_tool_faults "sh" "/root/gz/coordmerge/250/wallet/tests/test_tool_faults.sh" "/root/gz/coordmerge/250/build-rel/wallet/gz-wallet-keys-faults" "/root/gz/coordmerge/250/build-rel/wallet/gz-wallet-keys")
set_tests_properties(wallet_tool_faults PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/wallet/CMakeLists.txt;71;add_test;/root/gz/coordmerge/250/wallet/CMakeLists.txt;0;")
add_test(wallet_keys_no_io "/usr/bin/python3" "/root/gz/coordmerge/250/wallet/tests/check_no_io.py" "/root/gz/coordmerge/250/build-rel/wallet/libgazpacho_wallet_keys.a" "/root/gz/coordmerge/250/build-rel/libgazpacho_superscalar.a")
set_tests_properties(wallet_keys_no_io PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/wallet/CMakeLists.txt;77;add_test;/root/gz/coordmerge/250/wallet/CMakeLists.txt;0;")
add_test(wallet_no_io_rejects_opens_file "/usr/bin/python3" "/root/gz/coordmerge/250/wallet/tests/check_no_io.py" "/root/gz/coordmerge/250/build-rel/wallet/libgzw_bad_opens_file.a" "--expect-fail" "openat|openat64|__openat_2|__openat64_2")
set_tests_properties(wallet_no_io_rejects_opens_file PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/wallet/CMakeLists.txt;85;add_test;/root/gz/coordmerge/250/wallet/CMakeLists.txt;89;gzw_bad_lib;/root/gz/coordmerge/250/wallet/CMakeLists.txt;0;")
add_test(wallet_no_io_rejects_reads_clock "/usr/bin/python3" "/root/gz/coordmerge/250/wallet/tests/check_no_io.py" "/root/gz/coordmerge/250/build-rel/wallet/libgzw_bad_reads_clock.a" "--expect-fail" "timespec_get|clock_gettime")
set_tests_properties(wallet_no_io_rejects_reads_clock PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/wallet/CMakeLists.txt;85;add_test;/root/gz/coordmerge/250/wallet/CMakeLists.txt;90;gzw_bad_lib;/root/gz/coordmerge/250/wallet/CMakeLists.txt;0;")
add_test(wallet_no_io_rejects_prints "/usr/bin/python3" "/root/gz/coordmerge/250/wallet/tests/check_no_io.py" "/root/gz/coordmerge/250/build-rel/wallet/libgzw_bad_prints.a" "--expect-fail" "fprintf|__fprintf_chk")
set_tests_properties(wallet_no_io_rejects_prints PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/wallet/CMakeLists.txt;85;add_test;/root/gz/coordmerge/250/wallet/CMakeLists.txt;91;gzw_bad_lib;/root/gz/coordmerge/250/wallet/CMakeLists.txt;0;")
add_test(wallet_no_io_rejects_keeps_state "/usr/bin/python3" "/root/gz/coordmerge/250/wallet/tests/check_no_io.py" "/root/gz/coordmerge/250/build-rel/wallet/libgzw_bad_keeps_state.a" "--expect-fail" "gzw_bad_counter")
set_tests_properties(wallet_no_io_rejects_keeps_state PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/wallet/CMakeLists.txt;85;add_test;/root/gz/coordmerge/250/wallet/CMakeLists.txt;92;gzw_bad_lib;/root/gz/coordmerge/250/wallet/CMakeLists.txt;0;")
add_test(wallet_no_io_rejects_reads_random "/usr/bin/python3" "/root/gz/coordmerge/250/wallet/tests/check_no_io.py" "/root/gz/coordmerge/250/build-rel/wallet/libgzw_bad_reads_random.a" "--expect-fail" "getrandom")
set_tests_properties(wallet_no_io_rejects_reads_random PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/wallet/CMakeLists.txt;85;add_test;/root/gz/coordmerge/250/wallet/CMakeLists.txt;93;gzw_bad_lib;/root/gz/coordmerge/250/wallet/CMakeLists.txt;0;")
add_test(wallet_break_checks "sh" "/root/gz/coordmerge/250/wallet/tests/break-checks.sh" "/root/gz/coordmerge/250/wallet/.." "/root/gz/coordmerge/250/build-rel/wallet/break-checks" "/root/gz/coordmerge/250/build-rel/_deps/secp256k1-zkp-src")
set_tests_properties(wallet_break_checks PROPERTIES  LABELS "slow" RUN_SERIAL "TRUE" TIMEOUT "3600" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/wallet/CMakeLists.txt;99;add_test;/root/gz/coordmerge/250/wallet/CMakeLists.txt;0;")
subdirs("tx")
