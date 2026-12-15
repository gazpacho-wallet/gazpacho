# Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
# file LICENSE.rst or https://cmake.org/licensing for details.

cmake_minimum_required(VERSION ${CMAKE_VERSION}) # this file comes with cmake

# If CMAKE_DISABLE_SOURCE_CHANGES is set to true and the source directory is an
# existing directory in our source tree, calling file(MAKE_DIRECTORY) on it
# would cause a fatal error, even though it would be a no-op.
if(NOT EXISTS "/root/gz/coordmerge/250/build-asan/libsodium-build/src/libsodium_ext")
  file(MAKE_DIRECTORY "/root/gz/coordmerge/250/build-asan/libsodium-build/src/libsodium_ext")
endif()
file(MAKE_DIRECTORY
  "/root/gz/coordmerge/250/build-asan/libsodium-build/src/libsodium_ext-build"
  "/root/gz/coordmerge/250/build-asan/libsodium"
  "/root/gz/coordmerge/250/build-asan/libsodium-build/tmp"
  "/root/gz/coordmerge/250/build-asan/libsodium-build/src/libsodium_ext-stamp"
  "/root/gz/coordmerge/250/build-asan/libsodium-build/src"
  "/root/gz/coordmerge/250/build-asan/libsodium-build/src/libsodium_ext-stamp"
)

set(configSubDirs )
foreach(subDir IN LISTS configSubDirs)
    file(MAKE_DIRECTORY "/root/gz/coordmerge/250/build-asan/libsodium-build/src/libsodium_ext-stamp/${subDir}")
endforeach()
if(cfgdir)
  file(MAKE_DIRECTORY "/root/gz/coordmerge/250/build-asan/libsodium-build/src/libsodium_ext-stamp${cfgdir}") # cfgdir has leading slash
endif()
