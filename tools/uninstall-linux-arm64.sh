#!/usr/bin/env bash
# Uninstall SteamVR Voice Interface for Muse (Linux ARM64).
# Removes the SteamVR dashboard registration (via the app's
# --unregister), the install folder and the desktop entry.
# Settings and login are kept unless --purge is given (or you
# answer yes at the prompt when run interactively).
# Safe to re-run: anything already gone is reported and skipped.
#
# One-command use (same style as the installer):
#   curl -fsSL https://raw.githubusercontent.com/Namekotuki/SteamVR_voice_interface_for_muse/main/tools/uninstall-linux-arm64.sh | bash
#   curl -fsSL https://raw.githubusercontent.com/Namekotuki/SteamVR_voice_interface_for_muse/main/tools/uninstall-linux-arm64.sh | bash -s -- --purge
#
# Quit the app first, and keep SteamVR running so the
# dashboard registration can actually be removed.
set -uo pipefail

DEST="$HOME/steamvr-voice-interface-for-muse"
BIN="$DEST/steamvr-voice-interface-for-muse"
DESKTOP_ENTRY="$HOME/.local/share/applications/steamvr-voice-interface-for-muse.desktop"
DATA_DIR="${XDG_DATA_HOME:-$HOME/.local/share}/steamvr-voice-interface-for-muse"

PURGE=0
for arg in "$@"; do
    case "$arg" in
        --purge) PURGE=1 ;;
        -h|--help)
            echo "Usage: uninstall-linux-arm64.sh [--purge]"
            echo "  --purge  also delete settings and login ($DATA_DIR)"
            exit 0
            ;;
        *)
            echo "Error: unknown option: $arg" >&2
            echo "Usage: uninstall-linux-arm64.sh [--purge]" >&2
            exit 2
            ;;
    esac
done

echo "SteamVR Voice Interface for Muse (Linux ARM64) uninstaller"

if [ -z "${HOME:-}" ] || [ "$HOME" = "/" ]; then
    echo "Error: HOME is not set sensibly; refusing to delete anything." >&2
    exit 1
fi
# Refuse to rm -rf anything that is not exactly where the
# installer put it.
case "$DEST" in
    "$HOME"/steamvr-voice-interface-for-muse) ;;
    *) echo "Error: unexpected install dir: $DEST" >&2; exit 1 ;;
esac
case "$DATA_DIR" in
    */steamvr-voice-interface-for-muse) ;;
    *) echo "Error: unexpected data dir: $DATA_DIR" >&2; exit 1 ;;
esac

removed_anything=0
registration_ok=1

# 1. SteamVR dashboard registration. This lives in SteamVR's
#    own settings, so deleting the folder alone does not
#    remove it; the app itself has to ask SteamVR (which must
#    be running). Best effort: warn and continue on failure,
#    except when the app is running (exit code 2) -- then
#    abort before deleting anything under the live copy.
if [ -x "$BIN" ]; then
    if "$BIN" --help 2>/dev/null | grep -q -- '--unregister'; then
        echo "Removing SteamVR dashboard registration ..."
        "$BIN" --unregister
        rc=$?
        if [ "$rc" -eq 2 ]; then
            echo "Error: the app is running. Quit it first, then run this uninstaller again." >&2
            echo "Nothing was deleted." >&2
            exit 2
        elif [ "$rc" -ne 0 ]; then
            echo "Warning: could not remove the SteamVR registration (exit $rc)." >&2
            echo "It may remain in the dashboard launch list. Start SteamVR and" >&2
            echo "re-run this uninstaller before deleting the folder by hand if" >&2
            echo "you want it gone; continuing with file removal anyway." >&2
            registration_ok=0
        fi
    else
        echo "Warning: the installed version has no --unregister (older than the" >&2
        echo "version that added it), so the SteamVR dashboard registration" >&2
        echo "cannot be removed here and may remain in the launch list." >&2
        echo "Update first (re-run the installer) if you want it removed." >&2
        registration_ok=0
    fi
elif [ -e "$DEST" ]; then
    echo "Warning: $BIN not found; skipping SteamVR registration removal." >&2
    registration_ok=0
else
    echo "Install folder not present: $DEST (already removed?)"
fi

# 2. Install folder.
if [ -e "$DEST" ]; then
    rm -rf "$DEST" || { echo "Error: could not delete $DEST" >&2; exit 1; }
    echo "Removed: $DEST"
    removed_anything=1
fi

# 3. Desktop entry.
if [ -e "$DESKTOP_ENTRY" ]; then
    rm -f "$DESKTOP_ENTRY" || { echo "Error: could not delete $DESKTOP_ENTRY" >&2; exit 1; }
    echo "Removed: $DESKTOP_ENTRY"
    removed_anything=1
    if command -v update-desktop-database >/dev/null 2>&1; then
        update-desktop-database "$(dirname "$DESKTOP_ENTRY")" >/dev/null 2>&1 || true
    fi
else
    echo "Desktop entry not present: $DESKTOP_ENTRY"
fi

# 4. Settings + login. Kept by default so a reinstall picks
#    them up again; --purge (or an interactive yes) deletes.
if [ -e "$DATA_DIR" ]; then
    if [ "$PURGE" -eq 0 ] && [ -t 0 ]; then
        printf 'Also delete settings and login in %s? [y/N] ' "$DATA_DIR"
        read -r answer || answer=""
        case "$answer" in
            y|Y|yes|YES) PURGE=1 ;;
        esac
    fi
    if [ "$PURGE" -eq 1 ]; then
        rm -rf "$DATA_DIR" || { echo "Error: could not delete $DATA_DIR" >&2; exit 1; }
        echo "Removed: $DATA_DIR (settings and login deleted)"
        removed_anything=1
    else
        echo "Kept: $DATA_DIR (settings and login; re-run with --purge to delete)"
    fi
else
    echo "Settings folder not present: $DATA_DIR"
fi

echo
if [ "$removed_anything" -eq 0 ] && [ "$registration_ok" -eq 1 ]; then
    echo "Nothing to do: already uninstalled."
    exit 0
fi
echo "Uninstall finished."
if [ "$registration_ok" -eq 0 ]; then
    echo "Note: the SteamVR dashboard registration may still remain (see warnings above)."
    exit 1
fi
echo "The dashboard launch-list entry should be gone (SteamVR may need a restart to drop it)."
