# CMake generated Testfile for 
# Source directory: /root/gz/coordmerge/250/core/onion
# Build directory: /root/gz/coordmerge/250/build-asan/core/onion
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test(onion_isolation "sh" "/root/gz/coordmerge/250/tools/check-core-isolation.sh" "--sanitized" "--allow" "/root/gz/coordmerge/250/tools/onion-allowed-calls.txt" "/root/gz/coordmerge/250/build-asan/core/onion/libgazpacho_onion.a" "--sources" "/usr/bin/gcc-13" "-g -std=c11 -pedantic -Wvla -ffreestanding -fno-common -mgeneral-regs-only -I/root/gz/coordmerge/250/core/onion/include -I/root/gz/coordmerge/250/core/signing/include -I/root/gz/coordmerge/250/core/tree/include -I/root/gz/coordmerge/250/core/gazpacho/include -I/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-src/include" "/root/gz/coordmerge/250/core/onion/onion.c")
set_tests_properties(onion_isolation PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/onion/CMakeLists.txt;23;add_test;/root/gz/coordmerge/250/core/onion/CMakeLists.txt;0;")
add_test(onion "/root/gz/coordmerge/250/build-asan/core/onion/test_onion")
set_tests_properties(onion PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/onion/CMakeLists.txt;35;add_test;/root/gz/coordmerge/250/core/onion/CMakeLists.txt;0;")
add_test(onion_off1 "/root/gz/coordmerge/250/build-asan/core/onion/test_onion_off1")
set_tests_properties(onion_off1 PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/onion/CMakeLists.txt;43;add_test;/root/gz/coordmerge/250/core/onion/CMakeLists.txt;0;")
add_test(onion_off2 "/root/gz/coordmerge/250/build-asan/core/onion/test_onion_off2")
set_tests_properties(onion_off2 PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/onion/CMakeLists.txt;43;add_test;/root/gz/coordmerge/250/core/onion/CMakeLists.txt;0;")
add_test(onion_off3 "/root/gz/coordmerge/250/build-asan/core/onion/test_onion_off3")
set_tests_properties(onion_off3 PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/onion/CMakeLists.txt;43;add_test;/root/gz/coordmerge/250/core/onion/CMakeLists.txt;0;")
add_test(onion_off4 "/root/gz/coordmerge/250/build-asan/core/onion/test_onion_off4")
set_tests_properties(onion_off4 PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/onion/CMakeLists.txt;43;add_test;/root/gz/coordmerge/250/core/onion/CMakeLists.txt;0;")
