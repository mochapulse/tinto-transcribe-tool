# file(DOWNLOAD) with retries, also for HTTP errors (rate limits, 5xx). The hash is checked here
# because file(DOWNLOAD EXPECTED_HASH) would stop the configure on the first failed attempt.
# A file that already has the expected hash is not downloaded again.
# A transfer may take as long as it needs; it is given up after 60 seconds without data.
# TINTO_DOWNLOAD_DELAY is the wait before the second attempt, in seconds; it doubles each time.
function(tinto_download url destination sha256)
  set(delay 5)
  if(DEFINED TINTO_DOWNLOAD_DELAY)
    set(delay "${TINTO_DOWNLOAD_DELAY}")
  endif()
  foreach(attempt RANGE 1 5)
    if(EXISTS "${destination}")
      file(SHA256 "${destination}" actual)
      if(actual STREQUAL sha256)
        return()
      endif()
      file(REMOVE "${destination}")
    endif()
    file(DOWNLOAD "${url}" "${destination}" TLS_VERIFY ON INACTIVITY_TIMEOUT 60
      STATUS status)
    list(GET status 0 code)
    if(code EQUAL 0)
      file(SHA256 "${destination}" actual)
      if(actual STREQUAL sha256)
        return()
      endif()
      set(reason "SHA256 is ${actual}, expected ${sha256}")
    else()
      set(reason "${status}")
    endif()
    file(REMOVE "${destination}")
    message(STATUS "Download attempt ${attempt} of 5 failed: ${url} (${reason})")
    if(attempt LESS 5)
      execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep ${delay})
      math(EXPR delay "${delay} * 2")
    endif()
  endforeach()
  message(FATAL_ERROR "Could not download ${url}: ${reason}")
endfunction()

# Declares a FetchContent archive that was downloaded with the retries above: FetchContent on its
# own gives up at once on an HTTP error. Nothing is downloaded when the source directory is given
# (FETCHCONTENT_SOURCE_DIR_<NAME>) or FetchContent is fully disconnected.
function(tinto_declare_archive name url sha256)
  string(TOUPPER "${name}" upper)
  get_filename_component(file "${url}" NAME)
  set(archive "${CMAKE_BINARY_DIR}/_deps/downloads/${file}")
  if(NOT FETCHCONTENT_SOURCE_DIR_${upper} AND NOT FETCHCONTENT_FULLY_DISCONNECTED)
    tinto_download("${url}" "${archive}" "${sha256}")
  endif()
  FetchContent_Declare(${name} URL "${archive}" URL_HASH "SHA256=${sha256}")
endfunction()
