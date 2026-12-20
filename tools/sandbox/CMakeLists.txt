# Sandbox entrypoint (plan T26): the app/ use cases with stand-ins injected, so the whole
# record, transcribe, diarize and align flow runs on audio files with no device and no sound.
# Not part of the product: off by default, never installed, never in a release archive (there is
# deliberately no install() rule in this directory; tests/check-sandbox-not-installed.cmake
# enforces it).
add_library(tinto_sandbox_lib STATIC fake_models.cpp scenarios.cpp)
target_include_directories(tinto_sandbox_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(tinto_sandbox_lib PUBLIC tinto_app)

add_executable(tinto-sandbox main.cpp)
# The detached stage workers re-run this executable, so it carries the full command line.
target_link_libraries(tinto-sandbox PRIVATE tinto_sandbox_lib tinto_cli)
if(TINTO_DIARIZATION_DLLS)
  add_custom_command(TARGET tinto-sandbox POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      ${TINTO_DIARIZATION_DLLS} "$<TARGET_FILE_DIR:tinto-sandbox>"
    VERBATIM)
endif()
if(MSVC)
  target_sources(tinto-sandbox PRIVATE ${PROJECT_SOURCE_DIR}/cli/tinto.manifest)
  target_compile_options(tinto_sandbox_lib PRIVATE /W4 /utf-8)
  target_compile_options(tinto-sandbox PRIVATE /W4 /utf-8)
else()
  target_compile_options(tinto_sandbox_lib PRIVATE -Wall -Wextra)
  target_compile_options(tinto-sandbox PRIVATE -Wall -Wextra)
endif()
