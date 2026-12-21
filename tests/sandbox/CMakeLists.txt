# Sandbox tests (T26): registered only with -DTINTO_BUILD_SANDBOX=ON. They need no audio device
# and no sound; the WAV inputs are synthesized here, never committed.
add_executable(make-test-wav make-test-wav.cpp)
target_link_libraries(make-test-wav PRIVATE tinto_core)

# Silero VAD model for the record-from-file tests (the real gate). Empty: those tests skip.
set(TINTO_TEST_VAD_MODEL "" CACHE FILEPATH "Local Silero VAD ggml model for the sandbox record tests")

set(SANDBOX_ARGS
  -DSANDBOX_EXE=$<TARGET_FILE:tinto-sandbox>
  -DMAKE_WAV=$<TARGET_FILE:make-test-wav>
  -DVAD_MODEL=${TINTO_TEST_VAD_MODEL}
  -DASR_MODEL=${TINTO_TEST_ASR_MODEL})

add_test(NAME sandbox-fake-flow COMMAND ${CMAKE_COMMAND} ${SANDBOX_ARGS}
  -DTEST_HOME=${CMAKE_CURRENT_BINARY_DIR}/home-flow
  -DMODE=flow -P ${CMAKE_CURRENT_SOURCE_DIR}/sandbox.cmake)
add_test(NAME sandbox-scenarios COMMAND ${CMAKE_COMMAND} ${SANDBOX_ARGS}
  -DTEST_HOME=${CMAKE_CURRENT_BINARY_DIR}/home-scenarios
  -DMODE=scenarios -P ${CMAKE_CURRENT_SOURCE_DIR}/sandbox.cmake)
if(TINTO_TEST_VAD_MODEL)
  add_test(NAME sandbox-record-from-file COMMAND ${CMAKE_COMMAND} ${SANDBOX_ARGS}
    -DTEST_HOME=${CMAKE_CURRENT_BINARY_DIR}/home-record
    -DMODE=record -P ${CMAKE_CURRENT_SOURCE_DIR}/sandbox.cmake)
  set_tests_properties(sandbox-record-from-file PROPERTIES TIMEOUT 240)
else()
  message(STATUS "sandbox-record-from-file skipped: set TINTO_TEST_VAD_MODEL to a Silero ggml model")
endif()
add_test(NAME sandbox-not-installed COMMAND ${CMAKE_COMMAND}
  -DSOURCE_DIR=${PROJECT_SOURCE_DIR} -DBUILD_DIR=${PROJECT_BINARY_DIR}
  -P ${CMAKE_CURRENT_SOURCE_DIR}/check-not-installed.cmake)
add_test(NAME sandbox-not-installed-mutation COMMAND ${CMAKE_COMMAND}
  -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/fixtures/install-violation -DBUILD_DIR=${PROJECT_BINARY_DIR}
  -P ${CMAKE_CURRENT_SOURCE_DIR}/check-not-installed.cmake)
set_tests_properties(sandbox-not-installed-mutation PROPERTIES WILL_FAIL TRUE)
set_tests_properties(sandbox-fake-flow sandbox-scenarios PROPERTIES TIMEOUT 240)

tinto_copy_diarization_dlls(make-test-wav)

if(UNIX AND GGML_BACKEND_DL AND TINTO_TEST_ASR_MODEL AND NOT GGML_CUDA)
  add_test(NAME sandbox-installed-dynamic-cpu COMMAND ${CMAKE_COMMAND}
    -DBUILD_DIR=${PROJECT_BINARY_DIR} -DCONFIG=$<CONFIG>
    -DTEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/dynamic-install-test
    -DSANDBOX=$<TARGET_FILE:tinto-sandbox> -DMAKE_WAV=$<TARGET_FILE:make-test-wav>
    -DASR_MODEL=${TINTO_TEST_ASR_MODEL} -DC_COMPILER=${CMAKE_C_COMPILER}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/dynamic-install.cmake)
  set_tests_properties(sandbox-installed-dynamic-cpu PROPERTIES TIMEOUT 180)
endif()
