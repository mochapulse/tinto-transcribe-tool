# Application layer: one use case per command over plain request/result structs. It depends
# on core and on nothing else; entrypoints (cli, ui, sandbox) depend on it.
add_library(tinto_app STATIC
  src/types.cpp
  src/internal.cpp
  src/jobs.cpp
  src/trash.cpp
  src/stages.cpp
  src/record.cpp
  src/setup.cpp
  src/health.cpp
  src/real_services.cpp
  src/file_source.cpp
  src/audio_import.cpp
  src/serialization.cpp
  src/serve.cpp
  src/companion.cpp
)
target_include_directories(tinto_app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_include_directories(tinto_app PRIVATE ${PROJECT_SOURCE_DIR}/core/vendor)
target_link_libraries(tinto_app PUBLIC tinto_core)
if(MSVC)
  target_compile_options(tinto_app PRIVATE /W4 /utf-8)
else()
  target_compile_options(tinto_app PRIVATE -Wall -Wextra)
endif()
