cmake_minimum_required(VERSION 3.21)

# The VERSION file at the repository root is the single source of the version.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" PROJECT_VERSION_STRING LIMIT_COUNT 1)
string(STRIP "${PROJECT_VERSION_STRING}" PROJECT_VERSION_STRING)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

project(<project> VERSION ${PROJECT_VERSION_STRING} LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)   # clangd reads build/<preset>/compile_commands.json

# Generates ${CMAKE_CURRENT_BINARY_DIR}/generated/version.hpp from the VERSION file.
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/generated/version.hpp"
  CONTENT "#pragma once\nnamespace <package> { inline constexpr const char* kVersion = \"@PROJECT_VERSION_STRING@\"; }\n"
  @ONLY)

add_executable(<package> src/main.cpp)
target_include_directories(<package> PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_options(<package> PRIVATE
  $<$<CXX_COMPILER_ID:MSVC>:/W4>
  $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic>)

include(CTest)
