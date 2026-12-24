cmake_minimum_required(VERSION 3.20)
# Project: SteamVR Voice Interface for Muse. a18 renamed the
# user-visible files (exe, config, zip, manifest, profiles) to
# the project name with legacy migration; see
# include/kleia/naming.hpp. Internal names (include/kleia/,
# namespace kleia, KLEIA_* options) keep the historical spelling.
project(steamvr-voice-interface-for-muse VERSION 0.2.2 LANGUAGES CXX)

# Single source of truth for the release label: the VERSION file at the
# project root (alpha stage: "a" + number, e.g. a1, a2, ...).
# Bump the number there for each release; it flows into the startup log,
# --version, and the packaged zip names (tools/package-release.sh).
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" KLEIA_VERSION_LABEL)
string(STRIP "${KLEIA_VERSION_LABEL}" KLEIA_VERSION_LABEL)
if(NOT KLEIA_VERSION_LABEL MATCHES "^a[0-9]+$")
  message(FATAL_ERROR "VERSION must look like a<number> (got '${KLEIA_VERSION_LABEL}')")
endif()
message(STATUS "SteamVR Voice Interface for Muse version: ${KLEIA_VERSION_LABEL}")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# ---- Platform-independent core (Windows / Linux / SteamOS ARM64) ----
add_library(steamvr_voice_interface_for_muse_core STATIC
  src/branding.cpp
  src/naming.cpp
  src/state.cpp
  src/adapter.cpp
  src/browser_adapter.cpp
  src/browser_launch.cpp
  src/embedded_adapter.cpp
  src/json.cpp
  src/config.cpp
  src/panel.cpp
  src/dashboard.cpp
  src/placement.cpp
  src/legacy_input.cpp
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
# on. KLEIA_WEBVIEW2_DIR points at the extracted SDK root with
# build/native/include/WebView2.h and build/native/x64/
# WebView2Loader.dll. The loader is loaded dynamically at
# runtime, so nothing links against the SDK import library and
# the exe still starts (with a clear error) if the DLL/runtime
# is missing. Linux/SteamOS keeps the stub: WebView2 does not
# exist there (see docs/embedded-browser.md).
option(KLEIA_WITH_WEBVIEW2 "Build the WebView2 embedded adapter" OFF)
set(KLEIA_WEBVIEW2_DIR "" CACHE PATH "Extracted WebView2 SDK root")
if(KLEIA_WITH_WEBVIEW2)
  if(NOT WIN32)
    message(FATAL_ERROR "KLEIA_WITH_WEBVIEW2 is Windows-only")
  endif()
  set(_wv2_inc "${KLEIA_WEBVIEW2_DIR}/build/native/include")
  if(NOT EXISTS "${_wv2_inc}/WebView2.h")
    message(FATAL_ERROR
      "WebView2.h not found under KLEIA_WEBVIEW2_DIR=${KLEIA_WEBVIEW2_DIR} "
      "(run tools/fetch-webview2.sh)")
  endif()
  target_sources(steamvr_voice_interface_for_muse_core PRIVATE src/embedded_webview2.cpp)
  target_include_directories(steamvr_voice_interface_for_muse_core PRIVATE "${_wv2_inc}")
  target_compile_definitions(steamvr_voice_interface_for_muse_core PRIVATE KLEIA_HAVE_WEBVIEW2)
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
option(KLEIA_WITH_OPENVR "Build the SteamVR/OpenVR overlay shell" ON)
# Point this at an existing OpenVR SDK checkout to skip the download:
#   cmake -DKLEIA_OPENVR_DIR=C:/path/to/openvr ..
set(KLEIA_OPENVR_DIR "" CACHE PATH "Existing OpenVR SDK directory (optional)")

add_executable(steamvr-voice-interface-for-muse src/main.cpp)
if(WIN32)
  # Desktop settings window (a8): Windows PC only. A Steam Frame
  # standalone build omits this file; the VR dashboard remains.
  target_sources(steamvr-voice-interface-for-muse PRIVATE src/desktop_window.cpp)
  target_link_libraries(steamvr-voice-interface-for-muse PRIVATE gdi32 user32 shell32)
endif()
target_link_libraries(steamvr-voice-interface-for-muse PRIVATE steamvr_voice_interface_for_muse_core)
target_compile_definitions(steamvr-voice-interface-for-muse PRIVATE
  KLEIA_VERSION_LABEL="${KLEIA_VERSION_LABEL}")

if(KLEIA_WITH_OPENVR)
  if(KLEIA_OPENVR_DIR)
    set(openvr_SOURCE_DIR "${KLEIA_OPENVR_DIR}")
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
  target_compile_definitions(steamvr-voice-interface-for-muse PRIVATE KLEIA_HAVE_OPENVR)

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
    # Steam Frame standalone (SteamOS ARM64): the SDK may not ship an
    # ARM64 lib; if linking fails here, see README roadmap (OpenXR shell).
    target_link_libraries(steamvr-voice-interface-for-muse PRIVATE
      "${openvr_SOURCE_DIR}/lib/linuxarm64/libopenvr_api.so")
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
