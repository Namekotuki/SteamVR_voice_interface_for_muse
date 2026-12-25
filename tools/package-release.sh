#!/usr/bin/env bash
# Package a release: build Windows x64 (MinGW cross-compile) and
# Linux ARM64 standalone (zig cross-compile), run the headless
# tests, and produce both versioned packages plus a source zip.
#
# Version label comes from the VERSION file at the project root
# (beta stage since b1: "b" + number; alpha was "a" + number).
# To release the next beta, bump VERSION (b1 -> b2), then run again.
#
# Outputs (in $OUT_DIR, default: the project root):
#   steamvr-voice-interface-for-muse-win64-<version>.zip
#       runnable Windows build (attach to the GitHub release,
#       together with its .sha256 file)
#   steamvr-voice-interface-for-muse-linux-arm64-<version>.tar.gz
#       runnable Steam Frame standalone build (+ .sha256)
#   ../steamvr-voice-interface-for-muse-<version>.zip
#       source tree (parent dir; in $OUT_DIR instead when
#       OUT_DIR is set explicitly)
#
# Environment overrides:
#   OUT_DIR                 output directory (default: project root)
#   ZIG                     zig executable, or a directory
#                           containing it (default:
#                           ~/workspace/.cache/zig-x86_64-linux-0.15.2/zig)
#   OPENVR_SDK              OpenVR SDK checkout that ships
#                           lib/linuxarm64/libopenvr_api.so, used
#                           for the ARM64 build (default:
#                           ~/workspace/.cache/openvr-full).
#                           Also used for the Windows build unless
#                           MUSE_VOICE_OPENVR_DIR is set.
#   MUSE_VOICE_OPENVR_DIR   OpenVR SDK for the Windows build
#                           (default: $OPENVR_SDK if set, else
#                           ~/workspace/.cache/openvr-master)
#   AARCH64_TARGET          zig target triple for the standalone
#                           build (default: aarch64-linux-gnu.2.36)
#   AARCH64_STRIP           strip tool for the ARM64 binary
#                           (default: llvm-strip /
#                           aarch64-linux-gnu-strip from PATH or
#                           the workspace llvm-mingw cache;
#                           zig objcopy cannot strip yet)
#
# a20 removed the historical codename from every name and ended
# the legacy-name zip: a19 and earlier cannot update to a20+
# in-app and need one manual download. See docs/github-update.md
# and include/muse_voice/naming.hpp. The package names and the
# folder inside each package carry the version, so several
# versions can sit side by side without overwriting each other.
set -euo pipefail
cd "$(dirname "$0")/.."
PROJECT_ROOT="$PWD"

BASE="steamvr-voice-interface-for-muse"

VERSION="$(tr -d '[:space:]' < VERSION)"
if ! [[ "$VERSION" =~ ^[ab][0-9]+$ ]]; then
  echo "VERSION must look like a<number> or b<number> (got '$VERSION')" >&2
  exit 1
fi
echo "Packaging SteamVR Voice Interface for Muse $VERSION"

# --- Output directory ---
OUT_DIR_SET=0
if [ -n "${OUT_DIR:-}" ]; then
  OUT_DIR_SET=1
else
  OUT_DIR="$PROJECT_ROOT"
fi
mkdir -p "$OUT_DIR"
OUT_DIR="$(cd "$OUT_DIR" && pwd)"
echo "Output directory: $OUT_DIR"

# MinGW cross tools (compiler + windres for the a49 app
# icon resource) may live in the workspace cache toolchain
# instead of on PATH.
if ! command -v x86_64-w64-mingw32-windres >/dev/null 2>&1; then
  for d in "$HOME"/workspace/.cache/llvm-mingw-*/bin; do
    if [ -x "$d/x86_64-w64-mingw32-windres" ]; then
      PATH="$d:$PATH"
      break
    fi
  done
fi

