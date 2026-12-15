# CMake generated Testfile for 
# Source directory: /root/gz/coordmerge/250/ports/api
# Build directory: /root/gz/coordmerge/250/build-asan/ports/api
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test(api_json "/root/gz/coordmerge/250/build-asan/ports/api/test_api_json")
set_tests_properties(api_json PROPERTIES  LABELS "api" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/api/CMakeLists.txt;65;add_test;/root/gz/coordmerge/250/ports/api/CMakeLists.txt;69;gz_api_test;/root/gz/coordmerge/250/ports/api/CMakeLists.txt;0;")
add_test(api_status "/root/gz/coordmerge/250/build-asan/ports/api/test_api_status")
set_tests_properties(api_status PROPERTIES  LABELS "api" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/api/CMakeLists.txt;65;add_test;/root/gz/coordmerge/250/ports/api/CMakeLists.txt;70;gz_api_test;/root/gz/coordmerge/250/ports/api/CMakeLists.txt;0;")
add_test(api_server "/root/gz/coordmerge/250/build-asan/ports/api/test_api_server")
set_tests_properties(api_server PROPERTIES  LABELS "api" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/api/CMakeLists.txt;65;add_test;/root/gz/coordmerge/250/ports/api/CMakeLists.txt;71;gz_api_test;/root/gz/coordmerge/250/ports/api/CMakeLists.txt;0;")
add_test(api_peer "/root/gz/coordmerge/250/build-asan/ports/api/test_api_peer")
set_tests_properties(api_peer PROPERTIES  LABELS "api" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/api/CMakeLists.txt;65;add_test;/root/gz/coordmerge/250/ports/api/CMakeLists.txt;72;gz_api_test;/root/gz/coordmerge/250/ports/api/CMakeLists.txt;0;")
add_test(api_e2e_fake "/usr/bin/python3" "-I" "/root/gz/coordmerge/250/tests/api/e2e_fake.py" "/root/gz/coordmerge/250/build-asan/ports/api/gz-api-fake")
set_tests_properties(api_e2e_fake PROPERTIES  LABELS "api" TIMEOUT "300" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/api/CMakeLists.txt;77;add_test;/root/gz/coordmerge/250/ports/api/CMakeLists.txt;0;")
add_test(api_e15_vector "/usr/bin/python3" "-I" "/root/gz/coordmerge/250/tools/api-e15-vector.py" "--check")
set_tests_properties(api_e15_vector PROPERTIES  LABELS "api" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/api/CMakeLists.txt;81;add_test;/root/gz/coordmerge/250/ports/api/CMakeLists.txt;0;")
add_test(api_http_fuzz "/root/gz/coordmerge/250/build-asan/ports/api/fuzz_api_http" "20000")
set_tests_properties(api_http_fuzz PROPERTIES  LABELS "api" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/api/CMakeLists.txt;94;add_test;/root/gz/coordmerge/250/ports/api/CMakeLists.txt;0;")
add_test(api_json_fuzz "/root/gz/coordmerge/250/build-asan/ports/api/fuzz_api_json" "20000")
set_tests_properties(api_json_fuzz PROPERTIES  LABELS "api" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/api/CMakeLists.txt;94;add_test;/root/gz/coordmerge/250/ports/api/CMakeLists.txt;0;")
add_test(web_static_check "/usr/bin/python3" "-I" "/root/gz/coordmerge/250/tests/web/check_static.py")
set_tests_properties(web_static_check PROPERTIES  LABELS "api" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/api/CMakeLists.txt;105;add_test;/root/gz/coordmerge/250/ports/api/CMakeLists.txt;0;")
add_test(web_p6a_fixme "/usr/bin/python3" "-I" "/root/gz/coordmerge/250/tests/web/check_p6a_fixme.py" "/root/gz/coordmerge/250")
set_tests_properties(web_p6a_fixme PROPERTIES  LABELS "api" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/api/CMakeLists.txt;109;add_test;/root/gz/coordmerge/250/ports/api/CMakeLists.txt;0;")
add_test(web_p6a_fixme_self "/usr/bin/python3" "-I" "/root/gz/coordmerge/250/tests/web/check_p6a_fixme.py" "--self-test")
set_tests_properties(web_p6a_fixme_self PROPERTIES  LABELS "api" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/api/CMakeLists.txt;110;add_test;/root/gz/coordmerge/250/ports/api/CMakeLists.txt;0;")
add_test(api_llhttp_pinned "sh" "/root/gz/coordmerge/250/tools/check-llhttp.sh" "/root/gz/coordmerge/250/ports/api/third_party/llhttp")
set_tests_properties(api_llhttp_pinned PROPERTIES  LABELS "api" _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/api/CMakeLists.txt;115;add_test;/root/gz/coordmerge/250/ports/api/CMakeLists.txt;0;")
