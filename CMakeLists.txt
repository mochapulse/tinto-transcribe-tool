cmake_minimum_required(VERSION 3.16)
project(tinto LANGUAGES CXX)

# Single source of truth for the version: the repo-root VERSION file.
# core/ configures include/tinto/version.hpp.in with ${TINTO_VERSION}.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" TINTO_VERSION LIMIT_COUNT 1)
string(STRIP "${TINTO_VERSION}" TINTO_VERSION)
# Re-run CMake configuration (and regenerate version.hpp) when VERSION changes.
set_property(DIRECTORY APPEND PROPERTY
  CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# whisper.cpp provides both the ASR transcription and the built-in Silero VAD.
# Pinned to the exact commit validated in examples/RTF-VAD for reproducibility.
option(TINTO_WITH_WHISPER "Build with whisper.cpp (ASR + VAD)" ON)
if(WIN32)
  # Keep the CLI runnable from its build directory without copying whisper DLLs.
  option(BUILD_SHARED_LIBS "Build dependencies as shared libraries" OFF)
endif()
if(TINTO_WITH_WHISPER)
  include(FetchContent)
  find_package(Git REQUIRED)
  set(WHISPER_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(WHISPER_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(WHISPER_BUILD_SERVER OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(whisper
    GIT_REPOSITORY https://github.com/ggml-org/whisper.cpp.git
    GIT_TAG c1a24047871444999b79f5e8612828f45881ae12
    GIT_CONFIG core.autocrlf=false
    PATCH_COMMAND ${CMAKE_COMMAND}
      "-DGIT_EXECUTABLE=${GIT_EXECUTABLE}"
      "-DPATCH_FILE=${CMAKE_CURRENT_SOURCE_DIR}/cmake/whisper-cancel.patch"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/apply-whisper-patch.cmake")
  FetchContent_MakeAvailable(whisper)
endif()

option(TINTO_WITH_DIARIZATION "Build with local offline speaker diarization" OFF)
if(TINTO_WITH_DIARIZATION)
  include(cmake/SherpaOnnx.cmake)
endif()

# An executable that links tinto_core can pull in the shared sherpa-onnx runtime; Windows has no
# rpath, so the DLLs must sit next to it. Without them the loader stops the process before main
# (a modal error dialog on a runner with no desktop, which hangs the test until its timeout).
function(tinto_copy_diarization_dlls target)
  if(TINTO_DIARIZATION_RUNTIME)
    if(MSVC)
      # Windows can supply its own older onnxruntime.dll ahead of the application directory.
      # Bind the process to the private assembly containing the packaged runtime.
      target_sources(${target} PRIVATE "${PROJECT_SOURCE_DIR}/cmake/onnx-runtime-dependency.manifest")
    endif()
    add_custom_command(TARGET ${target} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${TINTO_DIARIZATION_RUNTIME} "$<TARGET_FILE_DIR:${target}>"
      VERBATIM)
  endif()
endfunction()

add_subdirectory(core)
add_subdirectory(app)
add_subdirectory(cli)

include(CTest)
if(BUILD_TESTING)
  # The script tests (cmake -P) use string(JSON), which needs CMake 3.19; building needs only 3.16.
  if(CMAKE_VERSION VERSION_LESS 3.19)
    message(FATAL_ERROR "The test suite needs CMake 3.19 or newer (found ${CMAKE_VERSION}); "
      "configure with -DBUILD_TESTING=OFF to build without tests")
  endif()
  add_subdirectory(tests/support)
  find_package(Threads REQUIRED)
  set(TINTO_TEST_ASR_MODEL "" CACHE FILEPATH "Local Whisper model for the cancellation test")
  if(TINTO_WITH_WHISPER AND TINTO_TEST_ASR_MODEL)
    add_executable(whisper-cancel-test tests/whisper-cancel.cpp)
    target_link_libraries(whisper-cancel-test PRIVATE tinto_core)
    add_test(NAME whisper-cancel COMMAND whisper-cancel-test "${TINTO_TEST_ASR_MODEL}")
    set_tests_properties(whisper-cancel PROPERTIES TIMEOUT 20)
  endif()
  add_executable(audio-mixer-test tests/audio-mixer.cpp)
  target_link_libraries(audio-mixer-test PRIVATE tinto_core)
  add_test(NAME audio-mixer COMMAND audio-mixer-test)
  add_executable(speech-window-test tests/speech-window.cpp)
  target_link_libraries(speech-window-test PRIVATE tinto_core)
  add_test(NAME speech-window COMMAND speech-window-test)
  if(TINTO_WITH_WHISPER)
    # Exercise the actual buffer with a deterministic VAD in place of inference.
    add_executable(vad-buffer-test tests/vad-buffer.cpp core/src/gate_whisper_vad.cpp core/src/whisper_info.cpp)
    target_include_directories(vad-buffer-test PRIVATE core/include
      "${whisper_SOURCE_DIR}/include" "${whisper_SOURCE_DIR}/ggml/include")
    add_test(NAME vad-buffer COMMAND vad-buffer-test)
  endif()
  add_executable(cuda-probe-test tests/cuda-probe.cpp)
  target_link_libraries(cuda-probe-test PRIVATE tinto_core)
  set_target_properties(cuda-probe-test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/cli")
  add_dependencies(cuda-probe-test tinto-cuda-probe)
  if(NOT GGML_CUDA)
    add_test(NAME cuda-probe-cpu COMMAND cuda-probe-test)
  endif()
  add_executable(cuda-install-test tests/cuda-install.cpp)
  target_link_libraries(cuda-install-test PRIVATE tinto_core)
  if(MSVC)
    target_compile_options(cuda-install-test PRIVATE /utf-8)
  endif()
  add_test(NAME cuda-install COMMAND cuda-install-test
    "${CMAKE_CURRENT_BINARY_DIR}/test-cuda-install" "${CMAKE_COMMAND}")
  set_tests_properties(cuda-install PROPERTIES TIMEOUT 60)
  # The pinned ggml-cuda must match the whisper.cpp commit and CUDA version of this source.
  add_test(NAME cuda-pin COMMAND ${CMAKE_COMMAND}
    -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/check-cuda-pin.cmake)
  foreach(value WHISPER_COMMIT WHISPER_PATCH CUDA_VERSION)
    add_test(NAME cuda-pin-mutation-${value} COMMAND ${CMAKE_COMMAND}
      -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR} -DMUTATE=${value}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/check-cuda-pin.cmake)
    set_tests_properties(cuda-pin-mutation-${value} PROPERTIES WILL_FAIL TRUE)
  endforeach()
  add_test(NAME download-retry COMMAND ${CMAKE_COMMAND}
    -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR} -DTEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/test-download-retry
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/check-download-retry.cmake)
  if(UNIX)
    add_executable(cuda-probe-isolation-test tests/cuda-probe-isolation.cpp)
    target_link_libraries(cuda-probe-isolation-test PRIVATE tinto_core)
    add_test(NAME cuda-probe-isolation COMMAND sh "${CMAKE_CURRENT_SOURCE_DIR}/tests/cuda-probe-isolation.sh"
      "$<TARGET_FILE:cuda-probe-isolation-test>" "${CMAKE_CURRENT_BINARY_DIR}/probe isolation")
  endif()
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND GGML_BACKEND_DL AND NOT GGML_CUDA
     AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64)$")
    add_library(cuda-driver-fixture SHARED tests/cuda-driver-fixture.cpp)
    set_target_properties(cuda-driver-fixture PROPERTIES OUTPUT_NAME cuda SOVERSION 1
      LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/cuda-driver-fixture")
    add_test(NAME cuda-addon COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/cuda-addon.sh"
      "$<TARGET_FILE:tinto>" "$<TARGET_FILE:tinto-cuda-probe>" "$<TARGET_FILE:cuda-driver-fixture>")
  endif()
  add_executable(bench-table-test tests/bench-table.cpp)
  target_link_libraries(bench-table-test PRIVATE tinto_core)
  target_include_directories(bench-table-test PRIVATE core/vendor)
  add_test(NAME bench-table COMMAND bench-table-test)
  add_executable(calibrate-test tests/calibrate.cpp)
  target_link_libraries(calibrate-test PRIVATE tinto_core)
  add_test(NAME calibrate COMMAND calibrate-test "${CMAKE_CURRENT_BINARY_DIR}/test-calibrate")
  add_executable(profile-test tests/profile.cpp)
  target_link_libraries(profile-test PRIVATE tinto_core)
  add_test(NAME profile COMMAND profile-test "${CMAKE_CURRENT_BINARY_DIR}/test-profile-home")
  add_executable(job-model-test tests/job-model.cpp)
  target_link_libraries(job-model-test PRIVATE tinto_core)
  add_test(NAME job-model COMMAND job-model-test)
  add_executable(job-store-test tests/job-store.cpp)
  target_link_libraries(job-store-test PRIVATE tinto_core)
  add_test(NAME job-store COMMAND job-store-test "${CMAKE_CURRENT_BINARY_DIR}/test-job-store")
  add_executable(job-name-test tests/job-name.cpp)
  target_link_libraries(job-name-test PRIVATE tinto_core)
  add_test(NAME job-name COMMAND job-name-test "${CMAKE_CURRENT_BINARY_DIR}/test-job-name")
  add_executable(timemap-test tests/timemap.cpp)
  target_link_libraries(timemap-test PRIVATE tinto_core)
  add_test(NAME timemap COMMAND timemap-test)
  add_executable(launch-worker-test tests/launch-worker.cpp)
  target_link_libraries(launch-worker-test PRIVATE tinto_core)
  add_test(NAME launch-worker COMMAND launch-worker-test "${CMAKE_CURRENT_BINARY_DIR}/test-launch-worker")
  set_tests_properties(launch-worker PROPERTIES TIMEOUT 60)
  add_executable(job-recorder-test tests/job-recorder.cpp)
  target_link_libraries(job-recorder-test PRIVATE tinto_core)
  add_test(NAME job-recorder COMMAND job-recorder-test "${CMAKE_CURRENT_BINARY_DIR}/test-job-recorder")
  add_executable(live-signal-test tests/live-signal.cpp)
  target_link_libraries(live-signal-test PRIVATE tinto_signal Threads::Threads)
  add_test(NAME live-signal COMMAND live-signal-test)
  add_executable(record-signal-test tests/record-signal.cpp)
  target_link_libraries(record-signal-test PRIVATE tinto_core)
  add_test(NAME record-signal COMMAND record-signal-test "${CMAKE_CURRENT_BINARY_DIR}/test-record-signal")
  add_executable(diarize-stage-test tests/diarize-stage.cpp)
  target_link_libraries(diarize-stage-test PRIVATE tinto_core)
  add_test(NAME diarize-stage COMMAND diarize-stage-test "${CMAKE_CURRENT_BINARY_DIR}/test-diarize-stage")
  add_executable(transcribe-stage-test tests/transcribe-stage.cpp)
  target_link_libraries(transcribe-stage-test PRIVATE tinto_core)
  target_include_directories(transcribe-stage-test PRIVATE core/vendor)
  add_test(NAME transcribe-stage COMMAND transcribe-stage-test "${CMAKE_CURRENT_BINARY_DIR}/test-transcribe-stage")
  add_executable(align-transcribe-test tests/align-transcribe.cpp)
  target_link_libraries(align-transcribe-test PRIVATE tinto_core)
  add_test(NAME align-transcribe COMMAND align-transcribe-test "${CMAKE_CURRENT_BINARY_DIR}/test-align-transcribe")
  add_executable(diarization-test tests/diarization.cpp)
  target_link_libraries(diarization-test PRIVATE tinto_core)
  if(MSVC)
    target_compile_options(diarization-test PRIVATE /utf-8)
  endif()
  add_test(NAME diarization-alignment COMMAND diarization-test
    "${CMAKE_CURRENT_BINARY_DIR}/test-aligned.wav")
  add_executable(model-cache-test tests/model-cache.cpp)
  target_link_libraries(model-cache-test PRIVATE tinto_core)
  add_test(NAME model-cache COMMAND model-cache-test
    "${CMAKE_CURRENT_BINARY_DIR}/test model cache.bin")
  add_executable(job-update-test tests/job-update.cpp)
  target_link_libraries(job-update-test PRIVATE tinto_core)
  add_test(NAME job-update COMMAND job-update-test "${CMAKE_CURRENT_BINARY_DIR}/test-job-update")
  add_executable(job-trash-test tests/job-trash.cpp)
  target_link_libraries(job-trash-test PRIVATE tinto_core)
  add_test(NAME job-trash COMMAND job-trash-test "${CMAKE_CURRENT_BINARY_DIR}/test-job-trash")
  add_executable(capture-match-test tests/capture-match.cpp)
  target_link_libraries(capture-match-test PRIVATE tinto_core)
  add_test(NAME capture-match COMMAND capture-match-test)
  add_executable(update-test tests/update.cpp)
  target_link_libraries(update-test PRIVATE tinto_app)
  add_test(NAME update COMMAND update-test)
  add_executable(app-test tests/app.cpp)
  target_link_libraries(app-test PRIVATE tinto_test_support)
  target_include_directories(app-test PRIVATE core/vendor)
  if(MSVC)
    target_compile_options(app-test PRIVATE /utf-8)
  endif()
  add_test(NAME app COMMAND app-test "${CMAKE_CURRENT_BINARY_DIR}/test-app-home")
  add_executable(alerts-test tests/alerts.cpp)
  target_link_libraries(alerts-test PRIVATE tinto_client tinto_test_support)
  target_include_directories(alerts-test PRIVATE app/src core/vendor)
  if(MSVC)
    target_compile_options(alerts-test PRIVATE /utf-8)
  endif()
  add_test(NAME alerts COMMAND alerts-test
    "${CMAKE_CURRENT_BINARY_DIR}/test-alerts" $<TARGET_FILE:tinto-fake>)
  set_tests_properties(alerts PROPERTIES TIMEOUT 120)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(desktop-notify-test tests/desktop-notify.cpp)
    target_link_libraries(desktop-notify-test PRIVATE tinto_app)
    add_test(NAME desktop-notify COMMAND desktop-notify-test)
    set_tests_properties(desktop-notify PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 30)
  endif()
  add_executable(tray-client-test tests/tray-client.cpp)
  target_link_libraries(tray-client-test PRIVATE tinto_client tinto_test_support)
  add_test(NAME tray-client COMMAND tray-client-test
    "${CMAKE_CURRENT_BINARY_DIR}/test-tray-client" $<TARGET_FILE:tinto-fake> ${TINTO_VERSION})
  set_tests_properties(tray-client PROPERTIES TIMEOUT 120)
  add_executable(companion-hook-test tests/companion-hook.cpp)
  target_link_libraries(companion-hook-test PRIVATE tinto_test_support)
  add_test(NAME companion-hook COMMAND companion-hook-test
    "${CMAKE_CURRENT_BINARY_DIR}/test-companion-hook" $<TARGET_FILE:tinto-fake>)
  set_tests_properties(companion-hook PROPERTIES TIMEOUT 60)
  # Layering (core <- app <- cli, ui, sandbox) and the no-fakes-in-the-product check, each with a
  # mutation test that must fail when the rule is violated.
  add_test(NAME layering COMMAND ${CMAKE_COMMAND}
    -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR} -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/check-layering.cmake)
  add_test(NAME layering-mutation COMMAND ${CMAKE_COMMAND}
    -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
    -DEXTRA_DIRS=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/layering-violation
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/check-layering.cmake)
  set_tests_properties(layering-mutation PROPERTIES WILL_FAIL TRUE)
  add_test(NAME no-fakes-in-product COMMAND ${CMAKE_COMMAND}
    -DTINTO_EXE=$<TARGET_FILE:tinto> -DTINTO_FAKE_EXE=$<TARGET_FILE:tinto-fake>
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/check-no-fakes.cmake)
  add_test(NAME no-fakes-mutation COMMAND ${CMAKE_COMMAND}
    -DTINTO_EXE=$<TARGET_FILE:tinto-fake>
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/check-no-fakes.cmake)
  set_tests_properties(no-fakes-mutation PROPERTIES WILL_FAIL TRUE)
  add_executable(job-fixture tests/job-fixture.cpp)
  target_link_libraries(job-fixture PRIVATE tinto_core)
  add_test(NAME cli-smoke COMMAND ${CMAKE_COMMAND}
    -DTINTO_EXE=$<TARGET_FILE:tinto>
    -DTINTO_FAKE_EXE=$<TARGET_FILE:tinto-fake>
    -DTINTO_VERSION=${TINTO_VERSION}
    -DTINTO_WITH_WHISPER=${TINTO_WITH_WHISPER}
    -DTINTO_WITH_DIARIZATION=${TINTO_WITH_DIARIZATION}
    -DJOB_FIXTURE=$<TARGET_FILE:job-fixture>
    -DTEST_HOME=${CMAKE_CURRENT_BINARY_DIR}/test-home
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli-smoke.cmake)
  add_test(NAME cli-stages COMMAND ${CMAKE_COMMAND}
    -DTINTO_FAKE_EXE=$<TARGET_FILE:tinto-fake>
    -DJOB_FIXTURE=$<TARGET_FILE:job-fixture>
    -DTEST_HOME=${CMAKE_CURRENT_BINARY_DIR}/test-stages-home
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli-stages.cmake)
  set_tests_properties(cli-stages PROPERTIES TIMEOUT 180)
  # T28: `tinto serve` (JSON-RPC over pipes) and `--json` equal to the serve result.
  add_test(NAME serve-protocol COMMAND ${CMAKE_COMMAND}
    -DTINTO_FAKE_EXE=$<TARGET_FILE:tinto-fake>
    -DJOB_FIXTURE=$<TARGET_FILE:job-fixture>
    -DTINTO_VERSION=${TINTO_VERSION}
    -DTEST_HOME=${CMAKE_CURRENT_BINARY_DIR}/test-serve-home
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/serve-protocol.cmake)
  set_tests_properties(serve-protocol PROPERTIES TIMEOUT 180)
  add_test(NAME cli-json COMMAND ${CMAKE_COMMAND}
    -DTINTO_FAKE_EXE=$<TARGET_FILE:tinto-fake>
    -DJOB_FIXTURE=$<TARGET_FILE:job-fixture>
    -DTEST_HOME=${CMAKE_CURRENT_BINARY_DIR}/test-json-home
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli-json.cmake)
  set_tests_properties(cli-json PROPERTIES TIMEOUT 180)
  add_test(NAME cli-trash COMMAND ${CMAKE_COMMAND}
    -DTINTO_FAKE_EXE=$<TARGET_FILE:tinto-fake>
    -DJOB_FIXTURE=$<TARGET_FILE:job-fixture>
    -DTEST_HOME=${CMAKE_CURRENT_BINARY_DIR}/test-trash-home
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/cli-trash.cmake)
  set_tests_properties(cli-trash PROPERTIES TIMEOUT 180)
  # T29a: the packaged layout (install of TintoRuntime) carries the bench table and tinto init uses it.
  add_test(NAME install-layout COMMAND ${CMAKE_COMMAND}
    -DBUILD_DIR=${CMAKE_CURRENT_BINARY_DIR} -DCONFIG=$<CONFIG> -DSHARED_LIBS=${BUILD_SHARED_LIBS}
    -DBACKEND_DL=${GGML_BACKEND_DL} -DTEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/test-install-layout
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/install-layout.cmake)
  set_tests_properties(install-layout PROPERTIES TIMEOUT 120)
  # T27: the installers, run against local packages with a temporary prefix and TINTO_HOME.
  if(UNIX)
    add_test(NAME install-sh COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/install/test-install.sh
      ${CMAKE_CURRENT_SOURCE_DIR}/install/install.sh $<TARGET_FILE:tinto>
      ${CMAKE_CURRENT_BINARY_DIR}/test-install)
    set_tests_properties(install-sh PROPERTIES TIMEOUT 120)
  elseif(WIN32)
    add_test(NAME install-ps1 COMMAND powershell.exe -NoProfile -ExecutionPolicy Bypass
      -File ${CMAKE_CURRENT_SOURCE_DIR}/tests/install/test-install.ps1
      -Installer ${CMAKE_CURRENT_SOURCE_DIR}/install/install.ps1 -Tinto $<TARGET_FILE:tinto>
      -Scratch ${CMAKE_CURRENT_BINARY_DIR}/test-install)
    set_tests_properties(install-ps1 PROPERTIES TIMEOUT 300)
  endif()
  if(TINTO_BUILD_SANDBOX)
    add_subdirectory(tests/sandbox)
  endif()
endif()

# The Windows notification-area companion (after the tests: it adds one of its own).
if(WIN32)
  add_subdirectory(ui/tray)
endif()

# Every executable this directory defines (the tests) runs next to the runtime DLLs it may need.
# add_custom_command(TARGET) works only in the directory that created the target, so the
# subdirectories call tinto_copy_diarization_dlls themselves.
get_property(tinto_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(tinto_target ${tinto_targets})
  get_target_property(tinto_type ${tinto_target} TYPE)
  if(tinto_type STREQUAL "EXECUTABLE")
    tinto_copy_diarization_dlls(${tinto_target})
  endif()
endforeach()

# Sandbox entrypoint (T26): app/ with injected stand-ins, no audio device, never installed.
option(TINTO_BUILD_SANDBOX "Build the sandbox entrypoint (tools/sandbox)" OFF)
if(TINTO_BUILD_SANDBOX)
  add_subdirectory(tools/sandbox)
endif()

# Model benchmark harness (T13); off by default. Keep at the end of the file.
option(TINTO_BUILD_BENCH "Build the model benchmark harness (tools/bench)" OFF)
if(TINTO_BUILD_BENCH)
  add_subdirectory(tools/bench)
endif()
