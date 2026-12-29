cmake_minimum_required(VERSION 3.20)
# Project: SteamVR Voice Interface for Muse. a20 removed the
# historical codename from every file/folder name and internal
# identifier; see include/muse_voice/naming.hpp.
project(steamvr-voice-interface-for-muse LANGUAGES CXX)

# Single source of truth for the release label: the VERSION file at the
# project root (beta stage since b1: "b" + number; alpha was "a" + number).
# Bump the number there for each release; it flows into the startup log,
# --version, and the packaged zip names (tools/package-release.sh).
# Register VERSION as a configure dependency: file(READ) alone does
# not make the build system re-run CMake when VERSION changes, so an
# existing build directory (the ARM64 one, which is built with a bare
# `cmake --build`) kept compiling main.cpp with the previous release's
# -DMUSE_VOICE_VERSION_LABEL after a bump. That shipped a b12 binary
# self-reporting b11 (UI label + updater), looping the update offer.
# configure_file COPYONLY records the dependency in Make/Ninja, and
# CMAKE_CONFIGURE_DEPENDS covers generators that honor the property.
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/VERSION"
               "${CMAKE_CURRENT_BINARY_DIR}/VERSION.stamp" COPYONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
             "${CMAKE_CURRENT_SOURCE_DIR}/VERSION")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" MUSE_VOICE_VERSION_LABEL)
string(STRIP "${MUSE_VOICE_VERSION_LABEL}" MUSE_VOICE_VERSION_LABEL)
if(NOT MUSE_VOICE_VERSION_LABEL MATCHES "^[ab][0-9]+$")
  message(FATAL_ERROR "VERSION must look like a<number> or b<number> (got '${MUSE_VOICE_VERSION_LABEL}')")
endif()
message(STATUS "SteamVR Voice Interface for Muse version: ${MUSE_VOICE_VERSION_LABEL}")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# ---- Platform-independent core (Windows / Linux / SteamOS ARM64) ----
add_library(steamvr_voice_interface_for_muse_core STATIC
  src/log.cpp
  src/avatar.cpp
  src/branding.cpp
  src/naming.cpp
  src/state.cpp
  src/adapter.cpp
  src/browser_adapter.cpp
  src/browser_launch.cpp
  src/embedded_adapter.cpp
  src/json.cpp
  src/config.cpp
  src/i18n.cpp
  src/jp_font.cpp
  src/panel.cpp
  src/chat_log.cpp
  src/chat_switch.cpp
  src/dashboard.cpp
  src/placement.cpp
  src/updater.cpp
)
target_include_directories(steamvr_voice_interface_for_muse_core PUBLIC include)
if(WIN32)
  # Browser adapter (a8): loopback socket CDP client.
  # Updater (a15): WinHTTP for GitHub Releases HTTPS.
  target_link_libraries(steamvr_voice_interface_for_muse_core PUBLIC ws2_32 winhttp)
endif()
find_package(Threads REQUIRED)
target_link_libraries(steamvr_voice_interface_for_muse_core PUBLIC Threads::Threads)

