# The tower library's tests (TB-L1 to TB-L6, TB-M4's pure half).
foreach(name tower_lib tower_engine tower_sched)
  add_executable(test_${name} test_${name}.c)
  target_link_libraries(test_${name} PRIVATE gazpacho_tower)
  target_compile_options(test_${name} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME ${name} COMMAND test_${name})
endforeach()
# The durable store: a crash at every write and sync; compaction; the key file rule.
add_executable(test_tower_store test_tower_store.c)
target_link_libraries(test_tower_store PRIVATE gazpacho_tower_store)
target_compile_options(test_tower_store PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME tower_store COMMAND test_tower_store)
