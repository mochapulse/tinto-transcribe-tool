# The Windows notification-area companion. It drives tinto through `tinto serve` and reads the
# live signal, so it links neither the core, whisper nor sherpa.
enable_language(RC)

set(branding "${PROJECT_SOURCE_DIR}/src/branding/windows")
set(tray_libraries tinto_client tinto_signal advapi32 ole32 oleaut32 shell32 user32)

add_executable(tinto-tray WIN32
  main.cpp
  backend.cpp
  panel.cpp
  accessibility.cpp
  tray.rc
  tray.manifest
  "${branding}/tinto.rc")
target_include_directories(tinto-tray PRIVATE "${branding}")
target_compile_definitions(tinto-tray PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
  TINTO_VERSION="${TINTO_VERSION}")
target_compile_options(tinto-tray PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4> $<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
target_link_libraries(tinto-tray PRIVATE ${tray_libraries} comctl32 d2d1 dwmapi dwrite
  uiautomationcore windowscodecs)
install(TARGETS tinto-tray RUNTIME DESTINATION . COMPONENT TintoRuntime)

if(BUILD_TESTING)
  # The tray's pipes and threads against a real `tinto serve` child with the fake services.
  add_executable(tray-backend-test "${PROJECT_SOURCE_DIR}/tests/tray-backend.cpp" backend.cpp)
  target_include_directories(tray-backend-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_compile_definitions(tray-backend-test PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_compile_options(tray-backend-test PRIVATE /W4 /utf-8)
  target_link_libraries(tray-backend-test PRIVATE ${tray_libraries})
  add_test(NAME tray-backend COMMAND tray-backend-test
    "${CMAKE_CURRENT_BINARY_DIR}/test tray home" $<TARGET_FILE:tinto-fake> ${TINTO_VERSION})
  set_tests_properties(tray-backend PROPERTIES TIMEOUT 120)
endif()
