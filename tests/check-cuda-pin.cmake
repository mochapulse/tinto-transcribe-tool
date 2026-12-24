# The pinned ggml-cuda (core/src/cuda_pin.cpp) was built once from one whisper.cpp commit with one
# CUDA toolkit. This fails when the source moves away from either, so the add-on cannot go stale
# unnoticed. See docs/cuda-addon.md for how to rebuild and repin it.
#
# Usage: cmake -DSOURCE_DIR=<repo root> [-DMUTATE=WHISPER_COMMIT|CUDA_VERSION] -P check-cuda-pin.cmake
# MUTATE replaces one recorded value (used by the mutation checks).
cmake_minimum_required(VERSION 3.16)
if(NOT SOURCE_DIR)
  message(FATAL_ERROR "check-cuda-pin: SOURCE_DIR is required")
endif()

file(READ "${SOURCE_DIR}/core/src/cuda_pin.cpp" pin)
foreach(field WhisperCommit CudaVersion)
  if(NOT pin MATCHES "k${field} = \"([^\"]+)\"")
    message(FATAL_ERROR "check-cuda-pin: k${field} is missing from cuda_pin.cpp")
  endif()
  set(${field} "${CMAKE_MATCH_1}")
endforeach()
if(MUTATE STREQUAL "WHISPER_COMMIT")
  set(WhisperCommit "0000000000000000000000000000000000000000")
elseif(MUTATE STREQUAL "CUDA_VERSION")
  set(CudaVersion "0.0")
endif()

set(advice "Build ggml-cuda again and update core/src/cuda_pin.cpp (docs/cuda-addon.md)")
file(READ "${SOURCE_DIR}/CMakeLists.txt" project)
if(NOT project MATCHES "whisper\\.cpp\\.git[ \t\r\n]+GIT_TAG[ \t]+([0-9a-f]+)")
  message(FATAL_ERROR "check-cuda-pin: the whisper.cpp GIT_TAG was not found in CMakeLists.txt")
endif()
if(NOT CMAKE_MATCH_1 STREQUAL WhisperCommit)
  message(FATAL_ERROR "whisper.cpp is at ${CMAKE_MATCH_1} but the pinned ggml-cuda was built "
    "from ${WhisperCommit}. ${advice}")
endif()

string(REPLACE "." "\\." version "${CudaVersion}")
foreach(script fetch-cuda-runtime.sh fetch-cuda-runtime.ps1)
  file(READ "${SOURCE_DIR}/install/${script}" fetch)
  # cudart and nvcc carry the toolkit version; cuBLAS numbers its releases on its own.
  string(REGEX MATCHALL "cuda_(cudart|nvcc)-[a-z]+-x86_64-[0-9.]+" archives "${fetch}")
  list(LENGTH archives count)
  if(count LESS 2)
    message(FATAL_ERROR "check-cuda-pin: no CUDA toolkit archives found in ${script}")
  endif()
  foreach(archive IN LISTS archives)
    if(NOT archive MATCHES "x86_64-${version}\\.[0-9]+$")
      message(FATAL_ERROR "${script} uses ${archive} but the pinned ggml-cuda was built with CUDA "
        "${CudaVersion}. ${advice}")
    endif()
  endforeach()
  # The runtime libraries tinto downloads are the ones the backend was built and verified with.
  string(REGEX MATCHALL "(cuda_cudart|libcublas)-[a-z]+-x86_64-[0-9.]+-archive" runtimes "${fetch}")
  foreach(runtime IN LISTS runtimes)
    string(FIND "${pin}" "${runtime}" found)
    if(found EQUAL -1)
      message(FATAL_ERROR "${script} uses ${runtime}, which cuda_pin.cpp does not pin. ${advice}")
    endif()
  endforeach()
endforeach()
