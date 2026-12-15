# Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
# file LICENSE.rst or https://cmake.org/licensing for details.

cmake_minimum_required(VERSION ${CMAKE_VERSION}) # this file comes with cmake

if(EXISTS "/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-subbuild/secp256k1-zkp-populate-prefix/src/secp256k1-zkp-populate-stamp/secp256k1-zkp-populate-gitclone-lastrun.txt" AND EXISTS "/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-subbuild/secp256k1-zkp-populate-prefix/src/secp256k1-zkp-populate-stamp/secp256k1-zkp-populate-gitinfo.txt" AND
  "/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-subbuild/secp256k1-zkp-populate-prefix/src/secp256k1-zkp-populate-stamp/secp256k1-zkp-populate-gitclone-lastrun.txt" IS_NEWER_THAN "/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-subbuild/secp256k1-zkp-populate-prefix/src/secp256k1-zkp-populate-stamp/secp256k1-zkp-populate-gitinfo.txt")
  message(VERBOSE
    "Avoiding repeated git clone, stamp file is up to date: "
    "'/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-subbuild/secp256k1-zkp-populate-prefix/src/secp256k1-zkp-populate-stamp/secp256k1-zkp-populate-gitclone-lastrun.txt'"
  )
  return()
endif()

# Even at VERBOSE level, we don't want to see the commands executed, but
# enabling them to be shown for DEBUG may be useful to help diagnose problems.
cmake_language(GET_MESSAGE_LOG_LEVEL active_log_level)
if(active_log_level MATCHES "DEBUG|TRACE")
  set(maybe_show_command COMMAND_ECHO STDOUT)
else()
  set(maybe_show_command "")
endif()

execute_process(
  COMMAND ${CMAKE_COMMAND} -E rm -rf "/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-src"
  RESULT_VARIABLE error_code
  ${maybe_show_command}
)
if(error_code)
  message(FATAL_ERROR "Failed to remove directory: '/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-src'")
endif()

# try the clone 3 times in case there is an odd git clone issue
set(error_code 1)
set(number_of_tries 0)
while(error_code AND number_of_tries LESS 3)
  execute_process(
    COMMAND "/usr/bin/git"
            clone --no-checkout --config "advice.detachedHead=false" "https://github.com/BlockstreamResearch/secp256k1-zkp.git" "secp256k1-zkp-src"
    WORKING_DIRECTORY "/root/gz/coordmerge/250/build-asan/_deps"
    RESULT_VARIABLE error_code
    ${maybe_show_command}
  )
  math(EXPR number_of_tries "${number_of_tries} + 1")
endwhile()
if(number_of_tries GREATER 1)
  message(NOTICE "Had to git clone more than once: ${number_of_tries} times.")
endif()
if(error_code)
  message(FATAL_ERROR "Failed to clone repository: 'https://github.com/BlockstreamResearch/secp256k1-zkp.git'")
endif()

execute_process(
  COMMAND "/usr/bin/git"
          checkout "6152622613fdf1c5af6f31f74c427c4e9ee120ce" --
  WORKING_DIRECTORY "/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-src"
  RESULT_VARIABLE error_code
  ${maybe_show_command}
)
if(error_code)
  message(FATAL_ERROR "Failed to checkout tag: '6152622613fdf1c5af6f31f74c427c4e9ee120ce'")
endif()

set(init_submodules TRUE)
if(init_submodules)
  execute_process(
    COMMAND "/usr/bin/git" 
            submodule update --recursive --init 
    WORKING_DIRECTORY "/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-src"
    RESULT_VARIABLE error_code
    ${maybe_show_command}
  )
endif()
if(error_code)
  message(FATAL_ERROR "Failed to update submodules in: '/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-src'")
endif()

# Complete success, update the script-last-run stamp file:
#
execute_process(
  COMMAND ${CMAKE_COMMAND} -E copy "/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-subbuild/secp256k1-zkp-populate-prefix/src/secp256k1-zkp-populate-stamp/secp256k1-zkp-populate-gitinfo.txt" "/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-subbuild/secp256k1-zkp-populate-prefix/src/secp256k1-zkp-populate-stamp/secp256k1-zkp-populate-gitclone-lastrun.txt"
  RESULT_VARIABLE error_code
  ${maybe_show_command}
)
if(error_code)
  message(FATAL_ERROR "Failed to copy script-last-run stamp file: '/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-subbuild/secp256k1-zkp-populate-prefix/src/secp256k1-zkp-populate-stamp/secp256k1-zkp-populate-gitclone-lastrun.txt'")
endif()
