# Builds a small program against an installed `result`: the test of the Conan recipe and of the
# vcpkg port, and CI's test of the CMake install.

cmake_minimum_required(VERSION 3.23)
project(test_package LANGUAGES CXX)

find_package(result REQUIRED CONFIG)

add_executable(test_package test_package.cpp)
target_link_libraries(test_package PRIVATE result::result)

enable_testing()
add_test(NAME test_package COMMAND test_package)
