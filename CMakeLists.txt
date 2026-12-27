# CMake build of `result`, for projects that don't use cx: the header-only library as the target
# result::result, its installation with a CMake package (find_package(result)), and, when this is
# the top-level project, the tests, examples and benchmarks.
#
#   cmake -B build -DCMAKE_BUILD_TYPE=Release
#   cmake --build build && ctest --test-dir build
#   cmake --install build --prefix <dir>
#
# As a subproject (add_subdirectory or FetchContent), only the library target is defined.
#
# The version comes from cx.toml, which stays the only place it is written.

cmake_minimum_required(VERSION 3.23)

file(READ "${CMAKE_CURRENT_LIST_DIR}/cx.toml" _result_manifest)
if(NOT _result_manifest MATCHES "\nversion = \"([0-9]+\\.[0-9]+\\.[0-9]+)\"")
  message(FATAL_ERROR "result: no version found in cx.toml")
endif()
set(_result_version "${CMAKE_MATCH_1}")

project(result
  VERSION "${_result_version}"
  DESCRIPTION "Error handling for C++20: Result, Option and errors with context, with early return and std::expected interop"
  HOMEPAGE_URL "https://github.com/AKJ7/result"
  LANGUAGES CXX)

include(CMakeDependentOption)
include(GNUInstallDirs)

option(RESULT_INSTALL "Generate the install target" ${PROJECT_IS_TOP_LEVEL})
cmake_dependent_option(RESULT_BUILD_TESTS "Build the tests" ON "PROJECT_IS_TOP_LEVEL" OFF)
cmake_dependent_option(RESULT_BUILD_EXAMPLES "Build the examples" OFF "PROJECT_IS_TOP_LEVEL" OFF)
cmake_dependent_option(RESULT_BUILD_BENCHMARKS "Build the benchmarks" OFF "PROJECT_IS_TOP_LEVEL" OFF)
option(RESULT_WARNINGS_AS_ERRORS "Treat warnings as errors in the tests, examples and benchmarks" OFF)

# --- The library

add_library(result INTERFACE)
add_library(result::result ALIAS result)
target_compile_features(result INTERFACE cxx_std_20)
target_sources(result INTERFACE
  FILE_SET HEADERS
  BASE_DIRS "${CMAKE_CURRENT_SOURCE_DIR}/include"
  FILES
    include/result/bracket.hpp
    include/result/coro.hpp
    include/result/diagnosed.hpp
    include/result/detail/collect.hpp
    include/result/detail/combine.hpp
    include/result/detail/config.hpp
    include/result/detail/debug.hpp
    include/result/detail/deref.hpp
    include/result/detail/interop.hpp
    include/result/detail/iter.hpp
    include/result/detail/located_format.hpp
    include/result/detail/macro_config.hpp
    include/result/detail/panic.hpp
    include/result/detail/storage.hpp
    include/result/detail/tags.hpp
    include/result/detail/try.hpp
    include/result/detail/type_name.hpp
    include/result/error.hpp
    include/result/lazy.hpp
    include/result/macros.hpp
    include/result/option.hpp
    include/result/result.hpp
    include/result/testing.hpp)

# --- Installation: headers, the CMake package, the module interface unit and the debugger support

