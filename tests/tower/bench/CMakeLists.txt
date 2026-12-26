# The tower's benchmarks (T-7 measurements; docs/design-2026-12/TOWER-MEASUREMENTS.md).
# Included only with -DGZ_TOWER_BENCH=ON. No add_test: CTest never runs them,
# so they never run in CI; tests/tower/bench/run.sh is the one command.
# Benchmark signatures come from the test-only library gazpacho_signer_bench_keys
# (TEST KEYS ONLY), defined under signer/ with the other test signing.

find_package(Threads REQUIRED)
add_executable(bench_tower_check bench_tower_check.c)
target_link_libraries(bench_tower_check PRIVATE gazpacho_tower gazpacho_signer_bench_keys OpenSSL::Crypto
                      Threads::Threads)
target_compile_options(bench_tower_check PRIVATE ${GZ_NEW_CODE_WARNINGS})

add_executable(bench_tower_send bench_tower_send.c ${CMAKE_SOURCE_DIR}/program/tower/twrpc.c)
target_include_directories(bench_tower_send PRIVATE ${CMAKE_SOURCE_DIR}/program/tower ${CMAKE_SOURCE_DIR}/ports/chain)
target_link_libraries(bench_tower_send PRIVATE gazpacho_tower gazpacho_chain gazpacho_signer_bench_keys
                      OpenSSL::Crypto Threads::Threads)
target_compile_options(bench_tower_send PRIVATE ${GZ_NEW_CODE_WARNINGS})

# T-1: the rung verifier's cost per class (gazpacho/tower_verify.h), each call timed alone.
add_executable(bench_tower_verify bench_tower_verify.c)
target_link_libraries(bench_tower_verify PRIVATE gazpacho_tower gazpacho_signer_bench_keys OpenSSL::Crypto)
# bench_common.h is a header of static helpers; this benchmark uses its timing ones only.
target_compile_options(bench_tower_verify PRIVATE ${GZ_NEW_CODE_WARNINGS} -Wno-unused-function)
