# CMake generated Testfile for 
# Source directory: /root/gz/coordmerge/250/tests/tower
# Build directory: /root/gz/coordmerge/250/build-asan/tests/tower
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test(tower_lib "/root/gz/coordmerge/250/build-asan/tests/tower/test_tower_lib")
set_tests_properties(tower_lib PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;6;add_test;/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;0;")
add_test(tower_engine "/root/gz/coordmerge/250/build-asan/tests/tower/test_tower_engine")
set_tests_properties(tower_engine PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;6;add_test;/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;0;")
add_test(tower_sched "/root/gz/coordmerge/250/build-asan/tests/tower/test_tower_sched")
set_tests_properties(tower_sched PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;6;add_test;/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;0;")
add_test(tower_wire "/root/gz/coordmerge/250/build-asan/tests/tower/test_tower_wire")
set_tests_properties(tower_wire PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;6;add_test;/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;0;")
add_test(tower_vectors "/root/gz/coordmerge/250/build-asan/tests/tower/test_tower_vectors")
set_tests_properties(tower_vectors PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;6;add_test;/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;0;")
add_test(tower_member "/root/gz/coordmerge/250/build-asan/tests/tower/test_tower_member")
set_tests_properties(tower_member PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;6;add_test;/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;0;")
add_test(tower_wire_spec "/usr/bin/python3" "-I" "/root/gz/coordmerge/250/tests/tower/wire_table.py" "/root/gz/coordmerge/250/spec/watchtower.md" "/root/gz/coordmerge/250/build-asan/tests/tower/test_tower_wire")
set_tests_properties(tower_wire_spec PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;11;add_test;/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;0;")
add_test(tower_serve "/root/gz/coordmerge/250/build-asan/tests/tower/test_tower_serve")
set_tests_properties(tower_serve PROPERTIES  TIMEOUT "120" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;19;add_test;/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;0;")
add_test(tower_store "/root/gz/coordmerge/250/build-asan/tests/tower/test_tower_store")
set_tests_properties(tower_store PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;25;add_test;/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;0;")
add_test(tower_regtest "/usr/bin/python3" "-I" "/root/gz/coordmerge/250/tests/tower/regtest_tower.py" "/root/gz/coordmerge/250/build-asan/program/tower/gazpacho-tower-test" "/root/gz/coordmerge/250/build-asan/program/tower/gz-tower-client" "/root/gz/coordmerge/250/build-asan/tests/tower/regtest_tower")
set_tests_properties(tower_regtest PROPERTIES  SKIP_RETURN_CODE "77" TIMEOUT "900" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;33;add_test;/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;0;")
add_test(tower_regtest_late "/usr/bin/python3" "-I" "/root/gz/coordmerge/250/tests/tower/regtest_rev2nd196.py" "/root/gz/coordmerge/250/build-asan/program/tower/gazpacho-tower-test" "/root/gz/coordmerge/250/build-asan/program/tower/gz-tower-client" "/root/gz/coordmerge/250/build-asan/tests/tower/regtest_late")
set_tests_properties(tower_regtest_late PROPERTIES  SKIP_RETURN_CODE "77" TIMEOUT "600" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;39;add_test;/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;0;")
add_test(tower_packaging "sh" "/root/gz/coordmerge/250/tests/tower/packaging.sh" "/root/gz/coordmerge/250/build-asan/program/tower/gazpacho-tower" "/root/gz/coordmerge/250/program/tower/deploy" "/root/gz/coordmerge/250/build-asan/tests/tower/packaging")
set_tests_properties(tower_packaging PROPERTIES  SKIP_RETURN_CODE "77" TIMEOUT "120" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;46;add_test;/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;0;")
add_test(rev2nd184 "/root/gz/coordmerge/250/build-asan/tests/tower/test_rev2nd184")
set_tests_properties(rev2nd184 PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;54;add_test;/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;0;")
add_test(rev2nd196 "/root/gz/coordmerge/250/build-asan/tests/tower/test_rev2nd196")
set_tests_properties(rev2nd196 PROPERTIES  TIMEOUT "180" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;61;add_test;/root/gz/coordmerge/250/tests/tower/CMakeLists.txt;0;")