# ---- Embedded browser (a14, Windows WebView2) ----
# OFF by default so core/tests build anywhere; the release script
# fetches the pinned SDK (tools/fetch-webview2.sh) and turns this
# on. MUSE_VOICE_WEBVIEW2_DIR points at the extracted SDK root with
# build/native/include/WebView2.h and build/native/x64/
# WebView2Loader.dll. The loader is loaded dynamically at
# runtime, so nothing links against the SDK import library and
# the exe still starts (with a clear error) if the DLL/runtime
# is missing. Linux/SteamOS keeps the stub: WebView2 does not
# exist there (see docs/embedded-browser.md).
option(MUSE_VOICE_WITH_WEBVIEW2 "Build the WebView2 embedded adapter" OFF)
set(MUSE_VOICE_WEBVIEW2_DIR "" CACHE PATH "Extracted WebView2 SDK root")
if(MUSE_VOICE_WITH_WEBVIEW2)
  if(NOT WIN32)
    message(FATAL_ERROR "MUSE_VOICE_WITH_WEBVIEW2 is Windows-only")
  endif()
  set(_wv2_inc "${MUSE_VOICE_WEBVIEW2_DIR}/build/native/include")
  if(NOT EXISTS "${_wv2_inc}/WebView2.h")
    message(FATAL_ERROR
      "WebView2.h not found under MUSE_VOICE_WEBVIEW2_DIR=${MUSE_VOICE_WEBVIEW2_DIR} "
      "(run tools/fetch-webview2.sh)")
  endif()
  target_sources(steamvr_voice_interface_for_muse_core PRIVATE src/embedded_webview2.cpp)
  target_include_directories(steamvr_voice_interface_for_muse_core PRIVATE "${_wv2_inc}")
  target_compile_definitions(steamvr_voice_interface_for_muse_core PRIVATE MUSE_VOICE_HAVE_WEBVIEW2)
  # a33: the WebView2 loader rejects environment creation with
  # E_INVALIDARG when TargetCompatibleBrowserVersion is null or
  # unparseable. The official default (WebView2EnvironmentOptions.h,
  # which needs WRL and so cannot be included under MinGW) is the
  # runtime version matching the SDK; extract it from the SDK
  # header so the hand-written EnvOptions can return it.
  set(_wv2_opts_h "${_wv2_inc}/WebView2EnvironmentOptions.h")
  if(EXISTS "${_wv2_opts_h}")
    file(STRINGS "${_wv2_opts_h}" _wv2_ver_line
         REGEX "CORE_WEBVIEW_TARGET_PRODUCT_VERSION")
    string(REGEX MATCH "L\"([0-9.]+)\"" _wv2_ver_match "${_wv2_ver_line}")
    if(CMAKE_MATCH_1)
      message(STATUS "WebView2 target compatible version: ${CMAKE_MATCH_1}")
      target_compile_definitions(steamvr_voice_interface_for_muse_core
        PRIVATE MUSE_VOICE_WEBVIEW2_TARGET_VERSION="${CMAKE_MATCH_1}")
    endif()
  endif()
  target_link_libraries(steamvr_voice_interface_for_muse_core PUBLIC ole32)
  if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
    # Cross-compiling from a case-sensitive filesystem: the SDK
    # includes "EventToken.h", MinGW ships <eventtoken.h>.
    set(_wv2_shim "${CMAKE_BINARY_DIR}/webview2-shim")
    file(MAKE_DIRECTORY "${_wv2_shim}")
    file(WRITE "${_wv2_shim}/EventToken.h"
         "#pragma once\n#include <eventtoken.h>\n")
    target_include_directories(steamvr_voice_interface_for_muse_core PRIVATE "${_wv2_shim}")
  endif()
endif()

# ---- OpenVR shell (optional so core/tests build anywhere) ----
option(MUSE_VOICE_WITH_OPENVR "Build the SteamVR/OpenVR overlay shell" ON)
# Point this at an existing OpenVR SDK checkout to skip the download:
#   cmake -DMUSE_VOICE_OPENVR_DIR=C:/path/to/openvr ..
set(MUSE_VOICE_OPENVR_DIR "" CACHE PATH "Existing OpenVR SDK directory (optional)")

add_executable(steamvr-voice-interface-for-muse src/main.cpp)
if(WIN32)
  # a47: GUI subsystem -- no debug console window on launch
  # (logs go to muse-voice.log; CLI modes attach to the
  # parent terminal, see main()). WinMain shim is in main.cpp.
  set_target_properties(steamvr-voice-interface-for-muse
    PROPERTIES WIN32_EXECUTABLE TRUE)
  # Desktop settings window (a8): Windows PC only. A Steam Frame
  # standalone build omits this file; the VR dashboard remains.
  target_sources(steamvr-voice-interface-for-muse PRIVATE src/desktop_window.cpp)
  # a49: application icon (exe / taskbar / tray / window),
  # embedded as a Windows resource. The .ico is generated
  # from the generic Muse mark by tools/gen-app-icon.py
  # (needs Pillow); generate it at configure time when it
  # is missing (e.g. a fresh source checkout, where the
  # binary asset may not be present) and build without an
  # icon, with a warning, when that is not possible.
  if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/app-icon.ico")
    find_program(MUSE_VOICE_PYTHON NAMES python3 python)
    if(MUSE_VOICE_PYTHON)
      execute_process(
        COMMAND "${MUSE_VOICE_PYTHON}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/gen-app-icon.py"
        RESULT_VARIABLE _icon_result
        OUTPUT_QUIET ERROR_QUIET)
    endif()
  endif()
  if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/app-icon.ico")
    target_sources(steamvr-voice-interface-for-muse PRIVATE src/app.rc)
  else()
    message(WARNING
      "assets/app-icon.ico missing and could not be generated "
      "(tools/gen-app-icon.py needs Python + Pillow); "
      "building without an application icon")
  endif()
  target_link_libraries(steamvr-voice-interface-for-muse PRIVATE gdi32 user32 shell32)
endif()
target_link_libraries(steamvr-voice-interface-for-muse PRIVATE steamvr_voice_interface_for_muse_core)
target_compile_definitions(steamvr-voice-interface-for-muse PRIVATE
  MUSE_VOICE_VERSION_LABEL="${MUSE_VOICE_VERSION_LABEL}")

