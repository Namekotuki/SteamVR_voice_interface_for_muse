#!/usr/bin/env bash
# Build on Linux. With OpenVR (default) it fetches the SDK and links
# lib/linux64 (or lib/linuxarm64 on ARM64 / Steam Frame standalone).
# Use KLEIA_WITH_OPENVR=OFF for a core-only headless build + tests.
set -euo pipefail
cd "$(dirname "$0")/.."
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DKLEIA_WITH_OPENVR="${KLEIA_WITH_OPENVR:-ON}"
cmake --build build -j"$(nproc)"
./build/steamvr_voice_interface_for_muse_tests
echo "Built: build/steamvr-voice-interface-for-muse"
