# The build's download helper (cmake/DownloadRetry.cmake), exercised offline with file:// URLs.
# Usage: cmake -DSOURCE_DIR=<repo root> -DTEST_DIR=<scratch> -P check-download-retry.cmake
cmake_minimum_required(VERSION 3.16)
file(REMOVE_RECURSE "${TEST_DIR}")
file(WRITE "${TEST_DIR}/source" "payload")
file(SHA256 "${TEST_DIR}/source" sha)

# A run of the helper in its own process, so that its fatal error can be checked.
file(WRITE "${TEST_DIR}/run.cmake" "
  include([[${SOURCE_DIR}/cmake/DownloadRetry.cmake]])
  tinto_download(\"\${URL}\" \"\${OUT}\" ${sha})
")
function(run url out)
  execute_process(COMMAND "${CMAKE_COMMAND}" "-DURL=${url}" "-DOUT=${out}"
    -DTINTO_DOWNLOAD_DELAY=0 -P "${TEST_DIR}/run.cmake"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
  set(result "${result}" PARENT_SCOPE)
  set(output "${output}" PARENT_SCOPE)
endfunction()

set(base "file://${TEST_DIR}")
if(CMAKE_HOST_WIN32)
  set(base "file:///${TEST_DIR}")
endif()

run("${base}/source" "${TEST_DIR}/out")
if(NOT result EQUAL 0 OR NOT EXISTS "${TEST_DIR}/out" OR output MATCHES "attempt")
  message(FATAL_ERROR "download failed: ${output}")
endif()
run("${base}/missing" "${TEST_DIR}/out")
if(NOT result EQUAL 0 OR output MATCHES "attempt")
  message(FATAL_ERROR "a file with the right hash was downloaded again: ${output}")
endif()
run("${base}/missing" "${TEST_DIR}/absent")
if(result EQUAL 0 OR NOT output MATCHES "attempt 5 of 5" OR EXISTS "${TEST_DIR}/absent")
  message(FATAL_ERROR "a failing download was not retried: ${output}")
endif()
file(WRITE "${TEST_DIR}/other" "different")
run("${base}/other" "${TEST_DIR}/wrong")
if(result EQUAL 0 OR NOT output MATCHES "attempt 5 of 5" OR EXISTS "${TEST_DIR}/wrong")
  message(FATAL_ERROR "a wrong hash was accepted or not retried: ${output}")
endif()

# A dependency archive goes through the same helper, and FetchContent then unpacks the local copy.
file(WRITE "${TEST_DIR}/fetch/dep/marker" "unpacked")
execute_process(COMMAND "${CMAKE_COMMAND}" -E tar cf "${TEST_DIR}/dep.tar" dep
  WORKING_DIRECTORY "${TEST_DIR}/fetch")
file(SHA256 "${TEST_DIR}/dep.tar" archive_sha)
file(WRITE "${TEST_DIR}/project/CMakeLists.txt" "
  cmake_minimum_required(VERSION 3.19)
  project(fetch NONE)
  include(FetchContent)
  include([[${SOURCE_DIR}/cmake/DownloadRetry.cmake]])
  tinto_declare_archive(dep \"\${URL}\" ${archive_sha})
  FetchContent_MakeAvailable(dep)
  if(NOT EXISTS \"\${dep_SOURCE_DIR}/marker\")
    message(FATAL_ERROR \"the archive was not unpacked\")
  endif()
")
function(configure url build)
  execute_process(COMMAND "${CMAKE_COMMAND}" -S "${TEST_DIR}/project" -B "${TEST_DIR}/${build}"
    "-DURL=${url}" -DTINTO_DOWNLOAD_DELAY=0 ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
  set(result "${result}" PARENT_SCOPE)
  set(output "${output}" PARENT_SCOPE)
endfunction()
configure("${base}/dep.tar" build-ok)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "fetching an archive failed: ${output}")
endif()
configure("${base}/absent/dep.tar" build-fail)
if(result EQUAL 0 OR NOT output MATCHES "attempt 5 of 5")
  message(FATAL_ERROR "a failing archive download was not retried: ${output}")
endif()
configure("${base}/absent/dep.tar" build-local "-DFETCHCONTENT_SOURCE_DIR_DEP=${TEST_DIR}/fetch/dep")
if(NOT result EQUAL 0 OR output MATCHES "attempt")
  message(FATAL_ERROR "a given source directory still downloaded: ${output}")
endif()

# No dependency bypasses the helper by handing FetchContent a remote archive.
file(GLOB build_files "${SOURCE_DIR}/CMakeLists.txt" "${SOURCE_DIR}/*/CMakeLists.txt"
  "${SOURCE_DIR}/cmake/*.cmake")
foreach(build_file IN LISTS build_files)
  file(READ "${build_file}" text)
  if(text MATCHES "[ \t\n]URL[ \t\n]+\"?(https?:|\\\$[{]sherpa_release)")
    message(FATAL_ERROR "${build_file}: a remote archive must use tinto_declare_archive")
  endif()
endforeach()