# --- Toolchains (validated up front, before any long build) ---
OPENVR_DIR="${MUSE_VOICE_OPENVR_DIR:-${OPENVR_SDK:-$HOME/workspace/.cache/openvr-master}}"
if [ ! -d "$OPENVR_DIR/headers" ]; then
  echo "OpenVR SDK (Windows) not found at $OPENVR_DIR" >&2
  echo "Set MUSE_VOICE_OPENVR_DIR or OPENVR_SDK to an OpenVR SDK checkout." >&2
  exit 1
fi

OPENVR_SDK="${OPENVR_SDK:-$HOME/workspace/.cache/openvr-full}"
if [ ! -d "$OPENVR_SDK/headers" ] || \
   [ ! -f "$OPENVR_SDK/lib/linuxarm64/libopenvr_api.so" ]; then
  echo "OpenVR SDK (ARM64) not found at $OPENVR_SDK" >&2
  echo "Need headers/ and lib/linuxarm64/libopenvr_api.so;" >&2
  echo "set OPENVR_SDK to a full OpenVR SDK checkout." >&2
  exit 1
fi

ZIG="${ZIG:-$HOME/workspace/.cache/zig-x86_64-linux-0.15.2/zig}"
[ -d "$ZIG" ] && ZIG="$ZIG/zig"
if [ ! -x "$ZIG" ]; then
  echo "zig not found at $ZIG" >&2
  echo "Set ZIG to the zig executable (0.15.2) or its directory." >&2
  exit 1
fi
echo "zig: $ZIG ($("$ZIG" version))"

AARCH64_TARGET="${AARCH64_TARGET:-aarch64-linux-gnu.2.36}"

AARCH64_STRIP="${AARCH64_STRIP:-}"
if [ -z "$AARCH64_STRIP" ]; then
  for cand in llvm-strip aarch64-linux-gnu-strip; do
    if command -v "$cand" >/dev/null 2>&1; then
      AARCH64_STRIP="$(command -v "$cand")"
      break
    fi
  done
fi
if [ -z "$AARCH64_STRIP" ]; then
  for d in "$HOME"/workspace/.cache/llvm-mingw-*/bin; do
    if [ -x "$d/llvm-strip" ]; then
      AARCH64_STRIP="$d/llvm-strip"
      break
    fi
  done
fi
if [ -z "$AARCH64_STRIP" ] || [ ! -x "$AARCH64_STRIP" ]; then
  echo "No strip tool for the ARM64 binary found." >&2
  echo "Set AARCH64_STRIP to llvm-strip or aarch64-linux-gnu-strip." >&2
  exit 1
fi
echo "ARM64 strip: $AARCH64_STRIP"

# Guard against the b12 accident (a stale build directory
# shipping a binary that self-reports the previous label):
# the staged binary must contain the current VERSION label as
# a NUL-terminated string.
verify_version_label() {
  local binary="$1"
  if python3 - "$binary" "$VERSION" <<'PY'
import sys
data = open(sys.argv[1], "rb").read()
sys.exit(0 if (sys.argv[2].encode() + b"\x00") in data else 1)
PY
  then
    echo "Version label '$VERSION' verified in $binary"
  else
    echo "ERROR: $binary does not contain version label '$VERSION'." >&2
    echo "Stale build directory? Remove it and re-run." >&2
    exit 1
  fi
}

