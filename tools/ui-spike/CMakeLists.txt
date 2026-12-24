# Throwaway Windows prototype for the Quick capture flyout. Standalone: not part of the
# product build, never installed or shipped.
cmake_minimum_required(VERSION 3.20)
project(tinto_ui_spike LANGUAGES CXX RC)

set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
set(branding "${CMAKE_CURRENT_SOURCE_DIR}/../../src/branding/windows")

add_executable(tinto-ui-spike WIN32 main.cpp "${branding}/tinto.rc")
target_include_directories(tinto-ui-spike PRIVATE "${branding}")
target_compile_features(tinto-ui-spike PRIVATE cxx_std_17)
target_compile_definitions(tinto-ui-spike PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(tinto-ui-spike PRIVATE /W4 /utf-8)
target_link_libraries(tinto-ui-spike PRIVATE d2d1 dwrite dwmapi shell32 comctl32 advapi32
                      ole32 windowscodecs)
