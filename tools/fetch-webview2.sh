#!/usr/bin/env bash
# Fetch the pinned Microsoft WebView2 SDK (NuGet) for the a14
# embedded adapter. Only the native header, the x64 loader DLL
# and the license are used. The SDK is BSD-style licensed;
# redistribution of the loader requires the copyright notice,
# which package-release.sh ships as LICENSE-webview2.txt.
#
# Prints the extracted SDK root on stdout (last line).
set -euo pipefail

VERSION="${MUSE_VOICE_WEBVIEW2_VERSION:-1.0.4402.50}"
CACHE="${MUSE_VOICE_WEBVIEW2_CACHE:-$HOME/workspace/.cache/webview2-sdk-$VERSION}"

if [ ! -f "$CACHE/build/native/include/WebView2.h" ]; then
  mkdir -p "$CACHE"
  TMP="$(mktemp -d)"
  trap 'rm -rf "$TMP"' EXIT
  URL="https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/$VERSION/microsoft.web.webview2.$VERSION.nupkg"
  echo "Downloading WebView2 SDK $VERSION" >&2
  curl -fsSL --max-time 300 -o "$TMP/wv2.nupkg" "$URL"
  python3 - "$TMP/wv2.nupkg" "$CACHE" <<'PY'
import sys, zipfile
src, dst = sys.argv[1], sys.argv[2]
keep = ("build/native/include/", "build/native/x64/WebView2Loader.dll",
        "LICENSE.txt", "NOTICE.txt")
with zipfile.ZipFile(src) as z:
    for name in z.namelist():
        if name.startswith(keep):
            z.extract(name, dst)
PY
fi

test -f "$CACHE/build/native/include/WebView2.h"
test -f "$CACHE/build/native/x64/WebView2Loader.dll"
echo "$CACHE"