if(RESULT_INSTALL)
  include(CMakePackageConfigHelpers)

  set(RESULT_CMAKE_DIR "${CMAKE_INSTALL_DATADIR}/cmake/result"
      CACHE STRING "Where to install the CMake package files, relative to the prefix")
  set(RESULT_DATA_DIR "${CMAKE_INSTALL_DATADIR}/result")

  install(TARGETS result EXPORT result-targets FILE_SET HEADERS)
  install(EXPORT result-targets NAMESPACE result:: DESTINATION "${RESULT_CMAKE_DIR}")

  configure_package_config_file(cmake/result-config.cmake.in
    "${PROJECT_BINARY_DIR}/result-config.cmake"
    INSTALL_DESTINATION "${RESULT_CMAKE_DIR}"
    PATH_VARS RESULT_DATA_DIR)
  # Header-only: the package fits every architecture.
  write_basic_package_version_file("${PROJECT_BINARY_DIR}/result-config-version.cmake"
    COMPATIBILITY SameMajorVersion
    ARCH_INDEPENDENT)
  install(FILES
    "${PROJECT_BINARY_DIR}/result-config.cmake"
    "${PROJECT_BINARY_DIR}/result-config-version.cmake"
    DESTINATION "${RESULT_CMAKE_DIR}")

  install(FILES modules/result.cppm DESTINATION "${RESULT_DATA_DIR}/modules")
  install(DIRECTORY tools/gdb tools/lldb tools/natvis DESTINATION "${RESULT_DATA_DIR}")
  install(FILES LICENSE DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/result")
endif()

# --- Tests, examples and benchmarks

if(NOT (RESULT_BUILD_TESTS OR RESULT_BUILD_EXAMPLES OR RESULT_BUILD_BENCHMARKS))
  return()
endif()

set(CMAKE_CXX_EXTENSIONS OFF)

# The warnings of cx's `strict` lint level.
function(result_add_program target)
  add_executable("${target}" ${ARGN})
  target_link_libraries("${target}" PRIVATE result::result)
  if(MSVC)
    target_compile_options("${target}" PRIVATE /W4 /permissive- /utf-8
                                               $<$<BOOL:${RESULT_WARNINGS_AS_ERRORS}>:/WX>)
  else()
    target_compile_options("${target}" PRIVATE
      -Wall -Wextra -Wpedantic -Wconversion -Wimplicit-fallthrough -Wnon-virtual-dtor
      -Woverloaded-virtual -Wshadow -Wsign-conversion
      $<$<BOOL:${RESULT_WARNINGS_AS_ERRORS}>:-Werror>)
  endif()
endfunction()

include(FetchContent)

if(RESULT_BUILD_TESTS)
  enable_testing()
  find_package(GTest 1.14 CONFIG QUIET)
  if(NOT GTest_FOUND)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set(BUILD_GMOCK ON CACHE BOOL "" FORCE)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_Declare(googletest
      GIT_REPOSITORY https://github.com/google/googletest
      GIT_TAG v1.17.0
      GIT_SHALLOW TRUE
      SYSTEM)
    FetchContent_MakeAvailable(googletest)
  endif()
  include(GoogleTest)

  # Every file is its own test program, as with cx: some define RESULT_NO_EXCEPTIONS or
  # RESULT_NO_FORMAT, which every translation unit of a program must agree on.
  file(GLOB _result_tests CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp")
  foreach(source IN LISTS _result_tests)
    get_filename_component(name "${source}" NAME_WE)
    result_add_program("test_${name}" "${source}")
    target_include_directories("test_${name}" PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    target_link_libraries("test_${name}" PRIVATE
      GTest::gtest_main $<TARGET_NAME_IF_EXISTS:GTest::gmock>)
    gtest_discover_tests("test_${name}" DISCOVERY_MODE PRE_TEST)
  endforeach()
endif()

if(RESULT_BUILD_EXAMPLES)
  file(GLOB _result_examples CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/examples/*.cpp")
  foreach(source IN LISTS _result_examples)
    get_filename_component(name "${source}" NAME_WE)
    # The `testing` example is a test suite: it needs the GoogleTest and GoogleMock of the tests.
    if(name STREQUAL "testing" AND NOT TARGET GTest::gmock)
      message(STATUS "result: skipping the example `testing`, which needs RESULT_BUILD_TESTS and GoogleMock")
      continue()
    endif()
    result_add_program("example_${name}" "${source}")
    if(name STREQUAL "testing")
      target_link_libraries("example_${name}" PRIVATE GTest::gtest GTest::gmock)
    endif()
  endforeach()
endif()

if(RESULT_BUILD_BENCHMARKS)
  find_package(benchmark 1.8 CONFIG QUIET)
  if(NOT benchmark_FOUND)
    set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
    set(BENCHMARK_ENABLE_GTEST_TESTS OFF CACHE BOOL "" FORCE)
    set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(benchmark
      GIT_REPOSITORY https://github.com/google/benchmark
      GIT_TAG v1.10.0
      GIT_SHALLOW TRUE
      SYSTEM)
    FetchContent_MakeAvailable(benchmark)
  endif()

  file(GLOB _result_benches CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/benches/*.cpp")
  foreach(source IN LISTS _result_benches)
    get_filename_component(name "${source}" NAME_WE)
    result_add_program("bench_${name}" "${source}")
    target_link_libraries("bench_${name}" PRIVATE benchmark::benchmark)
  endforeach()
endif()
