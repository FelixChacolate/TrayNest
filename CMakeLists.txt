cmake_minimum_required(VERSION 3.20)
project(TrayNest LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

add_compile_definitions(
  UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
  _WIN32_WINNT=0x0A00 NTDDI_VERSION=0x0A00000C
)
add_compile_options(/utf-8 /W4 /permissive- /EHsc)

add_library(TrayNestCore STATIC
  src/core/strings.cpp
  src/core/paths.cpp
  src/core/logger.cpp
  src/core/json.cpp
  src/rules/rule_matcher.cpp
  src/rules/config_store.cpp
  src/rules/hidden_state.cpp
  src/ipc/pipe_server.cpp
  src/win32/window_classifier.cpp
  src/win32/window_ops.cpp
  src/win32/icon_extractor.cpp
  src/win32/win_event_watcher.cpp
  src/win32/privilege.cpp
  src/win32/probe_worker.cpp
  src/win32/input_hooks.cpp
  src/win32/shell_watcher.cpp
  src/win32/virtual_desktop.cpp
  src/features/watchdog.cpp
  src/features/audio_guard.cpp
  src/features/memory_trim.cpp
  src/features/startup.cpp
  src/tray/tray_icon.cpp
  src/tray/tray_menu.cpp
  src/tray/tray_manager.cpp
  src/ui/language.cpp
  src/ui/d2d_context.cpp
  src/ui/widgets.cpp
  src/ui/quick_switcher.cpp
  src/ui/window_spy.cpp
  src/ui/hotkey_recorder.cpp
  src/ui/settings_window.cpp
  src/app/single_instance.cpp
  src/app/daemon.cpp
)

target_include_directories(TrayNestCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

target_link_libraries(TrayNestCore PUBLIC
  kernel32 user32 shell32 shlwapi advapi32 ole32 gdi32 uxtheme d2d1 dwrite psapi UIAutomationCore
  mmdevapi dwmapi comdlg32 taskschd oleaut32
)

add_executable(TrayNest WIN32 src/main.cpp resources/TrayNest.rc)
target_include_directories(TrayNest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/resources)

target_link_libraries(TrayNest PRIVATE TrayNestCore user32)
target_link_options(TrayNest PRIVATE "/MANIFESTINPUT:${CMAKE_CURRENT_SOURCE_DIR}/resources/TrayNest.manifest")
set_property(TARGET TrayNest APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/resources/TrayNest.manifest")

add_executable(TrayNestTests
  tests/test_main.cpp
  tests/test_json.cpp
  tests/test_rule_matcher.cpp
  tests/test_config_store.cpp
  tests/test_e2e_window.cpp
  tests/test_m3_integration.cpp
  tests/test_m3_taskbar.cpp
  tests/test_watchdog_logic.cpp
  tests/test_m4_close.cpp
  tests/test_m4_drag_away.cpp
  tests/test_m4_global_minimize.cpp
  tests/test_m4_perf.cpp
  tests/test_m6_settings.cpp
  tests/test_m6_quick_switcher.cpp
  tests/test_m6_window_spy.cpp
  tests/test_m6_memory.cpp
  tests/test_m6_import.cpp
  tests/test_m5_watchdog.cpp
  tests/test_m5_startup_hide.cpp
  tests/test_m6_hotkey.cpp
  tests/test_m6_hot_reload.cpp
  tests/test_gui_launch.cpp
  tests/test_startup.cpp
  tests/test_virtual_desktop.cpp
  tests/test_memory_trim_unit.cpp
  tests/test_m7_zero_deps.cpp
  tests/test_m7_integration.cpp
)

add_executable(TrayNestTestTarget WIN32 tests/e2e_target_main.cpp)
target_link_libraries(TrayNestTestTarget PRIVATE user32)
target_link_libraries(TrayNestTests PRIVATE TrayNestCore psapi)