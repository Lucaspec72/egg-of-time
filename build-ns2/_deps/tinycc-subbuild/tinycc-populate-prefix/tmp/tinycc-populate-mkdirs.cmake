# Distributed under the OSI-approved BSD 3-Clause License.  See accompanying
# file Copyright.txt or https://cmake.org/licensing for details.

cmake_minimum_required(VERSION ${CMAKE_VERSION}) # this file comes with cmake

# If CMAKE_DISABLE_SOURCE_CHANGES is set to true and the source directory is an
# existing directory in our source tree, calling file(MAKE_DIRECTORY) on it
# would cause a fatal error, even though it would be a no-op.
if(NOT EXISTS "/work/Chrono Trigger EoT NX2/egg-of-time/build-ns2/_deps/tinycc-src")
  file(MAKE_DIRECTORY "/work/Chrono Trigger EoT NX2/egg-of-time/build-ns2/_deps/tinycc-src")
endif()
file(MAKE_DIRECTORY
  "/work/Chrono Trigger EoT NX2/egg-of-time/build-ns2/_deps/tinycc-build"
  "/mnt/host/c/Users/Lucas/Documents/GitHub/egg-of-time/build-ns2/_deps/tinycc-subbuild/tinycc-populate-prefix"
  "/mnt/host/c/Users/Lucas/Documents/GitHub/egg-of-time/build-ns2/_deps/tinycc-subbuild/tinycc-populate-prefix/tmp"
  "/mnt/host/c/Users/Lucas/Documents/GitHub/egg-of-time/build-ns2/_deps/tinycc-subbuild/tinycc-populate-prefix/src/tinycc-populate-stamp"
  "/mnt/host/c/Users/Lucas/Documents/GitHub/egg-of-time/build-ns2/_deps/tinycc-subbuild/tinycc-populate-prefix/src"
  "/mnt/host/c/Users/Lucas/Documents/GitHub/egg-of-time/build-ns2/_deps/tinycc-subbuild/tinycc-populate-prefix/src/tinycc-populate-stamp"
)

set(configSubDirs )
foreach(subDir IN LISTS configSubDirs)
    file(MAKE_DIRECTORY "/mnt/host/c/Users/Lucas/Documents/GitHub/egg-of-time/build-ns2/_deps/tinycc-subbuild/tinycc-populate-prefix/src/tinycc-populate-stamp/${subDir}")
endforeach()
if(cfgdir)
  file(MAKE_DIRECTORY "/mnt/host/c/Users/Lucas/Documents/GitHub/egg-of-time/build-ns2/_deps/tinycc-subbuild/tinycc-populate-prefix/src/tinycc-populate-stamp${cfgdir}") # cfgdir has leading slash
endif()
