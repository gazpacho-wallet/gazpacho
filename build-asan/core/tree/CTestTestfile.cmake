# CMake generated Testfile for 
# Source directory: /root/gz/coordmerge/250/core/tree
# Build directory: /root/gz/coordmerge/250/build-asan/core/tree
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test(tree_isolation "sh" "/root/gz/coordmerge/250/tools/check-core-isolation.sh" "--sanitized" "/root/gz/coordmerge/250/build-asan/core/tree/libgazpacho_tree.a" "--sources" "/usr/bin/gcc-13" "-g -std=c11 -pedantic -Wvla -ffreestanding -fno-common -mgeneral-regs-only -I/root/gz/coordmerge/250/core/tree/include" "/root/gz/coordmerge/250/core/tree/sha256.c" "/root/gz/coordmerge/250/core/tree/terms.c" "/root/gz/coordmerge/250/core/tree/shape.c" "/root/gz/coordmerge/250/core/tree/model.c" "/root/gz/coordmerge/250/core/tree/payout.c" "/root/gz/coordmerge/250/core/tree/propose.c" "/root/gz/coordmerge/250/core/tree/checks.c" "/root/gz/coordmerge/250/core/tree/exit.c" "/root/gz/coordmerge/250/core/tree/gate.c")
set_tests_properties(tree_isolation PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/tree/CMakeLists.txt;33;add_test;/root/gz/coordmerge/250/core/tree/CMakeLists.txt;0;")
add_test(tree_terms "/root/gz/coordmerge/250/build-asan/core/tree/test_tree_terms")
set_tests_properties(tree_terms PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/tree/CMakeLists.txt;41;add_test;/root/gz/coordmerge/250/core/tree/CMakeLists.txt;44;gz_tree_test;/root/gz/coordmerge/250/core/tree/CMakeLists.txt;0;")
add_test(tree_exit "/root/gz/coordmerge/250/build-asan/core/tree/test_tree_exit")
set_tests_properties(tree_exit PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/tree/CMakeLists.txt;41;add_test;/root/gz/coordmerge/250/core/tree/CMakeLists.txt;45;gz_tree_test;/root/gz/coordmerge/250/core/tree/CMakeLists.txt;0;")
add_test(tree_build "/root/gz/coordmerge/250/build-asan/core/tree/test_tree_build" "/root/gz/coordmerge/250/tests/reference/tree-from-terms-txids.txt")
set_tests_properties(tree_build PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/tree/CMakeLists.txt;41;add_test;/root/gz/coordmerge/250/core/tree/CMakeLists.txt;46;gz_tree_test;/root/gz/coordmerge/250/core/tree/CMakeLists.txt;0;")
add_test(tree_checks "/root/gz/coordmerge/250/build-asan/core/tree/test_tree_checks")
set_tests_properties(tree_checks PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/tree/CMakeLists.txt;41;add_test;/root/gz/coordmerge/250/core/tree/CMakeLists.txt;47;gz_tree_test;/root/gz/coordmerge/250/core/tree/CMakeLists.txt;0;")
add_test(tree_d2 "/root/gz/coordmerge/250/build-asan/core/tree/test_tree_d2")
set_tests_properties(tree_d2 PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/tree/CMakeLists.txt;41;add_test;/root/gz/coordmerge/250/core/tree/CMakeLists.txt;48;gz_tree_test;/root/gz/coordmerge/250/core/tree/CMakeLists.txt;0;")
add_test(tree_zero_balance_gate "/root/gz/coordmerge/250/build-asan/core/tree/test_tree_gate")
set_tests_properties(tree_zero_balance_gate PROPERTIES  LABELS "zero_balance_gate" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/tree/CMakeLists.txt;54;add_test;/root/gz/coordmerge/250/core/tree/CMakeLists.txt;0;")
add_test(tree_model "/usr/bin/python3" "-I" "/root/gz/coordmerge/250/tests/tree/model_check.py" "/root/gz/coordmerge/250/build-asan/core/tree/tree_model_driver" "/root/gz/coordmerge/250/tools/spec-vectors.py" "1500" "1")
set_tests_properties(tree_model PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/tree/CMakeLists.txt;64;add_test;/root/gz/coordmerge/250/core/tree/CMakeLists.txt;0;")
add_test(fuzz_tree_terms "/root/gz/coordmerge/250/build-asan/core/tree/fuzz_tree_terms" "200000")
set_tests_properties(fuzz_tree_terms PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/tree/CMakeLists.txt;92;add_test;/root/gz/coordmerge/250/core/tree/CMakeLists.txt;0;")
add_test(fuzz_tree_tx "/root/gz/coordmerge/250/build-asan/core/tree/fuzz_tree_tx" "200000")
set_tests_properties(fuzz_tree_tx PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/tree/CMakeLists.txt;92;add_test;/root/gz/coordmerge/250/core/tree/CMakeLists.txt;0;")
add_test(fuzz_tree_agree "/root/gz/coordmerge/250/build-asan/core/tree/fuzz_tree_agree" "400")
set_tests_properties(fuzz_tree_agree PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/tree/CMakeLists.txt;105;add_test;/root/gz/coordmerge/250/core/tree/CMakeLists.txt;0;")
add_test(tree_payout_regtest "/usr/bin/python3" "-I" "/root/gz/coordmerge/250/tests/regtest/payout_regtest.py" "/root/gz/coordmerge/250/build-asan/core/tree/payout_regtest" "/root/gz/coordmerge/250/build-asan/core/tree/payout_regtest_work")
set_tests_properties(tree_payout_regtest PROPERTIES  SKIP_RETURN_CODE "77" TIMEOUT "600" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/tree/CMakeLists.txt;119;add_test;/root/gz/coordmerge/250/core/tree/CMakeLists.txt;0;")
