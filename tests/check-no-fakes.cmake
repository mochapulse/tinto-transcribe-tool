# `cmake -P` scripts do not inherit the project policies (CMP0054, CMP0057, ...); pin them. string(JSON) needs 3.19.
cmake_minimum_required(VERSION 3.19)
# Product binary check (T25): the shipped `tinto` must not contain the fake backends or their
# TINTO_TEST_FAKE_* hooks; those live in the test-only `tinto-fake`.
#
# Usage: cmake -DTINTO_EXE=<tinto> [-DTINTO_FAKE_EXE=<tinto-fake>] -P check-no-fakes.cmake
# When TINTO_FAKE_EXE is given the check also proves it can see the markers there, so a
# passing result is never vacuous.

if(NOT TINTO_EXE OR NOT EXISTS "${TINTO_EXE}")
  message(FATAL_ERROR "check-no-fakes: TINTO_EXE is required and must exist")
endif()

set(markers "TINTO_TEST_FAKE_" "FakeTranscriber" "FakeDiarizer" "FakeModels" "FakeRecorder")

function(find_markers exe out)
  set(found "")
  foreach(marker IN LISTS markers)
    file(STRINGS "${exe}" hits REGEX "${marker}" LIMIT_COUNT 1)
    if(hits)
      list(APPEND found "${marker}")
    endif()
  endforeach()
  set(${out} "${found}" PARENT_SCOPE)
endfunction()

if(TINTO_FAKE_EXE)
  find_markers("${TINTO_FAKE_EXE}" fake_found)
  if(NOT "TINTO_TEST_FAKE_" IN_LIST fake_found)
    message(FATAL_ERROR "check-no-fakes: the marker scan finds nothing in ${TINTO_FAKE_EXE}; the check cannot be trusted")
  endif()
endif()

find_markers("${TINTO_EXE}" product_found)
if(product_found)
  message(FATAL_ERROR "check-no-fakes: ${TINTO_EXE} contains fake backend markers: ${product_found}")
endif()
message(STATUS "check-no-fakes: no fake backend markers in ${TINTO_EXE}")
