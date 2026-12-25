#!/usr/bin/env bash
# Package a release: build Windows x64 (MinGW cross-compile), run the
# headless tests, and produce versioned zips.
#
# Version label comes from the VERSION file at the project root
# (beta stage since b1: "b" + number; alpha was "a" + number).
# To release the next beta, bump VERSION (b1 -> b2), then run again.
#
# Outputs (in the project root / parent dir):
#   steamvr-voice-interface-for-muse-win64-<version>.zip
#       runnable Windows build (attach to the GitHub release,
#       together with its .sha256 file)
#   ../steamvr-voice-interface-for-muse-<version>.zip
#       source tree
#
# a20 removed the historical codename from every name and ended
# the legacy-name zip: a19 and earlier cannot update to a20+
# in-app and need one manual download. See docs/github-update.md
# and include/muse_voice/naming.hpp. The zip name and the folder
# inside the zip carry the version, so several versions can sit
# side by side without overwriting each other.
set -euo pipefail
cd "$(dirname "$0")/.."

BASE="steamvr-voice-interface-for-muse"

VERSION="$(tr -d '[:space:]' < VERSION)"
if ! [[ "$VERSION" =~ ^[ab][0-9]+$ ]]; then
  echo "VERSION must look like a<number> or b<number> (got '$VERSION')" >&2
  exit 1
fi
echo "Packaging SteamVR Voice Interface for Muse $VERSION"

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

OPENVR_DIR="${MUSE_VOICE_OPENVR_DIR:-$HOME/workspace/.cache/openvr-master}"
if [ ! -d "$OPENVR_DIR/headers" ]; then
  echo "OpenVR SDK not found at $OPENVR_DIR (set MUSE_VOICE_OPENVR_DIR)" >&2
  exit 1
fi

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

# --- Headless tests (native build) ---
cmake -S . -B build -DMUSE_VOICE_WITH_OPENVR=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
./build/steamvr_voice_interface_for_muse_tests
./build/$BASE --version

# --- Stage runnable zip ---
STAGE="dist-win64/$BASE-$VERSION"
rm -rf dist-win64
mkdir -p "$STAGE"
cp "build-win64/$BASE.exe" "$STAGE/"
cp build-win64/openvr_api.dll "$STAGE/"
# a14 embedded adapter: loader DLL next to the exe (loaded
# dynamically) + its license notice.
cp "$WEBVIEW2_DIR/build/native/x64/WebView2Loader.dll" "$STAGE/"
cp "$WEBVIEW2_DIR/LICENSE.txt" "$STAGE/LICENSE-webview2.txt"
mkdir -p "$STAGE/docs"
cp docs/embedded-browser.md docs/github-update.md docs/development.md "$STAGE/docs/"
mkdir -p "$STAGE/docs/images"
cp docs/images/*.png "$STAGE/docs/images/"
# assets/ includes the SteamVR manifests and input bindings.
cp -r assets "$STAGE/"
cp "$BASE.cfg.example" README.md README.en.md CHANGELOG.md VERSION LICENSE LICENSE-noto.txt THIRD-PARTY-NOTICES.md "$STAGE/"
# OpenVR license, if present in the SDK checkout
for lic in "$OPENVR_DIR/LICENSE" "$OPENVR_DIR/LICENSE.txt"; do
  [ -f "$lic" ] && cp "$lic" "$STAGE/LICENSE-openvr.txt" && break
done

WIN_ZIP="$BASE-win64-$VERSION.zip"
rm -f "$WIN_ZIP"
(cd dist-win64 && zip -qr "../$WIN_ZIP" "$BASE-$VERSION")
echo "Built: $WIN_ZIP"
# a15: checksum file to attach to the GitHub release next to the
# zip (the updater verifies it; see docs/github-update.md).
sha256sum "$WIN_ZIP" > "$WIN_ZIP.sha256"
cat "$WIN_ZIP.sha256"

# --- Source zip (parent dir, next to the project folder) ---
SRC_ZIP="../$BASE-$VERSION.zip"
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
ls -lh "$WIN_ZIP" "$SRC_ZIP"
sha256sum "$WIN_ZIP" "$SRC_ZIP"