# Files shared by both packages. assets/app-icon.ico is a
# build-time-only resource (embedded into the Windows exe);
# it stays in the repo but is excluded from distributed
# packages (assets/app-icon.png is shipped, the standalone
# installer uses it as the desktop icon).
stage_common() {
  local stage="$1" openvr_dir="$2"
  mkdir -p "$stage/docs/images"
  cp docs/embedded-browser.md docs/github-update.md docs/development.md "$stage/docs/"
  cp docs/images/*.png "$stage/docs/images/"
  # assets/ includes the SteamVR manifests and input bindings.
  cp -r assets "$stage/"
  rm -f "$stage/assets/app-icon.ico"
  cp "$BASE.cfg.example" README.md README.en.md CHANGELOG.md VERSION \
     LICENSE LICENSE-noto.txt THIRD-PARTY-NOTICES.md "$stage/"
  # OpenVR license, if present in the SDK checkout
  local lic
  for lic in "$openvr_dir/LICENSE" "$openvr_dir/LICENSE.txt"; do
    if [ -f "$lic" ]; then
      cp "$lic" "$stage/LICENSE-openvr.txt"
      break
    fi
  done
  # Sanity: required notices/docs present, build-time icon absent.
  local f
  for f in LICENSE THIRD-PARTY-NOTICES.md docs/development.md \
           docs/images assets/app-icon.png assets/app-header.png; do
    if [ ! -e "$stage/$f" ]; then
      echo "ERROR: staged package is missing $f ($stage)" >&2
      exit 1
    fi
  done
  if [ -e "$stage/assets/app-icon.ico" ]; then
    echo "ERROR: assets/app-icon.ico must not be distributed ($stage)" >&2
    exit 1
  fi
}

# Checksum file next to the package, containing just
# "<sha256>  <basename>" (the updater verifies it; see
# docs/github-update.md).
write_checksum() {
  (cd "$OUT_DIR" && sha256sum "$1" > "$1.sha256" && cat "$1.sha256")
}

# --- Embedded browser SDK (a14 WebView2) ---
WEBVIEW2_DIR="$(tools/fetch-webview2.sh | tail -n 1)"
echo "WebView2 SDK: $WEBVIEW2_DIR"

# --- Windows x64 build (cross-compile) ---
cmake -S . -B build-win64 \
  -DCMAKE_TOOLCHAIN_FILE=tools/toolchain-mingw64.cmake \
  -DMUSE_VOICE_OPENVR_DIR="$OPENVR_DIR" \
  -DMUSE_VOICE_WITH_WEBVIEW2=ON \
  -DMUSE_VOICE_WEBVIEW2_DIR="$WEBVIEW2_DIR" \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build-win64 -j"$(nproc)"

# --- Linux ARM64 standalone build (zig cross-compile) ---
# The SDK's lib/linuxarm64/libopenvr_api.so has no SONAME, so
# CMake links the tools/openvr_stub.c stub (SONAME
# libopenvr_api.so) and the real library ships next to the
# executable, found via $ORIGIN RUNPATH. The generated
# toolchain file lives in the build directory (not the source
# tree) so its path is stable across runs.
mkdir -p build-aarch64
ARM_TOOLCHAIN="$PROJECT_ROOT/build-aarch64/zig-aarch64-toolchain.cmake"
write_arm_toolchain() {
  cat > "$ARM_TOOLCHAIN" <<EOF
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(CMAKE_C_COMPILER "$ZIG" cc -target $AARCH64_TARGET)
set(CMAKE_CXX_COMPILER "$ZIG" c++ -target $AARCH64_TARGET)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
EOF
}
write_arm_toolchain
# CMake cannot switch compiler/toolchain inside an existing
# build directory; wipe it when either changed (e.g. the old
# ad-hoc /tmp toolchain file) instead of failing obscurely.
if [ -f build-aarch64/CMakeCache.txt ]; then
  cached_toolchain="$(sed -n 's/^CMAKE_TOOLCHAIN_FILE:[^=]*=//p' \
    build-aarch64/CMakeCache.txt | head -n 1)"
  if [ -n "$cached_toolchain" ] && [ "$cached_toolchain" != "$ARM_TOOLCHAIN" ]; then
    echo "build-aarch64 used toolchain '$cached_toolchain'; reconfiguring from scratch"
    rm -rf build-aarch64
    mkdir -p build-aarch64
    # Regenerate: the wipe removed the toolchain file too.
    write_arm_toolchain
  fi
fi
cmake -S . -B build-aarch64 \
  -DCMAKE_TOOLCHAIN_FILE="$ARM_TOOLCHAIN" \
  -DMUSE_VOICE_OPENVR_DIR="$OPENVR_SDK" \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build-aarch64 -j"$(nproc)"

# --- Headless tests (native build) ---
cmake -S . -B build -DMUSE_VOICE_WITH_OPENVR=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
./build/steamvr_voice_interface_for_muse_tests
./build/$BASE --version

# --- Stage runnable Windows zip ---
WIN_STAGE="dist-win64/$BASE-$VERSION"
rm -rf dist-win64
mkdir -p "$WIN_STAGE"
cp "build-win64/$BASE.exe" "$WIN_STAGE/"
cp build-win64/openvr_api.dll "$WIN_STAGE/"
# a14 embedded adapter: loader DLL next to the exe (loaded
# dynamically) + its license notice.
cp "$WEBVIEW2_DIR/build/native/x64/WebView2Loader.dll" "$WIN_STAGE/"
cp "$WEBVIEW2_DIR/LICENSE.txt" "$WIN_STAGE/LICENSE-webview2.txt"
stage_common "$WIN_STAGE" "$OPENVR_DIR"
verify_version_label "$WIN_STAGE/$BASE.exe"

WIN_ZIP="$BASE-win64-$VERSION.zip"
rm -f "$OUT_DIR/$WIN_ZIP"
(cd dist-win64 && zip -qr "$OUT_DIR/$WIN_ZIP" "$BASE-$VERSION")
echo "Built: $OUT_DIR/$WIN_ZIP"
write_checksum "$WIN_ZIP"

# --- Stage runnable Linux ARM64 tar.gz ---
ARM_STAGE="dist-linux-arm64/$BASE-$VERSION"
rm -rf dist-linux-arm64
mkdir -p "$ARM_STAGE"
cp "build-aarch64/$BASE" "$ARM_STAGE/"
chmod +x "$ARM_STAGE/$BASE"
"$AARCH64_STRIP" "$ARM_STAGE/$BASE"
# Ship the real SDK library, not the link-time stub that
# CMake also leaves in build-aarch64 under the same name.
cp "$OPENVR_SDK/lib/linuxarm64/libopenvr_api.so" "$ARM_STAGE/"
stage_common "$ARM_STAGE" "$OPENVR_SDK"
verify_version_label "$ARM_STAGE/$BASE"

ARM_TAR="$BASE-linux-arm64-$VERSION.tar.gz"
rm -f "$OUT_DIR/$ARM_TAR"
(cd dist-linux-arm64 && tar -czf "$OUT_DIR/$ARM_TAR" "$BASE-$VERSION")
echo "Built: $OUT_DIR/$ARM_TAR"
write_checksum "$ARM_TAR"

# --- Source zip (parent dir, next to the project folder;
# $OUT_DIR when explicitly overridden, so test runs do not
# touch the usual location) ---
if [ "$OUT_DIR_SET" -eq 1 ]; then
  SRC_ZIP="$OUT_DIR/$BASE-$VERSION.zip"
else
  SRC_ZIP="$PROJECT_ROOT/../$BASE-$VERSION.zip"
fi
rm -f "$SRC_ZIP"
zip -qr "$SRC_ZIP" . \
  -x "build/*" "build-win64/*" "build-aarch64/*" \
     "dist-win64/*" "dist-linux-arm64/*" \
     "*.zip" "*.zip.sha256" "*.tar.gz" "*.tar.gz.sha256" \
     "*.cfg" "preview_*.png"
# Re-root entries under steamvr-voice-interface-for-muse-<version>/
python3 - "$SRC_ZIP" "$VERSION" <<'PY'
import sys, zipfile, os, tempfile, shutil
path, version = sys.argv[1], sys.argv[2]
root = f"steamvr-voice-interface-for-muse-{version}/"
fd, tmp = tempfile.mkstemp(suffix=".zip"); os.close(fd)
with zipfile.ZipFile(path) as zin, zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED) as zout:
    for item in zin.infolist():
        name = item.filename
        if name.startswith("./"):
            name = name[2:]
        if not name or name == "steamvr-voice-interface-for-muse.cfg":
            continue
        zout.writestr(root + name, zin.read(item.filename))
shutil.move(tmp, path)
PY
echo "Built: $SRC_ZIP"
ls -lh "$OUT_DIR/$WIN_ZIP" "$OUT_DIR/$ARM_TAR" "$SRC_ZIP"
sha256sum "$OUT_DIR/$WIN_ZIP" "$OUT_DIR/$ARM_TAR" "$SRC_ZIP"
