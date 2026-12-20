# `cmake -P` scripts do not inherit the project policies (CMP0054, CMP0057, ...); pin them. string(JSON) needs 3.19.
cmake_minimum_required(VERSION 3.19)
# The sandbox is not a release artifact: no install() rule names it, and a real install of
# the build tree contains no sandbox file. Inputs: SOURCE_DIR and BUILD_DIR.
file(GLOB_RECURSE sandbox_cmake "${SOURCE_DIR}/tools/sandbox/CMakeLists.txt")
if(NOT sandbox_cmake)
  message(FATAL_ERROR "check-not-installed: tools/sandbox/CMakeLists.txt not found")
endif()
foreach(file IN LISTS sandbox_cmake)
  file(STRINGS "${file}" installs REGEX "^[ \t]*install[ \t]*\\(")
  if(installs)
    message(FATAL_ERROR "check-not-installed: ${file} has an install rule: ${installs}")
  endif()
endforeach()

set(prefix "${BUILD_DIR}/sandbox-install-check")
file(REMOVE_RECURSE "${prefix}")
# The release archive is the TintoRuntime component (see .github/workflows/ci.yml).
execute_process(COMMAND "${CMAKE_COMMAND}" --install "${BUILD_DIR}" --prefix "${prefix}"
    --component TintoRuntime
  RESULT_VARIABLE rc OUTPUT_QUIET ERROR_VARIABLE err)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "check-not-installed: cmake --install failed: ${err}")
endif()
file(GLOB_RECURSE installed "${prefix}/*")
if(NOT installed)
  message(FATAL_ERROR "check-not-installed: the install tree is empty; the check is vacuous")
endif()
foreach(file IN LISTS installed)
  file(RELATIVE_PATH relative "${prefix}" "${file}")
  if(relative MATCHES "sandbox")
    message(FATAL_ERROR "check-not-installed: the install contains ${relative}")
  endif()
endforeach()
file(REMOVE_RECURSE "${prefix}")
message(STATUS "check-not-installed: no sandbox file among ${installed}")
