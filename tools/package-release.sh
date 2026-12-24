#!/usr/bin/env bash
# Package a release: build Windows x64 (MinGW cross-compile), run the
# headless tests, and produce versioned zips.
#
# Version label comes from the VERSION file at the project root
# (alpha stage: "a" + number, e.g. a1). To release the next alpha,
# bump VERSION (a1 -> a2), then run this script again.
#
# Outputs (in the project root / parent dir):
#   kleia-vr-overlay-win64-<version>.zip   runnable Windows build
#   ../kleia-vr-overlay-<version>.zip      source tree
#
# The exe name stays kleia-vr-overlay.exe on purpose: the SteamVR
# manifest (assets/kleia.vrmanifest) points at that fixed name, and a
# stable name keeps shortcuts working across versions. The zip name
# and the folder inside the zip carry the version instead, so several
# versions can sit side by side without overwriting each other.
set -euo pipefail
cd "$(dirname "$0")/.."

VERSION="$(tr -d '[:space:]' < VERSION)"
if ! [[ "$VERSION" =~ ^a[0-9]+$ ]]; then
  echo "VERSION must look like a<number> (got '$VERSION')" >&2
  exit 1
fi
echo "Packaging SteamVR Voice Interface for Muse $VERSION"

OPENVR_DIR="${KLEIA_OPENVR_DIR:-$HOME/workspace/.cache/openvr-master}"
if [ ! -d "$OPENVR_DIR/headers" ]; then
  echo "OpenVR SDK not found at $OPENVR_DIR (set KLEIA_OPENVR_DIR)" >&2
  exit 1
fi

# --- Embedded browser SDK (a14 WebView2) ---
WEBVIEW2_DIR="$(tools/fetch-webview2.sh | tail -n 1)"
echo "WebView2 SDK: $WEBVIEW2_DIR"

# --- Windows x64 build (cross-compile) ---
cmake -S . -B build-win64 \
  -DCMAKE_TOOLCHAIN_FILE=tools/toolchain-mingw64.cmake \
  -DKLEIA_OPENVR_DIR="$OPENVR_DIR" \
  -DKLEIA_WITH_WEBVIEW2=ON \
  -DKLEIA_WEBVIEW2_DIR="$WEBVIEW2_DIR" \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build-win64 -j"$(nproc)"

# --- Headless tests (native build) ---
cmake -S . -B build -DKLEIA_WITH_OPENVR=OFF -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
./build/kleia_tests
./build/kleia-vr-overlay --version

# --- Stage runnable zip ---
STAGE="dist-win64/kleia-vr-overlay-$VERSION"
rm -rf dist-win64
mkdir -p "$STAGE"
cp build-win64/kleia-vr-overlay.exe "$STAGE/"
cp build-win64/openvr_api.dll "$STAGE/"
# a14 embedded adapter: loader DLL next to the exe (loaded
# dynamically) + its license notice.
cp "$WEBVIEW2_DIR/build/native/x64/WebView2Loader.dll" "$STAGE/"
cp "$WEBVIEW2_DIR/LICENSE.txt" "$STAGE/LICENSE-webview2.txt"
mkdir -p "$STAGE/docs"
cp docs/embedded-browser.md docs/github-update.md "$STAGE/docs/"
cp -r assets "$STAGE/"
cp kleia.cfg.example README.md VERSION "$STAGE/"
# OpenVR license, if present in the SDK checkout
for lic in "$OPENVR_DIR/LICENSE" "$OPENVR_DIR/LICENSE.txt"; do
  [ -f "$lic" ] && cp "$lic" "$STAGE/LICENSE-openvr.txt" && break
done

WIN_ZIP="kleia-vr-overlay-win64-$VERSION.zip"
rm -f "$WIN_ZIP"
(cd dist-win64 && zip -qr "../$WIN_ZIP" "kleia-vr-overlay-$VERSION")
echo "Built: $WIN_ZIP"
# a15: checksum file to attach to the GitHub release next to the
# zip (the updater verifies it; see docs/github-update.md).
sha256sum "$WIN_ZIP" > "$WIN_ZIP.sha256"
cat "$WIN_ZIP.sha256"

# --- Source zip (parent dir, next to the project folder) ---
SRC_ZIP="../kleia-vr-overlay-$VERSION.zip"
rm -f "$SRC_ZIP"
zip -qr "$SRC_ZIP" . \
  -x "build/*" "build-win64/*" "dist-win64/*" \
     "kleia-vr-overlay-win64*.zip" "*.cfg" \
  --exclude "kleia.cfg"
# Re-root entries under kleia-vr-overlay-<version>/ for clarity
python3 - "$SRC_ZIP" "$VERSION" <<'PY'
import sys, zipfile, os, tempfile, shutil
path, version = sys.argv[1], sys.argv[2]
root = f"kleia-vr-overlay-{version}/"
fd, tmp = tempfile.mkstemp(suffix=".zip"); os.close(fd)
with zipfile.ZipFile(path) as zin, zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED) as zout:
    for item in zin.infolist():
        name = item.filename
        if name.startswith("./"):
            name = name[2:]
        if not name or name == "kleia.cfg":
            continue
        zout.writestr(root + name, zin.read(item.filename))
shutil.move(tmp, path)
PY
echo "Built: $SRC_ZIP"
ls -lh "$WIN_ZIP" "$SRC_ZIP"
sha256sum "$WIN_ZIP" "$SRC_ZIP"