if(MUSE_VOICE_WITH_OPENVR)
  if(MUSE_VOICE_OPENVR_DIR)
    set(openvr_SOURCE_DIR "${MUSE_VOICE_OPENVR_DIR}")
  else()
    include(FetchContent)
    FetchContent_Declare(openvr
      GIT_REPOSITORY https://github.com/ValveSoftware/openvr.git
      GIT_TAG master
      GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(openvr)
  endif()

  target_include_directories(steamvr-voice-interface-for-muse PRIVATE
    "${openvr_SOURCE_DIR}/headers")
  target_compile_definitions(steamvr-voice-interface-for-muse PRIVATE MUSE_VOICE_HAVE_OPENVR)
  if(NOT WIN32)
    # Linux/SteamOS GPU texture path dlopen's libEGL/libGLESv2
    # at runtime (no link-time dependency on them).
    target_link_libraries(steamvr-voice-interface-for-muse PRIVATE
      ${CMAKE_DL_LIBS})
  endif()

  if(WIN32)
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
      set(OPENVR_LIB_DIR "${openvr_SOURCE_DIR}/lib/win64")
    else()
      set(OPENVR_LIB_DIR "${openvr_SOURCE_DIR}/lib/win32")
    endif()
    target_link_libraries(steamvr-voice-interface-for-muse PRIVATE
      "${OPENVR_LIB_DIR}/openvr_api.lib")
    # Persistent D3D11 panel texture (v0.2.2): in-place updates via a
    # DXGI shared handle instead of SetOverlayRaw, which blinked.
    target_link_libraries(steamvr-voice-interface-for-muse PRIVATE d3d11 dxgi)
    # The SDK ships the DLL under bin/, not lib/.
    if(CMAKE_SIZEOF_VOID_P EQUAL 8)
      set(OPENVR_BIN_DIR "${openvr_SOURCE_DIR}/bin/win64")
    else()
      set(OPENVR_BIN_DIR "${openvr_SOURCE_DIR}/bin/win32")
    endif()
    add_custom_command(TARGET steamvr-voice-interface-for-muse POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${OPENVR_BIN_DIR}/openvr_api.dll" $<TARGET_FILE_DIR:steamvr-voice-interface-for-muse>)
  elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
    # Steam Frame standalone (SteamOS ARM64): the SDK's
    # libopenvr_api.so has no SONAME, so link against a
    # stub with SONAME libopenvr_api.so (tools/
    # openvr_stub.c) and ship the real library next to
    # the executable, found via $ORIGIN rpath. No
    # build-machine paths end up in the distributed
    # binary.
    enable_language(C)
    add_library(openvr_api_stub SHARED tools/openvr_stub.c)
    set_target_properties(openvr_api_stub PROPERTIES
      OUTPUT_NAME openvr_api
      NO_SONAME OFF)
    target_link_libraries(steamvr-voice-interface-for-muse PRIVATE
      openvr_api_stub)
    set_target_properties(steamvr-voice-interface-for-muse PROPERTIES
      BUILD_RPATH "$ORIGIN"
      INSTALL_RPATH "$ORIGIN"
      BUILD_WITH_INSTALL_RPATH TRUE
      SKIP_BUILD_RPATH FALSE)
    add_custom_command(TARGET steamvr-voice-interface-for-muse POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${openvr_SOURCE_DIR}/lib/linuxarm64/libopenvr_api.so"
        $<TARGET_FILE_DIR:steamvr-voice-interface-for-muse>)
  else()
    target_link_libraries(steamvr-voice-interface-for-muse PRIVATE
      "${openvr_SOURCE_DIR}/lib/linux64/libopenvr_api.so")
    set_target_properties(steamvr-voice-interface-for-muse PROPERTIES
      BUILD_RPATH "${openvr_SOURCE_DIR}/lib/linux64")
  endif()
endif()

# Assets + example config next to the executable
add_custom_command(TARGET steamvr-voice-interface-for-muse POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory
    "${CMAKE_CURRENT_SOURCE_DIR}/assets" $<TARGET_FILE_DIR:steamvr-voice-interface-for-muse>/assets
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${CMAKE_CURRENT_SOURCE_DIR}/steamvr-voice-interface-for-muse.cfg.example"
    $<TARGET_FILE_DIR:steamvr-voice-interface-for-muse>/steamvr-voice-interface-for-muse.cfg.example)

# ---- Tests (headless, no headset / SteamVR needed) ----
enable_testing()
add_executable(steamvr_voice_interface_for_muse_tests tests/test_core.cpp)
target_link_libraries(steamvr_voice_interface_for_muse_tests PRIVATE steamvr_voice_interface_for_muse_core)
add_test(NAME steamvr_voice_interface_for_muse_core_tests COMMAND steamvr_voice_interface_for_muse_tests)
