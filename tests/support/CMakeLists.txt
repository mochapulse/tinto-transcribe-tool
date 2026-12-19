# Test-only support: fake models and a synthetic microphone behind the app/ interfaces, and
# `tinto-fake`, the CLI wired to them. None of it is installed or linked into `tinto`.
add_library(tinto_test_support STATIC fake_services.cpp)
if(MSVC)
  target_compile_options(tinto_test_support PRIVATE /W4 /utf-8)
else()
  target_compile_options(tinto_test_support PRIVATE -Wall -Wextra)
endif()
target_include_directories(tinto_test_support PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(tinto_test_support PUBLIC tinto_app)

add_executable(tinto-fake fake_main.cpp)
target_link_libraries(tinto-fake PRIVATE tinto_test_support tinto_cli)
if(TINTO_DIARIZATION_DLLS)
  add_custom_command(TARGET tinto-fake POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      ${TINTO_DIARIZATION_DLLS} "$<TARGET_FILE_DIR:tinto-fake>"
    VERBATIM)
endif()
if(MSVC)
  # UTF-8 process code page, like the shipped tinto (see cli/tinto.manifest).
  target_sources(tinto-fake PRIVATE ${PROJECT_SOURCE_DIR}/cli/tinto.manifest)
  target_compile_options(tinto-fake PRIVATE /W4 /utf-8)
else()
  target_compile_options(tinto-fake PRIVATE -Wall -Wextra)
endif()
