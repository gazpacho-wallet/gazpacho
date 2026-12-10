# The test oracle for design 2's payouts (docs/design-2026-12/DESIGN-2-BUILD.md
# 2.4 (c), piece B5): upstream draft #508's factory library at 6e79b537,
# compiled only here, never into a library a program links.
#
#   gazpacho_oracle_508  #508's factory.c and factory_payout.c (upstream/,
#                        pinned in IMPORT.md, never edited) with every other
#                        translation unit taken from core/superscalar/,
#                        byte-identical at 6e79b537 (IMPORT.md); #508's
#                        headers first on the include path
#   oracle_508           drives it (oracle_508.c); its own process, because
#                        #508's factory.c and the pinned one define the same
#                        symbols
#   test_oracle_payout   core/tree/payout.c against oracle_508's output, after
#                        the top-down normalisation of 2.4 (c)

set(GZ_ORACLE_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set(GZ_ORACLE_UP ${GZ_ORACLE_DIR}/upstream)

set(GZ_ORACLE_SOURCES ${GZ_ORACLE_UP}/src/factory.c ${GZ_ORACLE_UP}/src/factory_payout.c)
foreach(unit adaptor bech32m bip39 bolt11 crypto_aead dw_state fee fee_estimator_static hd_key htlc_fee_bump
             ladder musig shachain tapscript tx_builder util)
  list(APPEND GZ_ORACLE_SOURCES ${PROJECT_SOURCE_DIR}/core/superscalar/src/${unit}.c)
endforeach()

# Upstream's header tree at 6e79b537, assembled in the build directory: the
# pinned headers, then #508's factory.h, types.h and channel.h over them. One
# folder, as upstream has it, because the headers include their neighbours by
# bare name ("types.h", "factory.h"): with two folders on the path, the
# pinned ladder.h would find the pinned factory.h beside it.
set(GZ_ORACLE_INC ${CMAKE_CURRENT_BINARY_DIR}/include)
file(GLOB GZ_ORACLE_PIN_HEADERS CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/core/superscalar/include/superscalar/*.h)
foreach(h ${GZ_ORACLE_PIN_HEADERS})
  get_filename_component(name ${h} NAME)
  if(EXISTS ${GZ_ORACLE_UP}/include/superscalar/${name})
    configure_file(${GZ_ORACLE_UP}/include/superscalar/${name} ${GZ_ORACLE_INC}/superscalar/${name} COPYONLY)
  else()
    configure_file(${h} ${GZ_ORACLE_INC}/superscalar/${name} COPYONLY)
  endif()
endforeach()

add_library(gazpacho_oracle_508 STATIC ${GZ_ORACLE_SOURCES})
target_include_directories(gazpacho_oracle_508
  PUBLIC  ${GZ_ORACLE_INC}
  PRIVATE ${PROJECT_SOURCE_DIR}/core/superscalar/src)
target_link_libraries(gazpacho_oracle_508 PUBLIC secp256k1 OpenSSL::Crypto)
# Upstream code: the import's own flags (gazpacho_superscalar), not -Werror.
target_compile_options(gazpacho_oracle_508 PRIVATE -Wall -Wextra)

add_executable(oracle_508 ${GZ_ORACLE_DIR}/oracle_508.c)
target_link_libraries(oracle_508 PRIVATE gazpacho_oracle_508)
target_compile_options(oracle_508 PRIVATE ${GZ_NEW_CODE_WARNINGS})

add_executable(test_oracle_payout ${GZ_ORACLE_DIR}/test_oracle_payout.c)
target_link_libraries(test_oracle_payout PRIVATE gazpacho_tree_import)
target_include_directories(test_oracle_payout PRIVATE ${PROJECT_SOURCE_DIR}/tests/tree)
target_compile_options(test_oracle_payout PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME oracle_payout
  COMMAND test_oracle_payout $<TARGET_FILE:oracle_508> ${CMAKE_CURRENT_BINARY_DIR}/oracle_payout_work)

# The vendored files and the units taken from core/superscalar/ against
# IMPORT.md's SHA-256 sums.
add_test(NAME oracle_import COMMAND sh ${GZ_ORACLE_DIR}/check-oracle-import.sh)
