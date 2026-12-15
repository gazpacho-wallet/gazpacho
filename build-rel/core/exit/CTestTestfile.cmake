# CMake generated Testfile for 
# Source directory: /root/gz/coordmerge/250/core/exit
# Build directory: /root/gz/coordmerge/250/build-rel/core/exit
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test(exit_isolation "sh" "/root/gz/coordmerge/250/tools/check-core-isolation.sh" "--allow" "/root/gz/coordmerge/250/tools/exit-allowed-calls.txt" "/root/gz/coordmerge/250/build-rel/core/exit/libgazpacho_exit.a" "--sources" "/usr/bin/gcc-13" "-O3 -DNDEBUG -std=c11 -pedantic -Wvla -ffreestanding -fno-common -mgeneral-regs-only -I/root/gz/coordmerge/250/core/exit/include -I/root/gz/coordmerge/250/core/gazpacho/include -I/root/gz/coordmerge/250/core/tree/include" "/root/gz/coordmerge/250/core/exit/exit_engine.c" "/root/gz/coordmerge/250/core/exit/exit_bundle.c" "/root/gz/coordmerge/250/core/exit/exit_force.c")
set_tests_properties(exit_isolation PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/exit/CMakeLists.txt;22;add_test;/root/gz/coordmerge/250/core/exit/CMakeLists.txt;0;")
add_test(exit_engine "/root/gz/coordmerge/250/build-rel/core/exit/test_exit_engine")
set_tests_properties(exit_engine PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/exit/CMakeLists.txt;37;add_test;/root/gz/coordmerge/250/core/exit/CMakeLists.txt;0;")
add_test(exit_bundle_off1 "/root/gz/coordmerge/250/build-rel/core/exit/test_exit_bundle_off1")
set_tests_properties(exit_bundle_off1 PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/exit/CMakeLists.txt;44;add_test;/root/gz/coordmerge/250/core/exit/CMakeLists.txt;0;")
add_test(exit_force "/root/gz/coordmerge/250/build-rel/core/exit/test_exit_force")
set_tests_properties(exit_force PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/exit/CMakeLists.txt;53;add_test;/root/gz/coordmerge/250/core/exit/CMakeLists.txt;0;")
add_test(exit_force_regtest "/usr/bin/python3" "-I" "/root/gz/coordmerge/250/tests/regtest/force_regtest.py" "/root/gz/coordmerge/250/build-rel/core/exit/force_regtest" "/root/gz/coordmerge/250/build-rel/core/exit/force_regtest_work")
set_tests_properties(exit_force_regtest PROPERTIES  SKIP_RETURN_CODE "77" TIMEOUT "600" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/exit/CMakeLists.txt;67;add_test;/root/gz/coordmerge/250/core/exit/CMakeLists.txt;0;")
add_test(exit_mutants "/usr/bin/python3" "-I" "/root/gz/coordmerge/250/tools/mutate-exit.py" "--cfg" "/root/gz/coordmerge/250/build-rel/core/exit/exit_mutants.cfg")
set_tests_properties(exit_mutants PROPERTIES  TIMEOUT "1200" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/exit/CMakeLists.txt;98;add_test;/root/gz/coordmerge/250/core/exit/CMakeLists.txt;0;")
add_test(exit_payout_regtest "/usr/bin/python3" "-I" "/root/gz/coordmerge/250/tests/regtest/exit_regtest.py" "/root/gz/coordmerge/250/build-rel/core/exit/exit_regtest" "/root/gz/coordmerge/250/build-rel/core/exit/exit_regtest_work" "/root/gz/coordmerge/250/build-rel/core/exit/exit_regtest_off1" "/root/gz/coordmerge/250/build-rel/program/gazpacho-test")
set_tests_properties(exit_payout_regtest PROPERTIES  SKIP_RETURN_CODE "77" TIMEOUT "900" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/exit/CMakeLists.txt;122;add_test;/root/gz/coordmerge/250/core/exit/CMakeLists.txt;0;")
add_test(d2_hostgone_regtest "/usr/bin/python3" "-I" "/root/gz/coordmerge/250/tests/regtest/d2_hostgone_regtest.py" "/root/gz/coordmerge/250/build-rel/core/exit/exit_regtest" "/root/gz/coordmerge/250/build-rel/core/exit/d2_hostgone_work")
set_tests_properties(d2_hostgone_regtest PROPERTIES  SKIP_RETURN_CODE "77" TIMEOUT "1800" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/core/exit/CMakeLists.txt;134;add_test;/root/gz/coordmerge/250/core/exit/CMakeLists.txt;0;")
