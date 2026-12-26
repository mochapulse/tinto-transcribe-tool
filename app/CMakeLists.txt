# What a user interface needs to drive `tinto serve`: the protocol client, the job-state mapping,
# the alerts and the waveform columns. It depends on no core library, whisper or sherpa, so the tray links it
# alone; its headers are app/ headers.
add_library(tinto_client STATIC
  src/client.cpp
  src/job_view.cpp
  src/alerts.cpp
)
target_include_directories(tinto_client PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_include_directories(tinto_client PRIVATE ${PROJECT_SOURCE_DIR}/core/vendor)
if(MSVC)
  target_compile_options(tinto_client PRIVATE /W4 /utf-8)
else()
  target_compile_options(tinto_client PRIVATE -Wall -Wextra)
endif()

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
  src/update.cpp
  src/notify_linux.cpp
)
target_include_directories(tinto_app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_include_directories(tinto_app PRIVATE ${PROJECT_SOURCE_DIR}/core/vendor)
target_link_libraries(tinto_app PUBLIC tinto_core tinto_client)
if(UNIX)
  target_link_libraries(tinto_app PRIVATE ${CMAKE_DL_LIBS})
endif()
if(MSVC)
  target_compile_options(tinto_app PRIVATE /W4 /utf-8)
else()
  target_compile_options(tinto_app PRIVATE -Wall -Wextra)
endif()
