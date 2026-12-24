#pragma once
#include <string>

namespace kleia {

// a18 file naming: user-visible files follow the project name,
// "SteamVR Voice Interface for Muse". Up to a17 the distributed
// files kept the historical "kleia-vr-overlay" spelling; a18
// renames them and migrates / falls back to the legacy names so
// existing installs keep working:
//
//   exe        steamvr-voice-interface-for-muse.exe
//              (legacy kleia-vr-overlay.exe forwards to it, see
//              shouldForwardLegacyExe; the a18 legacy-name release
//              zip ships a copy under the old name for exactly
//              that, so old shortcuts and SteamVR auto-launch
//              keep working)
//   config     steamvr-voice-interface-for-muse.cfg
//              (a lone legacy kleia.cfg is copied to the new name
//              on first start; the legacy file is left in place)
//   zip        steamvr-voice-interface-for-muse-win64-aNN.zip
//              (plus a legacy-name zip for updaters from a17 and
//              earlier, whose asset pattern only matches the old
//              name; see docs/github-update.md)
//   manifest   assets/steamvr-voice-interface-for-muse.vrmanifest
//              (+ -legacy variant; the old assets/kleia*.vrmanifest
//              files ship as aliases with the new binary_path, so
//              a SteamVR registration pointing at them auto-
//              launches the renamed exe)
//   profiles   %LOCALAPPDATA%\SteamVRVoiceInterfaceForMuse\...
//              (Linux: ~/.local/share/steamvr-voice-interface-
//              for-muse/...). The legacy profile folder is moved
//              to the new name on first use; if the move fails
//              (browser still holding the profile) the legacy
//              folder is used for that run and retried next time,
//              so the sign-in is never thrown away.
//
// Deliberately NOT renamed (changing them would reset user state
// for no visible gain):
//   - SteamVR app_key "com.kleia.vr-overlay": SteamVR keys saved
//     controller bindings and the auto-launch flag by app_key.
//   - Action paths /actions/kleia{,_panel}/... and overlay keys:
//     saved bindings reference them.
//   - Internal source layout (include/kleia/, namespace kleia,
//     [kleia] log tags, KLEIA_* build options): not user-visible,
//     and the snapshot push used for this repo cannot delete the
//     old paths on GitHub, so a rename would leave duplicates.

inline const char* appBaseName() {
    return "steamvr-voice-interface-for-muse";
}
inline const char* legacyBaseName() { return "kleia-vr-overlay"; }

inline const char* exeFileName() {
#ifdef _WIN32
    return "steamvr-voice-interface-for-muse.exe";
#else
    return "steamvr-voice-interface-for-muse";
#endif
}
inline const char* legacyExeFileName() {
#ifdef _WIN32
    return "kleia-vr-overlay.exe";
#else
    return "kleia-vr-overlay";
#endif
}

inline const char* configFileName() {
    return "steamvr-voice-interface-for-muse.cfg";
}
inline const char* legacyConfigFileName() { return "kleia.cfg"; }

// Updater asset patterns (see updater.cpp for the matching rules:
// a18+ prefers the new name and still accepts the legacy one).
inline const char* defaultAssetPattern() {
    return "steamvr-voice-interface-for-muse-win64-*.zip";
}
inline const char* legacyAssetPattern() {
    return "kleia-vr-overlay-win64-*.zip";
}

// SteamVR identity, kept across the rename on purpose (see above).
inline const char* steamVrAppKey() { return "com.kleia.vr-overlay"; }

// Manifest paths relative to the install dir. The legacy aliases
// ship with the new binary_path so an old SteamVR registration
// (auto-launch) starts the renamed exe.
inline const char* manifestRelPath(bool legacyInputMode) {
    return legacyInputMode
               ? "assets/steamvr-voice-interface-for-muse-legacy.vrmanifest"
               : "assets/steamvr-voice-interface-for-muse.vrmanifest";
}
inline const char* legacyManifestRelPath(bool legacyInputMode) {
    return legacyInputMode ? "assets/kleia-legacy.vrmanifest"
                           : "assets/kleia.vrmanifest";
}

// True when this process was started under the legacy exe name
// and the renamed exe sits next to it: main() then forwards to
// the renamed exe (same arguments, waits, propagates the exit
// code) so old shortcuts / auto-launch registrations keep
// working and always run the current build. `exeFileNameOnly`
// is the file-name part of the running executable.
bool shouldForwardLegacyExe(const std::string& exeFileNameOnly,
                            bool renamedSiblingExists);

struct ResolvedConfigPath {
    std::string path;          // config file to load and save
    std::string migratedFrom;  // legacy file copied from, if any
};

// Picks the config file for a normal (no --config) start.
// Search order: new name next to the exe, legacy name next to
// the exe, new name in the CWD, legacy name in the CWD. A legacy
// hit is copied to the new name in the same folder (the legacy
// file stays as a fallback / for downgrades) and the new path
// is returned; if the copy fails the legacy path itself is
// used. With no config anywhere, the new name next to the exe
// is returned (created on first save).
ResolvedConfigPath resolveConfigPath(const std::string& exeDir,
                                     const std::string& cwdDir);

// Per-user data folder holding the dedicated browser / embedded
// profiles, migrating the legacy folder on first use:
//   Windows: %LOCALAPPDATA%\SteamVRVoiceInterfaceForMuse
//            (legacy: %LOCALAPPDATA%\KleiaVROverlay)
//   Linux:   $XDG_DATA_HOME/steamvr-voice-interface-for-muse or
//            ~/.local/share/steamvr-voice-interface-for-muse
//            (legacy: .../kleia-vr-overlay)
// If the new folder already has content it wins; an empty new
// folder does not block migration. If the move fails (profile
// locked by a still-running browser) the legacy folder is
// returned for this run so the sign-in survives.
std::string appDataBaseDir();

// Migration core of appDataBaseDir with explicit folders (tests).
std::string migrateAppDataBaseDir(const std::string& newDir,
                                  const std::string& legacyDir);

}  // namespace kleia
