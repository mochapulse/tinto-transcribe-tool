# The live signal is its own library with no dependencies, so that a viewer (the tray) can link
# it without whisper or sherpa. Its public header lives with the app/ headers entrypoints may use.
add_library(tinto_signal STATIC src/live_signal.cpp)
target_include_directories(tinto_signal PUBLIC ${PROJECT_SOURCE_DIR}/app/include)
if(MSVC)
  target_compile_options(tinto_signal PRIVATE /W4 /utf-8)
else()
  target_compile_options(tinto_signal PRIVATE -Wall -Wextra)
endif()

add_library(tinto_core STATIC
  src/paths.cpp
  src/config.cpp
  src/audio_mixer.cpp
  src/speech_window.cpp
  src/capture_miniaudio.cpp
  src/profile.cpp
  src/bench_table.cpp
  src/storage.cpp
  src/diarization_labels.cpp
  src/daemon.cpp
  src/models.cpp
  src/model_install.cpp
  src/downloader.cpp
  src/calibrate.cpp
  src/pipeline.cpp
  src/whisper_info.cpp
  src/cuda_probe.cpp
  src/cuda_addon.cpp
  src/cuda_install.cpp
  src/cuda_pin.cpp
  src/job.cpp
  src/job_store.cpp
  src/job_name.cpp
  src/timestamp.cpp
  src/timemap.cpp
  src/job_recorder.cpp
  src/diarize_stage.cpp
  src/align.cpp
  src/job_update.cpp
  src/job_trash.cpp
  src/transcribe_stage.cpp
  src/job_process.cpp
)

# Generate version.hpp from the repo-root VERSION file (single source of truth).
configure_file(
  ${CMAKE_CURRENT_SOURCE_DIR}/include/tinto/version.hpp.in
  ${CMAKE_CURRENT_BINARY_DIR}/generated/tinto/version.hpp
  @ONLY)

target_include_directories(tinto_core PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/include
  ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(tinto_core PUBLIC tinto_signal)
target_include_directories(tinto_core PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/vendor)
if(MSVC)
  target_compile_options(tinto_core PRIVATE /W4 /utf-8)
  set(miniaudio_warning_option /w)
else()
  target_compile_options(tinto_core PRIVATE -Wall -Wextra)
  set(miniaudio_warning_option -w)
endif()

if(TINTO_WITH_DIARIZATION)
  target_sources(tinto_core PRIVATE src/diarization_sherpa.cpp)
  target_link_libraries(tinto_core PRIVATE tinto_sherpa)
  target_compile_definitions(tinto_core PUBLIC TINTO_WITH_DIARIZATION=1)
endif()

# Suppress diagnostics from vendored miniaudio in the files that include it.
set_source_files_properties(src/capture_miniaudio.cpp src/storage.cpp
  PROPERTIES COMPILE_OPTIONS "${miniaudio_warning_option}")

if(WIN32)
  target_link_libraries(tinto_core PRIVATE advapi32 bcrypt cfgmgr32 user32)
else()
  # miniaudio uses pthreads, libm and dlopen on Linux (PulseAudio/PipeWire).
  target_link_libraries(tinto_core PUBLIC pthread m dl)
endif()

# whisper.cpp dependency (ASR + Silero VAD), wired via FetchContent at the top.
if(TINTO_WITH_WHISPER)
  target_sources(tinto_core PRIVATE
    src/transcriber_whisper.cpp
    src/gate_whisper_vad.cpp)
  target_link_libraries(tinto_core PUBLIC whisper)
  target_compile_definitions(tinto_core PUBLIC TINTO_WITH_WHISPER=1)
  if(GGML_BACKEND_DL)
    target_compile_definitions(tinto_core PRIVATE TINTO_GGML_BACKEND_DL=1)
  endif()
endif()

add_executable(tinto-cuda-probe src/cuda_probe_main.cpp)
target_link_libraries(tinto-cuda-probe PRIVATE tinto_core)
set_target_properties(tinto-cuda-probe PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/cli")
if(MSVC)
  # Use the same UTF-8 process code page as the CLI for ggml's narrow path API.
  target_sources(tinto-cuda-probe PRIVATE "${PROJECT_SOURCE_DIR}/cli/tinto.manifest")
endif()
if(UNIX AND GGML_BACKEND_DL)
  set_target_properties(tinto-cuda-probe PROPERTIES INSTALL_RPATH "$ORIGIN/lib")
endif()
install(TARGETS tinto-cuda-probe RUNTIME DESTINATION . COMPONENT TintoRuntime)
