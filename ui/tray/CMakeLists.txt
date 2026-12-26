# The Windows notification-area companion. It drives tinto through `tinto serve` and reads the
# live signal, so it links neither the core, whisper nor sherpa.
enable_language(RC)

set(branding "${PROJECT_SOURCE_DIR}/src/branding/windows")
set(tray_libraries tinto_client tinto_signal advapi32 ole32 oleaut32 shell32 user32)

# The layout and widgets, written over panel/canvas.hpp: no platform code.
set(tray_panel_sources
  panel/panel.cpp
  panel/widgets.cpp
  panel/menu.cpp
  panel/tab_capture.cpp
  panel/tab_jobs.cpp
  panel/choices.cpp
  panel/tab_trash.cpp
  panel/tab_setup.cpp
  panel/tab_health.cpp
  panel/tab_help.cpp)

add_executable(tinto-tray WIN32
  main.cpp
  backend.cpp
  update.cpp
  canvas_d2d.cpp
  render.cpp
  accessibility.cpp
  ${tray_panel_sources}
  tray.manifest
  "${branding}/tinto.rc")
target_include_directories(tinto-tray PRIVATE "${branding}" ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(tinto-tray PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
  TINTO_VERSION="${TINTO_VERSION}")
target_compile_options(tinto-tray PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4> $<$<COMPILE_LANGUAGE:CXX>:/utf-8>)
target_link_libraries(tinto-tray PRIVATE ${tray_libraries} comctl32 d2d1 dwmapi dwrite
  oleacc uiautomationcore windowscodecs)
install(TARGETS tinto-tray RUNTIME DESTINATION . COMPONENT TintoRuntime)

if(BUILD_TESTING)
  # The tray's pipes and threads against a real `tinto serve` child with the fake services.
  add_executable(tray-backend-test "${PROJECT_SOURCE_DIR}/tests/tray-backend.cpp" backend.cpp update.cpp)
  target_include_directories(tray-backend-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
  target_compile_definitions(tray-backend-test PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_compile_options(tray-backend-test PRIVATE /W4 /utf-8)
  target_link_libraries(tray-backend-test PRIVATE ${tray_libraries})
  add_test(NAME tray-backend COMMAND tray-backend-test
    "${CMAKE_CURRENT_BINARY_DIR}/test tray home" $<TARGET_FILE:tinto-fake> ${TINTO_VERSION})
  set_tests_properties(tray-backend PROPERTIES TIMEOUT 120)

  # The panel layout over a recording canvas.
  add_executable(tray-panel-test "${PROJECT_SOURCE_DIR}/tests/tray-panel.cpp" ${tray_panel_sources})
  target_include_directories(tray-panel-test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
    "${PROJECT_SOURCE_DIR}/app/include"
    "${PROJECT_SOURCE_DIR}/core/include")  # the test compares limits; the tray never does this
  target_compile_options(tray-panel-test PRIVATE /W4 /utf-8)
  add_test(NAME tray-panel COMMAND tray-panel-test)
  set_tests_properties(tray-panel PROPERTIES TIMEOUT 60)
endif()
