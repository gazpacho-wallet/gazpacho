# The linked-file check (tests/oracle/never_linked.sh) against each way of
# getting the test oracle into a program, built for real from the oracle's
# own archive (CTest oracle_bypasses, tests/oracle/test_bypasses.sh). None of
# these is guarded at configure time here: this shows that the check on the
# linked files finds the oracle whatever the build files did. The programs
# are linked with unresolved symbols ignored, so that only the oracle's
# objects are needed; they are never run. Never part of the build.
cmake_minimum_required(VERSION 3.14)
project(gz_oracle_artefact_bypass C)
foreach(v ORACLE_ARCHIVE ORACLE_FACTORY_OBJ ORACLE_INC SS_SRC SECP_INC)
  if(NOT DEFINED ${v})
    message(FATAL_ERROR "${v} not set")
  endif()
endforeach()
set(GZ_ORACLE_UP ${CMAKE_CURRENT_SOURCE_DIR}/../../upstream)
set(ignore "LINKER:--unresolved-symbols=ignore-all")
function(gz_prog name)
  add_executable(${name} ${CMAKE_CURRENT_SOURCE_DIR}/${name}.c)
  target_link_options(${name} PRIVATE ${ignore})
endfunction()

# the control: no oracle
gz_prog(bp_control)

# an ALIAS of the library (here an imported stand-in for it, as in a tree
# where the guard is gone); the program calls #508's factory.c
add_library(gz_o_lib STATIC IMPORTED GLOBAL)
set_target_properties(gz_o_lib PROPERTIES IMPORTED_LOCATION ${ORACLE_ARCHIVE})
add_library(gz_o_alias ALIAS gz_o_lib)
gz_prog(bp_alias)
target_link_libraries(bp_alias PRIVATE gz_o_alias)

# the archive in the link options
gz_prog(bp_link_options)
target_link_options(bp_link_options PRIVATE "LINKER:-u,gz_oracle508_factory_build_payouts" ${ORACLE_ARCHIVE})

# an imported library of another name at the archive
add_library(gz_innocent STATIC IMPORTED)
set_target_properties(gz_innocent PROPERTIES IMPORTED_LOCATION ${ORACLE_ARCHIVE})
gz_prog(bp_imported)
target_link_libraries(bp_imported PRIVATE gz_innocent)

# a copy of the archive under another name
configure_file(${ORACLE_ARCHIVE} ${CMAKE_BINARY_DIR}/libinnocent.a COPYONLY)
gz_prog(bp_archive_copy)
target_link_libraries(bp_archive_copy PRIVATE ${CMAKE_BINARY_DIR}/libinnocent.a)

# the raw object of #508's factory.c ($<TARGET_OBJECTS:...>, or its path)
gz_prog(bp_objects)
target_sources(bp_objects PRIVATE ${ORACLE_FACTORY_OBJ})

# copies of the sources, compiled into the program under their upstream names
configure_file(${GZ_ORACLE_UP}/src/factory.c ${CMAKE_BINARY_DIR}/copy_f.c COPYONLY)
configure_file(${GZ_ORACLE_UP}/src/factory_payout.c ${CMAKE_BINARY_DIR}/copy_fp.c COPYONLY)
gz_prog(bp_copied_sources)
target_sources(bp_copied_sources PRIVATE ${CMAKE_BINARY_DIR}/copy_f.c ${CMAKE_BINARY_DIR}/copy_fp.c)
# a copy of factory.c alone (its payout calls left unresolved)
gz_prog(bp_copied_factory_c)
target_sources(bp_copied_factory_c PRIVATE ${CMAKE_BINARY_DIR}/copy_f.c)
foreach(t bp_copied_sources bp_copied_factory_c)
  target_include_directories(${t} PRIVATE ${ORACLE_INC} ${SS_SRC} ${SECP_INC})
  target_compile_options(${t} PRIVATE -w)
endforeach()
# a copy of factory.c alone with stubs written for its payout calls
gz_prog(bp_copied_factory_c_stubs)
target_sources(bp_copied_factory_c_stubs PRIVATE ${CMAKE_BINARY_DIR}/copy_f.c ${CMAKE_CURRENT_SOURCE_DIR}/payout_stubs.c)
target_include_directories(bp_copied_factory_c_stubs PRIVATE ${ORACLE_INC} ${SS_SRC} ${SECP_INC})
target_compile_options(bp_copied_factory_c_stubs PRIVATE -w)
