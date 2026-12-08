# The tower program (docs/design-2026-12/TOWER-BUILD.md TB-P1 to TB-P5):
# its durable store, the Bitcoin Core port, the watch loop, the program, and
# the test client.
add_library(gazpacho_tower_store STATIC twstore.c)
target_include_directories(gazpacho_tower_store PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(gazpacho_tower_store PUBLIC gazpacho_tower)
target_compile_options(gazpacho_tower_store PRIVATE ${GZ_NEW_CODE_WARNINGS})
