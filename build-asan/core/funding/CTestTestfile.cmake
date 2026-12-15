# CMake generated Testfile for 
# Source directory: /root/gz/coordmerge/250/core/funding
# Build directory: /root/gz/coordmerge/250/build-asan/core/funding
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test(funding_isolation "sh" "/root/gz/coordmerge/250/tools/check-core-isolation.sh" "--sanitized" "--allow" "/root/gz/coordmerge/250/tools/funding-allowed-calls.txt" "/root/gz/coordmerge/250/build-asan/core/funding/libgazpacho_funding.a" "--sources" "/usr/bin/gcc-13" "-g -std=c11 -pedantic -Wvla -ffreestanding -fno-common -mgeneral-regs-only -I/root/gz/coordmerge/250/core/funding/include -I/root/gz/coordmerge/250/core/gazpacho/include -I/root/gz/coordmerge/250/core/tree/include" "/root/gz/coordmerge/250/core/funding/funding.c" "/root/gz/coordmerge/250/core/funding/txsize.c" "/root/gz/coordmerge/250/core/funding/setaside.c" "/root/gz/coordmerge/250/core/funding/speedup.c")
set_tests_properties(funding_isolation PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/funding/CMakeLists.txt;24;add_test;/root/gz/coordmerge/250/core/funding/CMakeLists.txt;0;")
add_test(funding "/root/gz/coordmerge/250/build-asan/core/funding/test_funding")
set_tests_properties(funding PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/funding/CMakeLists.txt;34;add_test;/root/gz/coordmerge/250/core/funding/CMakeLists.txt;0;")
add_test(funding_model "/root/gz/coordmerge/250/build-asan/core/funding/test_funding_model" "300")
set_tests_properties(funding_model PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/funding/CMakeLists.txt;35;add_test;/root/gz/coordmerge/250/core/funding/CMakeLists.txt;0;")
add_test(funding_fuzz "/root/gz/coordmerge/250/build-asan/core/funding/fuzz_funding" "200000")
set_tests_properties(funding_fuzz PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/funding/CMakeLists.txt;45;add_test;/root/gz/coordmerge/250/core/funding/CMakeLists.txt;0;")
