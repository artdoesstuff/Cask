cmake_minimum_required(VERSION 3.16)
project(Cask VERSION 1.1.0 LANGUAGES CXX)

option(CASK_BUILD_TESTS "Build the Cask unit test suite" ON)
option(CASK_BUILD_EXAMPLES "Build Cask usage examples" ON)

add_library(Cask INTERFACE)
add_library(Cask::Cask ALIAS Cask)

target_include_directories(Cask INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<INSTALL_INTERFACE:include>
)
target_compile_features(Cask INTERFACE cxx_std_17)

if(CASK_BUILD_TESTS AND CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    enable_testing()
    add_executable(cask_tests tests/test_cask.cpp)
    target_link_libraries(cask_tests PRIVATE Cask::Cask)
    if(MSVC)
        target_compile_options(cask_tests PRIVATE /W4 /WX /permissive-)
    else()
        target_compile_options(cask_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -Wconversion -Wshadow)
    endif()
    add_test(NAME cask_tests COMMAND cask_tests)
endif()

if(CASK_BUILD_EXAMPLES AND CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    add_executable(cask_basic_example examples/basic_usage.cpp)
    target_link_libraries(cask_basic_example PRIVATE Cask::Cask)
    if(MSVC)
        target_compile_options(cask_basic_example PRIVATE /W4 /WX /permissive-)
    else()
        target_compile_options(cask_basic_example PRIVATE -Wall -Wextra -Wpedantic -Werror -Wconversion -Wshadow)
    endif()
endif()
