# Command line front end: argv parsing, help, text formatting and exit codes only. It
# includes app/ headers and nothing from core/ (enforced by tests/check-layering.cmake).
add_library(tinto_cli STATIC cli.cpp record.cpp stages.cpp setup.cpp diagnostics.cpp serve.cpp trash.cpp help.cpp)
target_include_directories(tinto_cli PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(tinto_cli PUBLIC tinto_app)
if(MSVC)
  target_compile_options(tinto_cli PRIVATE /W4 /utf-8)
else()
  target_compile_options(tinto_cli PRIVATE -Wall -Wextra)
endif()

add_executable(tinto main.cpp)
target_link_libraries(tinto PRIVATE tinto_cli)
tinto_copy_diarization_dlls(tinto)
if(MSVC)
  # UTF-8 process code page, so paths outside the system code page work (see tinto.manifest).
  target_sources(tinto PRIVATE tinto.manifest)
  target_compile_options(tinto PRIVATE /W4 /utf-8)
else()
  target_compile_options(tinto PRIVATE -Wall -Wextra)
endif()
install(TARGETS tinto RUNTIME DESTINATION . COMPONENT TintoRuntime)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  # The icon of the desktop notifications, looked up next to the executable.
  install(FILES "${PROJECT_SOURCE_DIR}/src/branding/linux/tinto.png" DESTINATION .
    COMPONENT TintoRuntime)
endif()
if(TINTO_WITH_WHISPER AND GGML_BACKEND_DL)
  set(ggml_library_dir lib)
  if(WIN32)
    # Install Windows MODULE DLLs beside tinto using the LIBRARY artifact kind.
    set(ggml_library_dir .)
  endif()
  install(TARGETS whisper ggml ggml-base ggml-cpu
    RUNTIME DESTINATION . COMPONENT TintoRuntime
    LIBRARY DESTINATION "${ggml_library_dir}" COMPONENT TintoRuntime)
  if(TARGET ggml-cuda)
    install(TARGETS ggml-cuda RUNTIME DESTINATION . COMPONENT TintoRuntime
      LIBRARY DESTINATION "${ggml_library_dir}" COMPONENT TintoRuntime)
    if(UNIX)
      set_target_properties(ggml-cuda PROPERTIES INSTALL_RPATH "$ORIGIN")
    endif()
  endif()
  if(UNIX)
    set_target_properties(tinto PROPERTIES INSTALL_RPATH "$ORIGIN/lib")
    set_target_properties(whisper ggml ggml-base ggml-cpu PROPERTIES INSTALL_RPATH "$ORIGIN")
  endif()
endif()
if(TINTO_DIARIZATION_RUNTIME)
  install(FILES ${TINTO_DIARIZATION_RUNTIME} DESTINATION . COMPONENT TintoRuntime)
elseif(TINTO_DIARIZATION_LIBS)
  set_target_properties(tinto PROPERTIES INSTALL_RPATH "$ORIGIN/lib")
  install(FILES ${TINTO_DIARIZATION_LIBS} DESTINATION lib COMPONENT TintoRuntime)
endif()
if(TINTO_WITH_DIARIZATION)
  install(FILES "${PROJECT_SOURCE_DIR}/licenses/sherpa-onnx.txt"
                "${PROJECT_SOURCE_DIR}/licenses/onnx-runtime.txt"
    DESTINATION licenses COMPONENT TintoRuntime)
endif()
if(TINTO_WITH_WHISPER)
  install(FILES "${whisper_SOURCE_DIR}/LICENSE" DESTINATION licenses
    RENAME whisper.txt COMPONENT TintoRuntime)
endif()
# The measured model table sits next to the executable, where FindBenchTablePath looks (it also
# works through the installer's bin symlink, which resolves to the executable's real folder).
install(FILES "${PROJECT_SOURCE_DIR}/data/bench-table.json" DESTINATION . COMPONENT TintoRuntime)
