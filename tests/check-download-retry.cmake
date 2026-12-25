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
