# The test oracle stays out of the signer and of every shipped program
# (DESIGN-2-BUILD.md 2.4 (c), piece B5). Included at the end of the top-level
# CMakeLists.txt, once every directory has been added.
#
# The guard that counts is the second one, on the linked files: CTest
# oracle_never_linked runs tests/oracle/never_linked.sh, after the build, on
# libgazpacho_signer.a, every shipped program (vectors_guard.cmake's list,
# less oracle_508, the oracle's own driver) and every shared library of this
# tree. None may hold any symbol of #508's factory.c or factory_payout.c,
# which rename_508.sh renamed gz_oracle508_* in the compiled objects, nor
# factory_payout.c's functions under their upstream names (a copied source).
# No build trick gets past it: it reads what was linked. CTest
# oracle_never_linked_sees_oracle proves it sees them where they are: in
# oracle_508. CTest oracle_bypasses builds each known way round this file
# and shows that never_linked.sh fails on it.
#
# This file is the early warning, at configure time, for every target of
# every directory (and every imported target visible from the top level,
# CMake 3.21 and later):
#   - only gazpacho_oracle_508 may list a source under tests/oracle/upstream/,
#     or a source with the SHA-256 of one of those files (a copy), or name
#     the folder or the library in a source entry ($<TARGET_OBJECTS:...>);
#   - only oracle_508 may link gazpacho_oracle_508, by name, through an ALIAS
#     (resolved), or through an imported target whose location or objects
#     name the oracle; a library that links it is refused too;
#   - no target may name the oracle's library, its folder or its build
#     folder in its link options or link flags;
#   - only gazpacho_oracle_508 may put tests/oracle/upstream/ or the oracle's
#     assembled header folder on its include path.
# tools/check-signer-boundary.sh also refuses any build file outside
# tests/oracle/ that names gazpacho_oracle_508 or tests/oracle/upstream.

