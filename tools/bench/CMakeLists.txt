# Model benchmark harness (plan: odd/pipeline/staged-jobs, T13). Not part of the shipped
# product; enabled with -DTINTO_BUILD_BENCH=ON. C++17 only, no Python (D10).

execute_process(
  COMMAND git rev-parse HEAD
  WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
  OUTPUT_VARIABLE TINTO_BENCH_GIT_COMMIT
  OUTPUT_STRIP_TRAILING_WHITESPACE
  ERROR_QUIET)
if(NOT TINTO_BENCH_GIT_COMMIT)
  set(TINTO_BENCH_GIT_COMMIT "unknown")
endif()

add_library(tinto_bench STATIC
  src/sha256.cpp
  src/text.cpp
  src/metrics.cpp
  src/sampler.cpp
  src/catalog.cpp
  src/runner.cpp
  src/results.cpp
  src/report.cpp
  src/split.cpp)
target_include_directories(tinto_bench PUBLIC include)
# nlohmann json is vendored with the core; only the header is reused.
target_include_directories(tinto_bench PRIVATE "${CMAKE_SOURCE_DIR}/core/vendor")
target_compile_features(tinto_bench PUBLIC cxx_std_17)
find_package(Threads REQUIRED)
target_link_libraries(tinto_bench PUBLIC Threads::Threads)
if(WIN32)
  target_link_libraries(tinto_bench PUBLIC psapi)
endif()
if(MSVC)
  target_compile_options(tinto_bench PRIVATE /W4 /utf-8)
else()
  target_compile_options(tinto_bench PRIVATE -Wall -Wextra)
endif()

add_executable(bench-run src/bench_run.cpp)
add_executable(bench-report src/bench_report.cpp)
target_link_libraries(bench-report PRIVATE tinto_bench)
target_include_directories(bench-report PRIVATE "${CMAKE_SOURCE_DIR}/core/vendor")
target_link_libraries(bench-run PRIVATE tinto_bench tinto_core)
target_compile_definitions(bench-run PRIVATE TINTO_BENCH_GIT_COMMIT="${TINTO_BENCH_GIT_COMMIT}")
if(MSVC)
  target_compile_options(bench-run PRIVATE /W4 /utf-8)
else()
  target_compile_options(bench-run PRIVATE -Wall -Wextra)
endif()

# --- T14: whisper transcription runner (only with TINTO_WITH_WHISPER) ---
if(TINTO_WITH_WHISPER)
  target_sources(bench-run PRIVATE src/runner_whisper.cpp)
endif()
# --- end T14 ---

if(BUILD_TESTING)
  foreach(name text metrics sampler results catalog report split)
    add_executable(bench-${name}-test tests/${name}_test.cpp)
    target_link_libraries(bench-${name}-test PRIVATE tinto_bench)
    target_include_directories(bench-${name}-test PRIVATE "${CMAKE_SOURCE_DIR}/core/vendor")
    if(MSVC)
      target_compile_options(bench-${name}-test PRIVATE /utf-8)
    endif()
    add_test(NAME bench-${name} COMMAND bench-${name}-test "${CMAKE_CURRENT_BINARY_DIR}/test-${name}")
  endforeach()
  target_compile_definitions(bench-catalog-test PRIVATE TINTO_BENCH_CATALOG="${CMAKE_CURRENT_SOURCE_DIR}/candidates.tsv")
  add_executable(bench-smoke-test tests/smoke_test.cpp)
  target_link_libraries(bench-smoke-test PRIVATE tinto_bench)
  target_include_directories(bench-smoke-test PRIVATE "${CMAKE_SOURCE_DIR}/core/vendor")
  add_test(NAME bench-run-smoke COMMAND bench-smoke-test $<TARGET_FILE:bench-run>
    "${CMAKE_CURRENT_BINARY_DIR}/test-smoke")
endif()

# --- T15: diarization runners and candidates table -------------------------------------------
add_library(tinto_bench_diarize STATIC src/runner_diarize_candidates.cpp)
target_link_libraries(tinto_bench_diarize PUBLIC tinto_bench)
if(TINTO_WITH_DIARIZATION)
  target_sources(tinto_bench_diarize PRIVATE src/runner_diarize_sherpa.cpp)
  target_link_libraries(tinto_bench_diarize PUBLIC tinto_core)
  target_compile_definitions(tinto_bench_diarize PUBLIC TINTO_BENCH_HAVE_SHERPA=1)
