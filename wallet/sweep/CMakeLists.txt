# The member's sweep transactions after leaving alone (gazpacho/wallet_sweep.h;
# spec/exit.md 6.3 step 7): the items of its own commitment, the batched
# sweep, its script-path signature hashes, and the proposed signer purpose
# 0x0612's check (D-sweeps-1). No secret key, no I/O. Added by
# add_subdirectory(sweep) in wallet/CMakeLists.txt; its tests are in
# core/exit/CMakeLists.txt (test_sweep_build, sweep_regtest).
add_library(gazpacho_wallet_sweep STATIC src/sweep.c)
set_target_properties(gazpacho_wallet_sweep PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_wallet_sweep PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(gazpacho_wallet_sweep PUBLIC gazpacho_wallet_tx gazpacho_channel gazpacho_exit secp256k1)
target_compile_options(gazpacho_wallet_sweep PRIVATE ${GZW_WARNINGS} -pedantic -Wvla)
