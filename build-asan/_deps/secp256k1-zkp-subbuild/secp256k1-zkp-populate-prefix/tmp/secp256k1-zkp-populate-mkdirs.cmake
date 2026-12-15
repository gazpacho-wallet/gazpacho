# Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
# file LICENSE.rst or https://cmake.org/licensing for details.

cmake_minimum_required(VERSION ${CMAKE_VERSION}) # this file comes with cmake

# If CMAKE_DISABLE_SOURCE_CHANGES is set to true and the source directory is an
# existing directory in our source tree, calling file(MAKE_DIRECTORY) on it
# would cause a fatal error, even though it would be a no-op.
if(NOT EXISTS "/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-src")
  file(MAKE_DIRECTORY "/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-src")
endif()
file(MAKE_DIRECTORY
  "/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-build"
  "/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-subbuild/secp256k1-zkp-populate-prefix"
  "/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-subbuild/secp256k1-zkp-populate-prefix/tmp"
  "/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-subbuild/secp256k1-zkp-populate-prefix/src/secp256k1-zkp-populate-stamp"
  "/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-subbuild/secp256k1-zkp-populate-prefix/src"
  "/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-subbuild/secp256k1-zkp-populate-prefix/src/secp256k1-zkp-populate-stamp"
)

set(configSubDirs )
foreach(subDir IN LISTS configSubDirs)
    file(MAKE_DIRECTORY "/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-subbuild/secp256k1-zkp-populate-prefix/src/secp256k1-zkp-populate-stamp/${subDir}")
endforeach()
if(cfgdir)
  file(MAKE_DIRECTORY "/root/gz/coordmerge/250/build-asan/_deps/secp256k1-zkp-subbuild/secp256k1-zkp-populate-prefix/src/secp256k1-zkp-populate-stamp${cfgdir}") # cfgdir has leading slash
endif()