endif()
target_link_libraries(bench-run PRIVATE tinto_bench_diarize)
if(BUILD_TESTING)
  add_executable(bench-diarize-test tests/diarize_test.cpp)
  target_link_libraries(bench-diarize-test PRIVATE tinto_bench_diarize)
  target_include_directories(bench-diarize-test PRIVATE "${CMAKE_SOURCE_DIR}/core/vendor")
  # Optional local weights: when both are set the test also runs the real sherpa runner.
  set(TINTO_BENCH_SEGMENTATION_MODEL "" CACHE FILEPATH "Local sherpa segmentation model for bench-diarize")
  set(TINTO_BENCH_EMBEDDING_MODEL "" CACHE FILEPATH "Local sherpa speaker embedding model for bench-diarize")
  set(bench_diarize_models "")
  if(TINTO_WITH_DIARIZATION AND TINTO_BENCH_SEGMENTATION_MODEL AND TINTO_BENCH_EMBEDDING_MODEL)
    set(bench_diarize_models "${TINTO_BENCH_SEGMENTATION_MODEL}" "${TINTO_BENCH_EMBEDDING_MODEL}")
  endif()
  add_test(NAME bench-diarize COMMAND bench-diarize-test
    "${CMAKE_CURRENT_SOURCE_DIR}/candidates/diarization.tsv" "${CMAKE_CURRENT_BINARY_DIR}/test-diarize"
    $<TARGET_FILE:bench-run> ${bench_diarize_models})
endif()
# --- end T15 ---------------------------------------------------------------------------------

# --- T16: full-run driver and tier B hook (shell, fake bench-run) -----------------------------
if(BUILD_TESTING AND NOT WIN32)
  find_program(TINTO_BASH bash)
  find_program(TINTO_JQ jq)
  if(TINTO_BASH AND TINTO_JQ)
    set(TINTO_BENCH_SELECT_LANG "" CACHE FILEPATH "select_lang binary (tools/data) for the tier B hook test")
    add_test(NAME bench-report-cli COMMAND "${TINTO_BASH}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_report_cli.sh"
      $<TARGET_FILE:bench-report>)
    add_test(NAME bench-run-all COMMAND "${TINTO_BASH}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_run_all.sh"
      "${CMAKE_CURRENT_SOURCE_DIR}/scripts" "${TINTO_BENCH_SELECT_LANG}")
  endif()
endif()
# --- end T16 ----------------------------------------------------------------------------------

# --- T20: bench-table generator and validator -------------------------------------------------
# The engine version recorded in the table is the whisper.cpp revision pinned by the product build.
file(STRINGS "${CMAKE_SOURCE_DIR}/CMakeLists.txt" TINTO_WHISPER_PIN_LINE REGEX "GIT_TAG +[0-9a-f]+")
string(REGEX MATCH "[0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f]+" TINTO_BENCH_WHISPER_PIN "${TINTO_WHISPER_PIN_LINE}")
add_library(tinto_bench_table STATIC src/table.cpp)
target_link_libraries(tinto_bench_table PUBLIC tinto_bench tinto_core)
target_include_directories(tinto_bench_table PRIVATE "${CMAKE_SOURCE_DIR}/core/vendor")
if(MSVC)
  target_compile_options(tinto_bench_table PRIVATE /W4 /utf-8)
else()
  target_compile_options(tinto_bench_table PRIVATE -Wall -Wextra)
endif()
add_executable(bench-table src/bench_table_cli.cpp)
target_link_libraries(bench-table PRIVATE tinto_bench_table)
target_include_directories(bench-table PRIVATE "${CMAKE_SOURCE_DIR}/core/vendor")
target_compile_definitions(bench-table PRIVATE TINTO_BENCH_WHISPER_PIN="${TINTO_BENCH_WHISPER_PIN}")
if(BUILD_TESTING)
  add_executable(bench-table-gen-test tests/table_test.cpp)
  target_link_libraries(bench-table-gen-test PRIVATE tinto_bench_table)
  target_include_directories(bench-table-gen-test PRIVATE "${CMAKE_SOURCE_DIR}/core/vendor")
  # The committed table generated from the real T16 runs; the lookup test reads it.
  add_test(NAME bench-table-gen COMMAND bench-table-gen-test "${CMAKE_SOURCE_DIR}/data/bench-table.json"
    $<TARGET_FILE:bench-table>)
endif()
# --- end T20 ----------------------------------------------------------------------------------

# The executables run next to the sherpa-onnx runtime DLLs they may need (Windows has no rpath).
get_property(bench_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(bench_target ${bench_targets})
  get_target_property(bench_type ${bench_target} TYPE)
  if(bench_type STREQUAL "EXECUTABLE")
    tinto_copy_diarization_dlls(${bench_target})
  endif()
endforeach()
