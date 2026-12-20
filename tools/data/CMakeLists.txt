cmake_minimum_required(VERSION 3.16)
project(tinto_data_tools LANGUAGES CXX)

# Standalone build for the benchmark data tools (plan T19). Not part of the
# product build and not linked to the core:
#   cmake -S tools/data -B ~/.cache/drbe-agents/build/t19 && cmake --build <dir> && ctest --test-dir <dir>
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
enable_testing()

add_library(data_common STATIC src/wav.cpp src/mixer.cpp)
target_include_directories(data_common PUBLIC src)

add_executable(noise_mix src/noise_mix.cpp)
target_link_libraries(noise_mix PRIVATE data_common)

add_executable(test_mixer tests/test_mixer.cpp)
target_link_libraries(test_mixer PRIVATE data_common)
add_test(NAME mixer COMMAND test_mixer $<TARGET_FILE:noise_mix>)

add_library(data_lexicon STATIC src/lexicon.cpp)
target_include_directories(data_lexicon PUBLIC src)

add_executable(select_lang src/select_lang.cpp)
target_link_libraries(select_lang PRIVATE data_lexicon)

find_program(BASH_PROGRAM bash)
if(BASH_PROGRAM)
  add_test(NAME select_lang COMMAND ${BASH_PROGRAM} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_select.sh $<TARGET_FILE:select_lang>)
endif()

if(BASH_PROGRAM)
  add_test(NAME manifest COMMAND ${BASH_PROGRAM} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_manifest.sh)
endif()

if(BASH_PROGRAM)
  add_test(NAME mtedx_prepare COMMAND ${BASH_PROGRAM} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_mtedx_prepare.sh $<TARGET_FILE:select_lang>)
endif()

if(BASH_PROGRAM)
  add_test(NAME extract COMMAND ${BASH_PROGRAM} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_extract.sh)
endif()
