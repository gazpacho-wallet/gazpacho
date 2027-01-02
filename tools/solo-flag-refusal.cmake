# The solo tree's switch is no flag (docs/design-2026-12/SOLO-SWITCHES.md 7, step 7; D-switch8-1). The test builds' own
# copies of the libraries that hold its locks are targets of their own, and what opens them is given to those targets and
# to nothing else. The same names given to the whole build, by a flag, the environment or a directory's options, would
# open the locks of the libraries people install: the configure stops here. So would a copy's archive among the options of
# a link line, ahead of the library people install. What gets past it (a flag put in by a compiler's wrapper, a file of
# options) meets a compile error: for the macro, core/tree/include/gazpacho/tree.h; for the node's older switch
# GZ_CT_SOLO, core/node/chanterms.h. The signer's older switch GZ_SG_SOLO_HOLD has none: here alone is it refused.
#
#   gz_solo_refuse_flags()     at the top, before anything is configured: every CMAKE_ variable (CMAKE_C_FLAGS, the
#                              flags of each configuration, the compiler's own arguments, its launcher, the rules), the
#                              environment CMake reads them from, and the options of the top-level folder so far
#   gz_solo_refuse_targets()   at the end: every folder of the project and every target of it, and the mark of the
#                              copies' users (GZ_SOLO_COPIES) on a target that is none of them
#
# tests/isolation/check_solo_refused.py (ctest solo_flag_refused) tries each way and sees each refused.

# In flags: the macro of the copies, their mark, and the two older switches of a test library and of one signer test.
set(GZ_SOLO_IN_FLAGS "GZ_SOLO_TEST_BUILD|GZ_SOLO_COPY_NOT_A_RELEASE|GZ_CT_SOLO|GZ_SG_SOLO_HOLD")
# On a target: the macro and the mark. The two older switches are given to known targets, each on a line of its own.
set(GZ_SOLO_ON_TARGETS "GZ_SOLO_TEST_BUILD|GZ_SOLO_COPY_NOT_A_RELEASE")
# In the options of a link line: the copies and what stands on them. They are linked as libraries, by their own targets.
set(GZ_SOLO_IN_LINKS "gazpacho_(tree|signer|signer_vectors|funding|node_test|program_test)_solo")
# The targets that may be marked with gz_solo_copies() (tests/isolation/check_solo_copies.py, MAY and TWIN).
set(GZ_SOLO_MAY "^(${GZ_SOLO_IN_LINKS}|gazpacho-test-solo|test_node_solo|test_[a-z0-9_]+_solocopy)$")

function(gz_solo_refused where)
  message(FATAL_ERROR "the solo tree's switch is refused: ${where} names it. Only the test builds' own copies "
                      "are compiled with it, each by its own line; no flag opens the libraries people install.")
endfunction()

function(gz_solo_refuse_folder dir)
  foreach(p COMPILE_DEFINITIONS COMPILE_OPTIONS)
    get_property(v DIRECTORY "${dir}" PROPERTY ${p})
    if("${v}" MATCHES "${GZ_SOLO_IN_FLAGS}")
      gz_solo_refused("${p} of the folder ${dir}")
    endif()
  endforeach()
  get_property(v DIRECTORY "${dir}" PROPERTY LINK_OPTIONS)
  if("${v}" MATCHES "${GZ_SOLO_IN_LINKS}")
    gz_solo_refused("LINK_OPTIONS of the folder ${dir}")
  endif()
endfunction()

function(gz_solo_refuse_flags)
  get_cmake_property(names VARIABLES)
  foreach(n ${names})
    if(n MATCHES "^CMAKE_" AND NOT n MATCHES "^CMAKE_MATCH_" AND "${${n}}" MATCHES "${GZ_SOLO_IN_FLAGS}")
      gz_solo_refused("${n}")
    endif()
    if(n MATCHES "^CMAKE_.*(LINKER_FLAGS|STANDARD_LIBRARIES|LINK_EXECUTABLE)" AND "${${n}}" MATCHES "${GZ_SOLO_IN_LINKS}")
      gz_solo_refused("${n}")
    endif()
  endforeach()
  foreach(n CFLAGS CPPFLAGS CC LDFLAGS)
    if("$ENV{${n}}" MATCHES "${GZ_SOLO_IN_FLAGS}|${GZ_SOLO_IN_LINKS}")
      gz_solo_refused("the environment's ${n}")
    endif()
  endforeach()
  gz_solo_refuse_folder("${CMAKE_SOURCE_DIR}")
endfunction()

function(gz_solo_refuse_under dir)
  gz_solo_refuse_folder("${dir}")
  get_property(targets DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)
  foreach(t ${targets})
    get_target_property(copy ${t} GZ_SOLO_COPIES)
    if(copy AND NOT t MATCHES "${GZ_SOLO_MAY}")
      gz_solo_refused("GZ_SOLO_COPIES of ${t}")
    endif()
    get_target_property(type ${t} TYPE)
    foreach(p LINK_OPTIONS LINK_FLAGS INTERFACE_LINK_OPTIONS)
      if(type STREQUAL "INTERFACE_LIBRARY" AND NOT p STREQUAL "INTERFACE_LINK_OPTIONS")
        continue()
      endif()
      get_target_property(v ${t} ${p})
      if("${v}" MATCHES "${GZ_SOLO_IN_LINKS}")
        gz_solo_refused("${p} of ${t}")
      endif()
    endforeach()
    if(t MATCHES "${GZ_SOLO_MAY}")
      continue()
    endif()
    set(props INTERFACE_COMPILE_DEFINITIONS INTERFACE_COMPILE_OPTIONS)
    if(NOT type STREQUAL "INTERFACE_LIBRARY")
      list(APPEND props COMPILE_DEFINITIONS COMPILE_OPTIONS COMPILE_FLAGS)
    endif()
    foreach(p ${props})
      get_target_property(v ${t} ${p})
      if("${v}" MATCHES "${GZ_SOLO_ON_TARGETS}")
        gz_solo_refused("${p} of ${t}")
      endif()
    endforeach()
  endforeach()
  get_property(below DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
  foreach(d ${below})
    gz_solo_refuse_under("${d}")
  endforeach()
endfunction()

function(gz_solo_refuse_targets)
  gz_solo_refuse_flags()      # again: a folder read since may have changed them
  gz_solo_refuse_under("${CMAKE_SOURCE_DIR}")
endfunction()
