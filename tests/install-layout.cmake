# `cmake -P` scripts do not inherit the project policies (CMP0054, CMP0057, ...); pin them. string(JSON) needs 3.19.
cmake_minimum_required(VERSION 3.19)
# Installs the TintoRuntime component into a temporary prefix and checks that the packaged
# layout carries the bench table and that `tinto init` finds it there (decision_source
# "bench-table", not the built-in default). No network: init -n only profiles the hardware.
# Inputs: BUILD_DIR, CONFIG, TEST_DIR, SHARED_LIBS (a shared build leaves its libraries in the build
# tree, so the installed executable is only run for the static packaged configuration).
file(REMOVE_RECURSE "${TEST_DIR}")
set(prefix "${TEST_DIR}/prefix with spaces")
execute_process(COMMAND "${CMAKE_COMMAND}" --install "${BUILD_DIR}" --config "${CONFIG}"
  --prefix "${prefix}" --component TintoRuntime
  RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "cmake --install failed (${result}): ${out}")
endif()
if(NOT EXISTS "${prefix}/bench-table.json")
  message(FATAL_ERROR "the TintoRuntime component does not install bench-table.json")
endif()

if(BACKEND_DL)
  if(WIN32)
    set(cpu_module "${prefix}/ggml-cpu.dll")
  else()
    set(cpu_module "${prefix}/lib/libggml-cpu.so")
  endif()
  if(NOT EXISTS "${cpu_module}")
    message(FATAL_ERROR "the TintoRuntime component does not install the CPU backend module")
  endif()
endif()

if(SHARED_LIBS AND NOT BACKEND_DL)
  message(STATUS "shared build: the bench table is installed; running the installed tinto is skipped")
  file(REMOVE_RECURSE "${TEST_DIR}")
  return()
endif()
if(WIN32)
  set(exe "${prefix}/tinto.exe")
else()
  # Run it through a symlink like the installer's bin/tinto does.
  file(MAKE_DIRECTORY "${TEST_DIR}/bin")
  file(CREATE_LINK "${prefix}/tinto" "${TEST_DIR}/bin/tinto" SYMBOLIC)
  set(exe "${TEST_DIR}/bin/tinto")
endif()
set(ENV{TINTO_HOME} "${TEST_DIR}/home")
unset(ENV{TINTO_BENCH_TABLE})
execute_process(COMMAND "${exe}" init -n
  RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE out ENCODING UTF-8 TIMEOUT 60)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "installed tinto init -n failed (${result}): ${out}")
endif()
file(READ "${TEST_DIR}/home/profile.json" profile)
if(NOT profile MATCHES "\"decision_source\": *\"bench-table\"")
  message(FATAL_ERROR "the installed layout did not use the bench table: ${profile}")
endif()
file(REMOVE_RECURSE "${TEST_DIR}")
