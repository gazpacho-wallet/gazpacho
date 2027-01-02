# The key-less watchtower's library (spec/watchtower.md draft 2.1;
# docs/design-2026-12/TOWER-BUILD.md TB-L1 to TB-L6, TB-M4's pure half).
# No input or output: libsodium for the AEADs and SHA-256, secp256k1 for
# verifying BIP 340. Outside gazpacho_core, which never links libsodium.
# Signing with the tower key or a member's session key is signer/'s
# (gazpacho_signer_tower, spec/watchtower.md WT-8): this library holds no
# secret key.
add_library(gazpacho_tower STATIC crypto.c tx.c blob.c engine.c sched.c fbackup.c wire.c serve.c verify.c)
set_target_properties(gazpacho_tower PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_tower PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(gazpacho_tower PUBLIC gazpacho_signer_tower secp256k1 gz_sodium)
target_compile_options(gazpacho_tower PRIVATE ${GZ_NEW_CODE_WARNINGS} -pedantic -Wvla)

# The member's side (tower_member.h): its session keys are the wallet
# signer's (gz_sg_tw_session_sign; docs/notes/signer-process.md 5.9, B0-6),
# so it links gazpacho_signer. Apart from gazpacho_tower, so the tower
# service never links the wallet's signer.
add_library(gazpacho_tower_member STATIC member.c)
set_target_properties(gazpacho_tower_member PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_link_libraries(gazpacho_tower_member PUBLIC gazpacho_tower gazpacho_signer_pick)
target_compile_options(gazpacho_tower_member PRIVATE ${GZ_NEW_CODE_WARNINGS} -pedantic -Wvla)

# A channel's blobs for the tower and the folder copy (tower_chan.h; SL2-B7):
# the penalty-file entry's state blob, the backup blob's CH-19 fields, the
# folder copy's items, and the tally SL2-D2's rule counts. Pure; it links the
# channel core for the penalty file's format and the exit core for
# payouts_held's reader.
add_library(gazpacho_tower_chan STATIC chan.c)
set_target_properties(gazpacho_tower_chan PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_link_libraries(gazpacho_tower_chan PUBLIC gazpacho_tower_member gazpacho_channel gazpacho_exit)
target_compile_options(gazpacho_tower_chan PRIVATE ${GZ_NEW_CODE_WARNINGS} -pedantic -Wvla)
