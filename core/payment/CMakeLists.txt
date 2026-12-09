# The payment engine (spec/payment.md; docs/SLICE-2-PLAN.md SL2-C1 to
# SL2-C3b). Built on tentative owner decisions (2026-12-07).
#
#   gazpacho_payment   the payee, the payer and the host's forwarding, on
#                      the channel engines (core/channel). No key, no I/O;
#                      the onion (SL2-C4b) and the randomness are ports.

set(GZ_PAY_DIR ${CMAKE_CURRENT_SOURCE_DIR})
set(GZ_PAY_TESTS ${PROJECT_SOURCE_DIR}/tests/payment)
set(GZ_PAY_SOURCES ${GZ_PAY_DIR}/pay_engine.c ${GZ_PAY_DIR}/pay_payee.c ${GZ_PAY_DIR}/pay_payer.c ${GZ_PAY_DIR}/pay_forward.c)

add_library(gazpacho_payment STATIC ${GZ_PAY_SOURCES})
set_target_properties(gazpacho_payment PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_include_directories(gazpacho_payment PUBLIC ${GZ_PAY_DIR}/include)
target_link_libraries(gazpacho_payment PUBLIC gazpacho_channel)
target_compile_options(gazpacho_payment PRIVATE ${GZ_NEW_CODE_WARNINGS} -pedantic -Wvla)

# The three-node simulator's test programs (tests/payment) need every role:
# they are registered with SL2-C3b, which completes the path.