set(GZ_ORACLE_UPSTREAM_DIR ${CMAKE_CURRENT_LIST_DIR}/upstream)
set(GZ_ORACLE_BUILD_DIR ${CMAKE_BINARY_DIR}/tests/oracle)
file(GLOB_RECURSE gz_oracle_vendored LIST_DIRECTORIES false ${GZ_ORACLE_UPSTREAM_DIR}/*)
set(GZ_ORACLE_VENDORED_SUMS "")
foreach(f IN LISTS gz_oracle_vendored)
  file(SHA256 ${f} sum)
  list(APPEND GZ_ORACLE_VENDORED_SUMS ${sum})
endforeach()

# Does a string name the oracle (its library, its sources, its build folder)?
function(gz_oracle_names out s)
  set(hit FALSE)
  foreach(needle "gazpacho_oracle_508" "tests/oracle/upstream" "${GZ_ORACLE_UPSTREAM_DIR}" "${GZ_ORACLE_BUILD_DIR}/")
    string(FIND "${s}" "${needle}" at)
    if(NOT at EQUAL -1)
      set(hit TRUE)
    endif()
  endforeach()
  set(${out} ${hit} PARENT_SCOPE)
endfunction()

# A link item that is, or resolves to, the oracle's library.
function(gz_oracle_link_item out item)
  set(hit FALSE)
  if(item MATCHES "^\\$<LINK_ONLY:(.*)>$")
    set(item "${CMAKE_MATCH_1}")
  endif()
  gz_oracle_names(named "${item}")
  if(named)
    set(hit TRUE)
  elseif(TARGET "${item}")
    get_target_property(real "${item}" ALIASED_TARGET)
    if(NOT real)
      set(real "${item}")
    endif()
    if(real STREQUAL "gazpacho_oracle_508")
      set(hit TRUE)
    else()
      get_target_property(imported "${real}" IMPORTED)
      if(imported)
        gz_oracle_imported(hit "${real}")
      endif()
    endif()
  endif()
  set(${out} ${hit} PARENT_SCOPE)
endfunction()

# An imported target whose files are the oracle's.
function(gz_oracle_imported out t)
  set(hit FALSE)
  get_target_property(type ${t} TYPE)
  set(props IMPORTED_LOCATION IMPORTED_IMPLIB IMPORTED_OBJECTS INTERFACE_LINK_LIBRARIES INTERFACE_LINK_OPTIONS
            INTERFACE_SOURCES INTERFACE_INCLUDE_DIRECTORIES)
  foreach(c ${CMAKE_CONFIGURATION_TYPES} ${CMAKE_BUILD_TYPE} Debug Release RelWithDebInfo MinSizeRel)
    string(TOUPPER "${c}" C)
    list(APPEND props IMPORTED_LOCATION_${C} IMPORTED_IMPLIB_${C} IMPORTED_OBJECTS_${C})
  endforeach()
  foreach(p IN LISTS props)
    if(type STREQUAL "INTERFACE_LIBRARY" AND p MATCHES "^IMPORTED_(LOCATION|IMPLIB)")
      continue()
    endif()
    get_target_property(v ${t} ${p})
    if(v)
      gz_oracle_names(named "${v}")
      if(named)
        set(hit TRUE)
      endif()
    endif()
  endforeach()
  set(${out} ${hit} PARENT_SCOPE)
endfunction()

function(gz_oracle_refuse t what)
  message(FATAL_ERROR "${t} ${what}: only gazpacho_oracle_508 may compile the test oracle and only oracle_508 "
                      "may link it (tests/oracle/oracle_guard.cmake; DESIGN-2-BUILD.md 2.4 (c))")
endfunction()

function(gz_oracle_guard dir)
  get_property(targets DIRECTORY ${dir} PROPERTY BUILDSYSTEM_TARGETS)
  if(NOT CMAKE_VERSION VERSION_LESS 3.21)
    get_property(imported_targets DIRECTORY ${dir} PROPERTY IMPORTED_TARGETS)
    foreach(t IN LISTS imported_targets)
      # a directory's own imported targets are not visible from here: the
      # linked-file check covers them
      if(NOT TARGET ${t})
        continue()
      endif()
      gz_oracle_imported(hit ${t})
      if(hit)
        gz_oracle_refuse(${t} "is an imported target of the test oracle's files")
      endif()
    endforeach()
  endif()
  foreach(t IN LISTS targets)
    get_target_property(type ${t} TYPE)
    get_target_property(tdir ${t} SOURCE_DIR)
    set(iface_only FALSE)
    if(type STREQUAL "INTERFACE_LIBRARY")
      set(iface_only TRUE)
    endif()
    set(srcs "")
    set(incs "")
    set(libs "")
    set(opts "")
    if(NOT iface_only)
      foreach(p SOURCES INCLUDE_DIRECTORIES LINK_LIBRARIES LINK_OPTIONS LINK_FLAGS STATIC_LIBRARY_OPTIONS)
        get_target_property(v ${t} ${p})
        if(NOT v)
          continue()
        endif()
        if(p STREQUAL "SOURCES")
          list(APPEND srcs ${v})
        elseif(p STREQUAL "INCLUDE_DIRECTORIES")
          list(APPEND incs ${v})
        elseif(p STREQUAL "LINK_LIBRARIES")
          list(APPEND libs ${v})
        else()
          list(APPEND opts ${v})
        endif()
      endforeach()
    endif()
    foreach(p INTERFACE_SOURCES INTERFACE_INCLUDE_DIRECTORIES INTERFACE_LINK_LIBRARIES INTERFACE_LINK_OPTIONS)
      get_target_property(v ${t} ${p})
      if(NOT v)
        continue()
      endif()
      if(p STREQUAL "INTERFACE_SOURCES")
        list(APPEND srcs ${v})
      elseif(p STREQUAL "INTERFACE_INCLUDE_DIRECTORIES")
        list(APPEND incs ${v})
      elseif(p STREQUAL "INTERFACE_LINK_LIBRARIES")
        list(APPEND libs ${v})
      else()
        list(APPEND opts ${v})
      endif()
    endforeach()
    if(NOT t STREQUAL "gazpacho_oracle_508")
      foreach(f IN LISTS srcs)
        gz_oracle_names(named "${f}")
        if(IS_ABSOLUTE "${f}")
          set(abs "${f}")
        else()
          set(abs "${tdir}/${f}")
        endif()
        get_filename_component(abs "${abs}" ABSOLUTE)
        gz_oracle_names(named_abs "${abs}")
        set(copy FALSE)
        if(NOT f MATCHES "\\$<" AND EXISTS "${abs}" AND NOT IS_DIRECTORY "${abs}")
          file(SHA256 "${abs}" sum)
          if(sum IN_LIST GZ_ORACLE_VENDORED_SUMS)
            set(copy TRUE)
          endif()
        endif()
        if(named OR named_abs OR copy)
          gz_oracle_refuse(${t} "compiles the test oracle (${f})")
        endif()
      endforeach()
      foreach(i IN LISTS incs)
        gz_oracle_names(named "${i}")
        if(named)
          gz_oracle_refuse(${t} "has the test oracle's headers on its include path (${i})")
        endif()
      endforeach()
    endif()
    if(NOT t STREQUAL "oracle_508")
      foreach(l IN LISTS libs)
        gz_oracle_link_item(hit "${l}")
        if(hit)
          gz_oracle_refuse(${t} "links the test oracle (${l})")
        endif()
      endforeach()
    endif()
    foreach(o IN LISTS opts)
      gz_oracle_names(named "${o}")
      if(named)
        gz_oracle_refuse(${t} "names the test oracle in its link options (${o})")
      endif()
    endforeach()
  endforeach()
  get_property(subdirs DIRECTORY ${dir} PROPERTY SUBDIRECTORIES)
  foreach(d IN LISTS subdirs)
    gz_oracle_guard(${d})
  endforeach()
endfunction()
gz_oracle_guard(${CMAKE_SOURCE_DIR})

# The linked-file check. Shared and module libraries of this tree are read
# too (there are none today); the fetched dependencies' are not ours.
function(gz_oracle_shared_libs out dir)
  set(found "")
  get_property(targets DIRECTORY ${dir} PROPERTY BUILDSYSTEM_TARGETS)
  foreach(t IN LISTS targets)
    get_target_property(type ${t} TYPE)
    get_target_property(src ${t} SOURCE_DIR)
    if(type MATCHES "^(SHARED|MODULE)_LIBRARY$" AND NOT src MATCHES "/_deps/")
      list(APPEND found ${t})
    endif()
  endforeach()
  get_property(subdirs DIRECTORY ${dir} PROPERTY SUBDIRECTORIES)
  foreach(d IN LISTS subdirs)
    gz_oracle_shared_libs(sub ${d})
    list(APPEND found ${sub})
  endforeach()
  set(${out} ${found} PARENT_SCOPE)
endfunction()

if(TARGET oracle_508 AND TARGET gazpacho_signer)
  get_property(gz_oracle_shipped GLOBAL PROPERTY GZ_SIGNER_SHIPPED_TARGETS)
  list(REMOVE_ITEM gz_oracle_shipped oracle_508)
  gz_oracle_shared_libs(gz_oracle_shared ${CMAKE_SOURCE_DIR})
  set(gz_oracle_files $<TARGET_FILE:gazpacho_signer>)
  foreach(t IN LISTS gz_oracle_shipped gz_oracle_shared)
    list(APPEND gz_oracle_files $<TARGET_FILE:${t}>)
  endforeach()
  add_test(NAME oracle_never_linked
    COMMAND sh ${CMAKE_CURRENT_LIST_DIR}/never_linked.sh --oracle $<TARGET_FILE:gazpacho_oracle_508> ${gz_oracle_files})
  add_test(NAME oracle_never_linked_sees_oracle
    COMMAND sh ${CMAKE_CURRENT_LIST_DIR}/never_linked.sh --oracle $<TARGET_FILE:gazpacho_oracle_508>
            --expect $<TARGET_FILE:oracle_508>)
endif()
