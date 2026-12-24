# Cross-compile to Linux aarch64 (Steam Frame standalone / SteamOS).
# Usage:
#   cmake -S . -B build-aarch64 \
#     -DCMAKE_TOOLCHAIN_FILE=tools/toolchain-linux-aarch64.cmake \
#     -DMUSE_VOICE_OPENVR_DIR=/path/to/openvr
#   cmake --build build-aarch64
#
# Requires an aarch64-linux-gnu cross toolchain (e.g. Debian/Ubuntu
# packages gcc-aarch64-linux-gnu g++-aarch64-linux-gnu) and an OpenVR
# SDK that ships lib/linuxarm64/libopenvr_api.so. Whether the Steam
# Frame standalone runtime accepts third-party OpenVR overlays at
# all is still unverified on device; see README roadmap. The core
# library + browser adapter build for aarch64 regardless, and the
# Windows-only desktop settings window is omitted automatically
# (it is only added to the build on WIN32).
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)

set(CMAKE_C_COMPILER aarch64-linux-gnu-gcc)
set(CMAKE_CXX_COMPILER aarch64-linux-gnu-g++)

set(CMAKE_FIND_ROOT_PATH /usr/aarch64-linux-gnu)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
