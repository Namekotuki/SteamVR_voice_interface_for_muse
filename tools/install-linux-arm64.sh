#!/usr/bin/env bash
# Install / update SteamVR Voice Interface for Muse (Linux ARM64).
# Downloads the latest release tarball from GitHub, verifies its
# SHA-256, and installs into ~/steamvr-voice-interface-for-muse.
# Safe to re-run: it replaces the program files and keeps the
# config file and browser profile.
set -euo pipefail

REPO="Namekotuki/SteamVR_voice_interface_for_muse"
DEST="$HOME/steamvr-voice-interface-for-muse"
ASSET_PREFIX="steamvr-voice-interface-for-muse-linux-arm64-"

echo "SteamVR Voice Interface for Muse (Linux ARM64) installer"
echo "Install directory: $DEST"

for cmd in curl tar sha256sum; do
    if ! command -v "$cmd" >/dev/null 2>&1; then
        echo "Error: '$cmd' is not available on this system." >&2
        exit 1
    fi
done

API="https://api.github.com/repos/$REPO/releases/latest"
echo "Checking the latest release..."
RELEASE_JSON="$(curl -fsSL "$API")" || {
    echo "Error: could not reach GitHub. Check the network connection." >&2
    exit 1
}

# Extract the tarball asset URL and its .sha256 companion.
TARBALL_URL="$(printf '%s' "$RELEASE_JSON" | grep -oE '"browser_download_url": *"[^"]*'"$ASSET_PREFIX"'[^"]*\.tar\.gz"' | head -n 1 | sed -E 's/.*"(https:[^"]*)"/\1/')"
SHA_URL="$(printf '%s' "$RELEASE_JSON" | grep -oE '"browser_download_url": *"[^"]*'"$ASSET_PREFIX"'[^"]*\.tar\.gz\.sha256"' | head -n 1 | sed -E 's/.*"(https:[^"]*)"/\1/')"

if [ -z "$TARBALL_URL" ]; then
    echo "Error: no Linux ARM64 tarball found in the latest release." >&2
    exit 1
fi

TARBALL_NAME="$(basename "$TARBALL_URL")"
TMPDIR_WORK="$(mktemp -d)"
trap 'rm -rf "$TMPDIR_WORK"' EXIT

echo "Downloading $TARBALL_NAME ..."
curl -fSL --progress-bar -o "$TMPDIR_WORK/$TARBALL_NAME" "$TARBALL_URL"

if [ -n "$SHA_URL" ]; then
    echo "Verifying SHA-256 ..."
    curl -fsSL -o "$TMPDIR_WORK/$TARBALL_NAME.sha256" "$SHA_URL"
    (cd "$TMPDIR_WORK" && sha256sum -c "$TARBALL_NAME.sha256")
else
    echo "Warning: no checksum file in the release; skipping verification."
fi

echo "Extracting ..."
mkdir -p "$TMPDIR_WORK/extract"
tar -xzf "$TMPDIR_WORK/$TARBALL_NAME" -C "$TMPDIR_WORK/extract"

# The tarball wraps everything in a single top folder.
SRC_DIR="$(find "$TMPDIR_WORK/extract" -mindepth 1 -maxdepth 1 -type d | head -n 1)"
if [ -z "$SRC_DIR" ] || [ ! -x "$SRC_DIR/steamvr-voice-interface-for-muse" ]; then
    # Fall back to a flat layout.
    SRC_DIR="$TMPDIR_WORK/extract"
fi
if [ ! -e "$SRC_DIR/steamvr-voice-interface-for-muse" ]; then
    echo "Error: the tarball does not contain the program." >&2
    exit 1
fi

mkdir -p "$DEST"
# Keep an existing config; everything else is replaced.
if [ -f "$DEST/steamvr-voice-interface-for-muse.cfg" ]; then
    cp "$DEST/steamvr-voice-interface-for-muse.cfg" "$TMPDIR_WORK/keep.cfg"
fi
cp -a "$SRC_DIR"/. "$DEST"/
if [ -f "$TMPDIR_WORK/keep.cfg" ]; then
    cp "$TMPDIR_WORK/keep.cfg" "$DEST/steamvr-voice-interface-for-muse.cfg"
fi
chmod +x "$DEST/steamvr-voice-interface-for-muse"

# Register a desktop entry so the program shows up in the
# desktop app launcher (SteamOS desktop mode / KDE).
APPS_DIR="$HOME/.local/share/applications"
mkdir -p "$APPS_DIR"
cat > "$APPS_DIR/steamvr-voice-interface-for-muse.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=SteamVR Voice Interface for Muse
Comment=Talk to your Muse from inside SteamVR
Exec=$DEST/steamvr-voice-interface-for-muse
Path=$DEST
Icon=$DEST/assets/app-icon.png
Terminal=false
Categories=Utility;
EOF
chmod +x "$APPS_DIR/steamvr-voice-interface-for-muse.desktop"
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database "$APPS_DIR" >/dev/null 2>&1 || true
fi
echo "Desktop entry registered: $APPS_DIR/steamvr-voice-interface-for-muse.desktop"

echo
echo "Installed to: $DEST"
echo "To run it:"
echo "  $DEST/steamvr-voice-interface-for-muse"
echo "Start SteamVR first, then run the program."
echo "Re-run this installer any time to update."
