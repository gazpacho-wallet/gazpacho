# CMake generated Testfile for 
# Source directory: /root/gz/coordmerge/250/ports/storage/crypto
# Build directory: /root/gz/coordmerge/250/build-asan/ports/storage/crypto
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test(storage_vectors "/root/gz/coordmerge/250/build-asan/ports/storage/crypto/sc_test_vectors")
set_tests_properties(storage_vectors PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;153;add_test;/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;0;")
add_test(storage_formats "/root/gz/coordmerge/250/build-asan/ports/storage/crypto/sc_test_formats")
set_tests_properties(storage_formats PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;153;add_test;/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;0;")
add_test(storage_files "/root/gz/coordmerge/250/build-asan/ports/storage/crypto/sc_test_files")
set_tests_properties(storage_files PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;153;add_test;/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;0;")
add_test(storage_vector_e2r "/root/gz/coordmerge/250/build-asan/ports/storage/crypto/sc_test_vectors" "e2r")
set_tests_properties(storage_vector_e2r PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;157;add_test;/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;0;")
add_test(storage_release_refuses_test_params "/root/gz/coordmerge/250/build-asan/ports/storage/crypto/sc_test_release")
set_tests_properties(storage_release_refuses_test_params PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;162;add_test;/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;0;")
add_test(storage_release_has_no_test_entry "sh" "/root/gz/coordmerge/250/ports/storage/crypto/tests/check-symbols.sh" "no-test-entry" "/root/gz/coordmerge/250/build-asan/ports/storage/crypto/libgazpacho_storage_crypto.a")
set_tests_properties(storage_release_has_no_test_entry PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;163;add_test;/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;0;")
add_test(storage_core_has_no_sodium "sh" "/root/gz/coordmerge/250/ports/storage/crypto/tests/check-symbols.sh" "no-sodium" "/root/gz/coordmerge/250/build-asan/libgazpacho_core.a")
set_tests_properties(storage_core_has_no_sodium PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;165;add_test;/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;0;")
add_test(storage_fuzz_sc_keyfile "/root/gz/coordmerge/250/build-asan/ports/storage/crypto/fuzz_sc_keyfile" "20000")
set_tests_properties(storage_fuzz_sc_keyfile PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;176;add_test;/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;0;")
add_test(storage_fuzz_sc_frame "/root/gz/coordmerge/250/build-asan/ports/storage/crypto/fuzz_sc_frame" "20000")
set_tests_properties(storage_fuzz_sc_frame PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;176;add_test;/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;0;")
add_test(storage_fuzz_sc_mark "/root/gz/coordmerge/250/build-asan/ports/storage/crypto/fuzz_sc_mark" "20000")
set_tests_properties(storage_fuzz_sc_mark PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;176;add_test;/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;0;")
add_test(storage_fuzz_sc_export "/root/gz/coordmerge/250/build-asan/ports/storage/crypto/fuzz_sc_export" "20000")
set_tests_properties(storage_fuzz_sc_export PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;176;add_test;/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;0;")
add_test(storage_fuzz_sc_counter "/root/gz/coordmerge/250/build-asan/ports/storage/crypto/fuzz_sc_counter" "20000")
set_tests_properties(storage_fuzz_sc_counter PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;176;add_test;/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;0;")
add_test(journal_fuzz_sealed "/root/gz/coordmerge/250/build-asan/ports/storage/crypto/fuzz_journal_sealed" "5000")
set_tests_properties(journal_fuzz_sealed PROPERTIES  _BACKTRACE_TRIPLES "/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;188;add_test;/root/gz/coordmerge/250/ports/storage/crypto/CMakeLists.txt;0;")
subdirs("../../../_deps/utf8proc-build")
