# The test oracle stays out of the signer and of every shipped program
# (DESIGN-2-BUILD.md 2.4 (c), piece B5). Included at the end of the top-level
# CMakeLists.txt, once every directory has been added. It is what lets
# tools/check-signer-boundary.sh leave the pinned files of
# tests/oracle/upstream/ uncounted: if this guard fails, that exclusion no
# longer holds.
#
# 1. At configure time, for every target of every directory:
#    - only gazpacho_oracle_508 may list a source under tests/oracle/upstream/
#      (SOURCES and INTERFACE_SOURCES, relative paths resolved, and any entry
#      naming the folder or the library by substring, $<TARGET_OBJECTS:...>
#      included);
#    - only oracle_508 may link gazpacho_oracle_508 (LINK_LIBRARIES and
#      INTERFACE_LINK_LIBRARIES, compared as substrings, so a generator
#      expression counts too); a library that links it is refused as well,
#      so it cannot reach a program transitively;
#    - only gazpacho_oracle_508 may put tests/oracle/upstream/ or the oracle's
#      assembled header folder on its include path.
# 2. CTest oracle_never_linked: after the build, nm reads libgazpacho_signer.a
#    and every shipped program (vectors_guard.cmake's list, less oracle_508,
#    the oracle's own driver) and none may define a symbol only #508's
#    factory_payout.c defines. CTest oracle_never_linked_sees_oracle proves
#    the check sees them where they are: in oracle_508.

set(GZ_ORACLE_UPSTREAM_DIR ${CMAKE_CURRENT_SOURCE_DIR}/tests/oracle/upstream)

function(gz_oracle_guard dir)
  get_property(targets DIRECTORY ${dir} PROPERTY BUILDSYSTEM_TARGETS)
  foreach(t IN LISTS targets)
    get_target_property(type ${t} TYPE)
    get_target_property(tdir ${t} SOURCE_DIR)
    set(srcs "")
    if(NOT type STREQUAL "INTERFACE_LIBRARY")
      get_target_property(s ${t} SOURCES)
      if(s)
        list(APPEND srcs ${s})
      endif()
    endif()
    get_target_property(is ${t} INTERFACE_SOURCES)
    if(is)
      list(APPEND srcs ${is})
    endif()
    if(NOT t STREQUAL "gazpacho_oracle_508")
      foreach(f IN LISTS srcs)
        if(IS_ABSOLUTE "${f}")
          set(abs "${f}")
        else()
          set(abs "${tdir}/${f}")
        endif()
        get_filename_component(abs "${abs}" ABSOLUTE)
        string(FIND "${abs}" "${GZ_ORACLE_UPSTREAM_DIR}/" at1)
        string(FIND "${f}" "tests/oracle/upstream" at2)
        string(FIND "${f}" "gazpacho_oracle_508" at3)
        if(at1 EQUAL 0 OR NOT at2 EQUAL -1 OR NOT at3 EQUAL -1)
          message(FATAL_ERROR "${t} compiles the test oracle (${f}): only gazpacho_oracle_508 may "
                              "(tests/oracle/oracle_guard.cmake; DESIGN-2-BUILD.md 2.4 (c))")
        endif()
      endforeach()
      set(incs "")
      if(NOT type STREQUAL "INTERFACE_LIBRARY")
        get_target_property(i ${t} INCLUDE_DIRECTORIES)
        if(i)
          list(APPEND incs ${i})
        endif()
      endif()
      get_target_property(ii ${t} INTERFACE_INCLUDE_DIRECTORIES)
      if(ii)
        list(APPEND incs ${ii})
      endif()
      foreach(i IN LISTS incs)
        string(FIND "${i}" "tests/oracle/upstream" at1)
        string(FIND "${i}" "${CMAKE_BINARY_DIR}/tests/oracle" at2)
        if(NOT at1 EQUAL -1 OR NOT at2 EQUAL -1)
          message(FATAL_ERROR "${t} has the test oracle's headers on its include path (${i}): only "
                              "gazpacho_oracle_508 may (tests/oracle/oracle_guard.cmake)")
        endif()
      endforeach()
    endif()
    set(libs "")
    if(NOT type STREQUAL "INTERFACE_LIBRARY")
      get_target_property(direct ${t} LINK_LIBRARIES)
      if(direct)
        list(APPEND libs ${direct})
      endif()
    endif()
    get_target_property(iface ${t} INTERFACE_LINK_LIBRARIES)
    if(iface)
      list(APPEND libs ${iface})
    endif()
    foreach(l IN LISTS libs)
      string(FIND "${l}" "gazpacho_oracle_508" at)
      if(NOT at EQUAL -1 AND NOT t STREQUAL "oracle_508")
        message(FATAL_ERROR "${t} links the test oracle (${l}): only oracle_508 may "
                            "(tests/oracle/oracle_guard.cmake; DESIGN-2-BUILD.md 2.4 (c))")
      endif()
    endforeach()
  endforeach()
  get_property(subdirs DIRECTORY ${dir} PROPERTY SUBDIRECTORIES)
  foreach(d IN LISTS subdirs)
    gz_oracle_guard(${d})
  endforeach()
endfunction()
gz_oracle_guard(${CMAKE_CURRENT_SOURCE_DIR})

if(TARGET oracle_508 AND TARGET gazpacho_signer)
  get_property(gz_oracle_shipped GLOBAL PROPERTY GZ_SIGNER_SHIPPED_TARGETS)
  list(REMOVE_ITEM gz_oracle_shipped oracle_508)
  set(gz_oracle_files $<TARGET_FILE:gazpacho_signer>)
  foreach(t IN LISTS gz_oracle_shipped)
    list(APPEND gz_oracle_files $<TARGET_FILE:${t}>)
  endforeach()
  add_test(NAME oracle_never_linked
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/oracle/never_linked.sh ${gz_oracle_files})
  add_test(NAME oracle_never_linked_sees_oracle
    COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/oracle/never_linked.sh --expect $<TARGET_FILE:oracle_508>)
endif()
