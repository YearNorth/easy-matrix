# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 YearNorth
cmake_minimum_required(VERSION 3.24)
project(easy-matrix VERSION 2.4.0 LANGUAGES CXX)
# The newest OBS release this plugin has been verified on. Update it after testing a new one.
set(EASY_MATRIX_TESTED_OBS "33.0.1")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# As in the official plugin template: export only the module entry points.
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
set(CMAKE_AUTOMOC ON)
if(MSVC)
  add_compile_options(/utf-8) # Sources and tests contain non-ASCII text.
endif()
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
option(EASY_MATRIX_BUILD_TESTS "Build configuration and routing tests" ON)
option(EASY_MATRIX_BUILD_HARNESS "Build a standalone libobs test application" OFF)
# The standalone app, on the suite's shared engine (suite-engine, next to this repository).
set(SUITE_ENGINE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../suite-engine" CACHE PATH "Shared engine (suite-engine)")
option(EASY_MATRIX_BUILD_APP "Build the standalone EasyMatrix app (needs suite-engine, FFmpeg and the NDI SDK)" OFF)
set(OBS_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.deps/obs-src" CACHE PATH "OBS source tree (for local SDK fallback)")
set(OBS_APP_PATH "/Applications/OBS.app" CACHE PATH "Installed OBS application on macOS")
set(OBS_INSTALL_PATH "C:/Program Files/obs-studio" CACHE PATH "Installed OBS directory on Windows")
set(OBS_SDK_ROOT "" CACHE PATH "OBS development SDK prefix on Windows/macOS")
set(OBS_IMPORT_LIBS "${CMAKE_CURRENT_SOURCE_DIR}/.deps/obs-libs" CACHE PATH "obs.lib and obs-frontend-api.lib on Windows")
set(SIMDE_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.deps/simde-0.8.2" CACHE PATH "SIMDe headers for the local OBS SDK fallback")
if(OBS_SDK_ROOT)
  list(PREPEND CMAKE_PREFIX_PATH "${OBS_SDK_ROOT}")
endif()
# In a cross build .deps/qt6 is the host Qt (QT_HOST_PATH); the toolchain points at the target Qt.
if(NOT CMAKE_CROSSCOMPILING AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.deps/qt6/lib/cmake/Qt6/Qt6Config.cmake")
  list(PREPEND CMAKE_PREFIX_PATH "${CMAKE_CURRENT_SOURCE_DIR}/.deps/qt6")
endif()
find_package(Qt6 6.11 REQUIRED COMPONENTS Core Gui Widgets)
find_package(libobs QUIET CONFIG)
find_package(obs-frontend-api QUIET CONFIG)
if(NOT TARGET OBS::libobs OR NOT TARGET OBS::obs-frontend-api)
  if(TARGET OBS::libobs OR TARGET OBS::obs-frontend-api)
    message(FATAL_ERROR "Incomplete OBS SDK: both libobs and obs-frontend-api packages are required.")
  endif()
  if(NOT EXISTS "${OBS_SOURCE_DIR}/libobs/obs.h")
    message(FATAL_ERROR "OBS SDK missing. Supply OBS_SDK_ROOT / CMAKE_PREFIX_PATH, or use the scripts/bootstrap-* helper for your platform.")
  endif()
  file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/obs-config")
  file(WRITE "${CMAKE_BINARY_DIR}/obs-config/obsconfig.h" "#pragma once\n#define OBS_RELEASE_CANDIDATE 0\n#define OBS_BETA 0\n")
  add_library(OBS::libobs SHARED IMPORTED)
  add_library(OBS::obs-frontend-api SHARED IMPORTED)
  if(APPLE)
    set_target_properties(OBS::libobs PROPERTIES
      IMPORTED_LOCATION "${OBS_APP_PATH}/Contents/Frameworks/libobs.framework/libobs"
      INTERFACE_INCLUDE_DIRECTORIES "${OBS_SOURCE_DIR}/libobs;${CMAKE_BINARY_DIR}/obs-config;${SIMDE_INCLUDE_DIR}")
    set_target_properties(OBS::obs-frontend-api PROPERTIES
      IMPORTED_LOCATION "${OBS_APP_PATH}/Contents/Frameworks/libobs-frontend-api.1.dylib"
      INTERFACE_INCLUDE_DIRECTORIES "${OBS_SOURCE_DIR}/frontend/api")
  elseif(WIN32)
    set_target_properties(OBS::libobs PROPERTIES
      IMPORTED_IMPLIB "${OBS_IMPORT_LIBS}/obs.lib"
      IMPORTED_LOCATION "${OBS_INSTALL_PATH}/bin/64bit/obs.dll"
      INTERFACE_INCLUDE_DIRECTORIES "${OBS_SOURCE_DIR}/libobs;${CMAKE_BINARY_DIR}/obs-config;${SIMDE_INCLUDE_DIR}")
    set_target_properties(OBS::obs-frontend-api PROPERTIES
      IMPORTED_IMPLIB "${OBS_IMPORT_LIBS}/obs-frontend-api.lib"
      IMPORTED_LOCATION "${OBS_INSTALL_PATH}/bin/64bit/obs-frontend-api.dll"
      INTERFACE_INCLUDE_DIRECTORIES "${OBS_SOURCE_DIR}/frontend/api")
  endif()
endif()

# The routing rules and the saved format: no OBS, only QtCore, with tests of their own.
add_library(matrix-config STATIC src/matrix-config.cpp src/matrix-config.hpp src/routing-model.cpp src/routing-model.hpp)
target_link_libraries(matrix-config PUBLIC Qt6::Core)
target_include_directories(matrix-config PUBLIC src)
# The words the user reads, in every language, built into the program (data/locale).
add_library(matrix-text STATIC src/text.cpp src/text.hpp)
target_link_libraries(matrix-text PUBLIC Qt6::Core)
target_include_directories(matrix-text PUBLIC src)
file(GLOB EASY_MATRIX_LOCALES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/data/locale/*.ini")
qt_add_resources(matrix-text easy-matrix-locale PREFIX "/easy-matrix/locale"
  BASE "${CMAKE_CURRENT_SOURCE_DIR}/data/locale" FILES ${EASY_MATRIX_LOCALES})
# The panel, the controller and the window logic of the outputs: no engine type. Each program
# links it with an engine that defines how surfaces draw (see src/render-surface.hpp).
add_library(matrix-panel STATIC
  src/projector.cpp src/render-surface.hpp
  src/matrix-controller.cpp src/matrix-controller.hpp
  src/about.cpp src/about.hpp
  src/matrix-dock.cpp src/matrix-dock.hpp
  src/canvas-editor.cpp src/canvas-editor.hpp
  src/wide-scene-editor.cpp src/wide-scene-editor.hpp
  src/multiview-editor.cpp src/multiview-editor.hpp
  src/suite-link.hpp
  src/video-engine.hpp)
target_link_libraries(matrix-panel PUBLIC matrix-config matrix-text Qt6::Widgets)
target_compile_definitions(matrix-panel PUBLIC QT_NO_KEYWORDS
  EASY_MATRIX_VERSION="${PROJECT_VERSION}" EASY_MATRIX_TESTED_OBS="${EASY_MATRIX_TESTED_OBS}")
# The OBS engine behind the VideoEngine interface, and how its surfaces draw.
# The multiviewer's load rules, from the MultiMonitor plugin: no OBS, no Qt, tested on their own.
add_library(matrix-load STATIC src/monitor/load-model.cpp src/monitor/load-model.hpp)
target_include_directories(matrix-load PUBLIC src)
add_library(matrix-ui STATIC
  src/obs-surface.cpp
  src/obs-render.hpp src/obs-video-engine.cpp src/obs-video-engine.hpp
  src/obs-suite-link.cpp src/obs-suite-link.hpp
  # The multiviewer's indicators, from the MultiMonitor plugin.
  src/monitor/audio-meter.cpp src/monitor/audio-meter.hpp
  src/monitor/gpu-usage.cpp src/monitor/gpu-usage.hpp
  src/monitor/stats-monitor.cpp src/monitor/stats-monitor.hpp
  src/monitor/clock-monitor.cpp src/monitor/clock-monitor.hpp
  src/monitor/source-capture.cpp src/monitor/source-capture.hpp)
target_link_libraries(matrix-ui PUBLIC matrix-panel matrix-load OBS::libobs OBS::obs-frontend-api)
# GPU load: the I/O Registry on macOS, the performance counters on Windows. The multiviewer
# kept over OBS's main window: AppKit's window order on macOS (window-order.mm).
if(APPLE)
  enable_language(OBJCXX)
  target_sources(matrix-ui PRIVATE src/window-order.mm src/window-order.hpp)
  target_link_libraries(matrix-ui PUBLIC "-framework IOKit" "-framework CoreFoundation" "-framework AppKit")
elseif(WIN32)
  target_sources(matrix-ui PRIVATE src/window-order.cpp src/window-order.hpp)
  target_link_libraries(matrix-ui PUBLIC pdh)
endif()
foreach(_target matrix-config matrix-text matrix-panel matrix-load matrix-ui)
  if(MSVC)
    target_compile_options(${_target} PRIVATE /W4)
  else()
    target_compile_options(${_target} PRIVATE -Wall -Wextra -Wpedantic)
  endif()
endforeach()
add_library(easy-matrix MODULE src/plugin-main.cpp
  src/obs-remote.cpp src/obs-remote.hpp src/obs-websocket-api.h)
target_link_libraries(easy-matrix PRIVATE matrix-ui)
set_target_properties(easy-matrix PROPERTIES PREFIX "")
if(APPLE)
  set_target_properties(easy-matrix PROPERTIES BUNDLE TRUE BUNDLE_EXTENSION plugin
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/cmake/Info.plist.in"
    BUILD_RPATH "${OBS_APP_PATH}/Contents/Frameworks"
    INSTALL_RPATH "@executable_path/../Frameworks")
  install(TARGETS easy-matrix LIBRARY DESTINATION . BUNDLE DESTINATION .)
elseif(WIN32)
  enable_language(RC)
  configure_file(cmake/version.rc.in "${CMAKE_CURRENT_BINARY_DIR}/version.rc" @ONLY)
  target_sources(easy-matrix PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/version.rc")
  install(TARGETS easy-matrix RUNTIME DESTINATION easy-matrix LIBRARY DESTINATION easy-matrix)
else()
  message(FATAL_ERROR "This release targets macOS and Windows.")
endif()
if(EASY_MATRIX_BUILD_APP)
  if(NOT EXISTS "${SUITE_ENGINE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "suite-engine not found in SUITE_ENGINE_DIR=${SUITE_ENGINE_DIR}")
  endif()
  find_package(Qt6 6.8 REQUIRED COMPONENTS OpenGLWidgets)
  add_subdirectory("${SUITE_ENGINE_DIR}" suite-engine)
  # The show file and the OBS import: QtCore only.
  add_library(matrix-app-model STATIC
    src/app/show-file.cpp src/app/show-file.hpp
    src/app/obs-import.cpp src/app/obs-import.hpp)
  target_link_libraries(matrix-app-model PUBLIC matrix-config)
  target_include_directories(matrix-app-model PUBLIC src/app)
  # The engine behind VideoEngine, and how the app's windows draw.
  add_library(matrix-app-engine STATIC
    src/app/canvas-engine.cpp src/app/canvas-engine.hpp src/app/canvas-surface.cpp)
  target_link_libraries(matrix-app-engine PUBLIC matrix-panel matrix-app-model suite::engine Qt6::OpenGLWidgets)
  if(APPLE)
    target_link_libraries(matrix-app-engine PUBLIC "-framework IOKit" "-framework CoreFoundation")
  endif()
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.deps/qt6/plugins")
    # Development builds and tests find the Qt plugins of .deps/qt6 without QT_PLUGIN_PATH.
    target_compile_definitions(matrix-app-engine PUBLIC EASY_MATRIX_DEV_QT_PLUGINS="${CMAKE_CURRENT_SOURCE_DIR}/.deps/qt6/plugins")
  endif()
  foreach(_target matrix-app-model matrix-app-engine)
    if(MSVC)
      target_compile_options(${_target} PRIVATE /W4)
    else()
      target_compile_options(${_target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
  endforeach()
  add_executable(easy-matrix-app MACOSX_BUNDLE WIN32
    src/app/main.cpp src/app/main-window.cpp src/app/main-window.hpp)
  target_link_libraries(easy-matrix-app PRIVATE matrix-app-engine)
  set_target_properties(easy-matrix-app PROPERTIES OUTPUT_NAME "EasyMatrix")
  if(APPLE AND TARGET Qt6::QDarwinCameraPermissionPlugin)
    target_link_libraries(easy-matrix-app PRIVATE Qt6::QDarwinCameraPermissionPlugin Qt6::QDarwinMicrophonePermissionPlugin)
    target_compile_definitions(easy-matrix-app PRIVATE EASY_MATRIX_STATIC_PERMISSION_PLUGINS)
  endif()
  if(APPLE)
    set_target_properties(easy-matrix-app PROPERTIES
      MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/cmake/AppInfo.plist.in"
      MACOSX_BUNDLE_GUI_IDENTIFIER "it.easymatrix.app"
      MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
      MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
      BUILD_RPATH "${NDI_LIBRARY_DIR}")
  endif()
endif()
if(EASY_MATRIX_BUILD_TESTS)
  enable_testing()
  add_executable(matrix-config-tests tests/config-tests.cpp)
  target_link_libraries(matrix-config-tests PRIVATE matrix-config)
  add_test(NAME matrix-config COMMAND matrix-config-tests)
  add_executable(matrix-load-tests tests/load-tests.cpp)
  target_link_libraries(matrix-load-tests PRIVATE matrix-load)
  add_test(NAME matrix-load COMMAND matrix-load-tests)
  add_executable(matrix-routing-tests tests/routing-tests.cpp)
  target_link_libraries(matrix-routing-tests PRIVATE matrix-config)
  add_test(NAME matrix-routing COMMAND matrix-routing-tests)
  add_executable(matrix-locale-tests tests/locale-tests.cpp)
  target_link_libraries(matrix-locale-tests PRIVATE matrix-text)
  target_compile_definitions(matrix-locale-tests PRIVATE EASY_MATRIX_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME matrix-locale COMMAND matrix-locale-tests)
  add_executable(matrix-config-stress-tests tests/config-stress-tests.cpp)
  target_link_libraries(matrix-config-stress-tests PRIVATE matrix-config)
  add_test(NAME matrix-config-stress COMMAND matrix-config-stress-tests)
  if(EASY_MATRIX_BUILD_APP)
    add_executable(matrix-import-tests tests/import-tests.cpp)
    target_link_libraries(matrix-import-tests PRIVATE matrix-app-model)
    target_compile_definitions(matrix-import-tests PRIVATE EASY_MATRIX_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
    add_test(NAME matrix-import COMMAND matrix-import-tests)
    add_executable(matrix-engine-tests tests/engine-tests.cpp)
    target_link_libraries(matrix-engine-tests PRIVATE matrix-app-engine)
    if(APPLE)
      set_target_properties(matrix-engine-tests PROPERTIES BUILD_RPATH "${NDI_LIBRARY_DIR}")
    endif()
    add_test(NAME matrix-engine COMMAND matrix-engine-tests)
  endif()
endif()
if(EASY_MATRIX_BUILD_HARNESS)
  add_executable(matrix-harness MACOSX_BUNDLE tests/harness.cpp)
  target_link_libraries(matrix-harness PRIVATE matrix-ui)
  if(APPLE)
    set_target_properties(matrix-harness PROPERTIES BUILD_RPATH "${OBS_APP_PATH}/Contents/Frameworks"
      MACOSX_BUNDLE_GUI_IDENTIFIER "it.easymatrix.lab" MACOSX_BUNDLE_BUNDLE_NAME "EasyMatrix Lab")
  endif()
  # The lab's "suite" section: QuickOverlay's and TimeManager's own controllers and interface
  # (obs/integration.cpp), built from their sources, so the presets talk to the real plugins'
  # code through OBS's proc handler. Their panels need OBS's frontend, which the lab has not.
  # This repository sits in the suite's folder, next to the other plugins (older checkouts: in a
  # YearNorth folder beside it).
  set(_suite_default "${CMAKE_CURRENT_SOURCE_DIR}/..")
  if(NOT EXISTS "${_suite_default}/QuickOverlay")
    set(_suite_default "${CMAKE_CURRENT_SOURCE_DIR}/../YearNorth")
  endif()
  set(EASY_MATRIX_SUITE_DIR "${_suite_default}" CACHE PATH "Folder with QuickOverlay, TimeManager and CuePlayer")
  set(_qo "${EASY_MATRIX_SUITE_DIR}/QuickOverlay/src")
  set(_tm "${EASY_MATRIX_SUITE_DIR}/TimeManager/src")
  # CuePlayer: only its model, for the state it writes; its calls are stood in by the lab (its
  # TAKE needs OBS's media player).
  set(_cp "${EASY_MATRIX_SUITE_DIR}/CuePlayer/src")
  if(APPLE AND EXISTS "${_qo}/obs/integration.cpp" AND EXISTS "${_tm}/obs/integration.cpp" AND EXISTS "${_cp}/model/integration.cpp")
    find_package(Qt6 6.11 REQUIRED COMPONENTS CorePrivate)
    # One library each: both have model/integration.hpp and obs/integration.hpp.
    add_library(lab-quick-overlay STATIC
      ${_qo}/model/project.cpp ${_qo}/model/csv.cpp ${_qo}/model/channel-state.cpp ${_qo}/model/sources.cpp
      ${_qo}/model/integration.cpp ${_qo}/net/http-get.cpp
      ${_qo}/controller/overlay-controller.cpp ${_qo}/controller/overlay-controller.hpp ${_qo}/obs/integration.cpp)
    target_include_directories(lab-quick-overlay PRIVATE ${_qo})
    target_link_libraries(lab-quick-overlay PUBLIC Qt6::Core Qt6::CorePrivate OBS::libobs OBS::obs-frontend-api curl)
    add_library(lab-time-manager STATIC
      ${_tm}/model/timer.cpp ${_tm}/model/integration.cpp ${_tm}/obs/board.cpp
      ${_tm}/controller/timer-controller.cpp ${_tm}/controller/timer-controller.hpp ${_tm}/obs/integration.cpp)
    target_include_directories(lab-time-manager PRIVATE ${_tm})
    target_link_libraries(lab-time-manager PUBLIC Qt6::Core OBS::libobs)
    add_library(lab-cue-player STATIC ${_cp}/model/rundown.cpp ${_cp}/model/integration.cpp)
    target_include_directories(lab-cue-player PRIVATE ${_cp})
    target_link_libraries(lab-cue-player PUBLIC Qt6::Core)
    foreach(_peer lab-quick-overlay lab-time-manager lab-cue-player)
      target_compile_definitions(${_peer} PRIVATE QT_NO_KEYWORDS)
    endforeach()
    target_link_libraries(matrix-harness PRIVATE lab-quick-overlay lab-time-manager lab-cue-player)
    target_include_directories(matrix-harness PRIVATE "${EASY_MATRIX_SUITE_DIR}" ${_qo} ${_tm} ${_cp})
    target_compile_definitions(matrix-harness PRIVATE EASY_MATRIX_LAB_SUITE)
  else()
    # Said out loud: without it the lab's "suite" section is not built, and its checks do not run.
    message(WARNING "Lab: QuickOverlay, TimeManager or CuePlayer not found in EASY_MATRIX_SUITE_DIR=${EASY_MATRIX_SUITE_DIR}: no \"suite\" section")
  endif()
endif()
