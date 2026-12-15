# CMake generated Testfile for 
# Source directory: /root/gz/coordmerge/250/core/close
# Build directory: /root/gz/coordmerge/250/build-asan/core/close
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test(close_isolation "sh" "/root/gz/coordmerge/250/tools/check-core-isolation.sh" "--sanitized" "--allow" "/root/gz/coordmerge/250/tools/close-allowed-calls.txt" "/root/gz/coordmerge/250/build-asan/core/close/libgazpacho_close.a" "--sources" "/usr/bin/gcc-13" "-g -std=c11 -pedantic -Wvla -ffreestanding -fno-common -mgeneral-regs-only -I/root/gz/coordmerge/250/core/close/include -I/root/gz/coordmerge/250/core/gazpacho/include -I/root/gz/coordmerge/250/core/tree/include -I/root/gz/coordmerge/250/core/signing/include" "/root/gz/coordmerge/250/core/close/close.c" "/root/gz/coordmerge/250/core/close/close_member.c")
set_tests_properties(close_isolation PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/close/CMakeLists.txt;22;add_test;/root/gz/coordmerge/250/core/close/CMakeLists.txt;0;")
add_test(close_lib "/root/gz/coordmerge/250/build-asan/core/close/test_close")
set_tests_properties(close_lib PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/close/CMakeLists.txt;32;add_test;/root/gz/coordmerge/250/core/close/CMakeLists.txt;0;")
add_test(close_member "/root/gz/coordmerge/250/build-asan/core/close/test_close_member")
set_tests_properties(close_member PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/close/CMakeLists.txt;39;add_test;/root/gz/coordmerge/250/core/close/CMakeLists.txt;0;")
