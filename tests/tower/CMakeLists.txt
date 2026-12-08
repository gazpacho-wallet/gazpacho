# The tower library's tests (TB-L1 to TB-L6, TB-M4's pure half).
foreach(name tower_lib tower_engine tower_sched)
  add_executable(test_${name} test_${name}.c)
  target_link_libraries(test_${name} PRIVATE gazpacho_tower)
  target_compile_options(test_${name} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME ${name} COMMAND test_${name})
endforeach()
