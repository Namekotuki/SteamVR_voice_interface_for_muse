#pragma once
#include <string>

namespace muse_voice {

// a20: every file/folder name and internal identifier follows the
// project name, "SteamVR Voice Interface for Muse". Earlier
// alphas used a historical codename in some names; a20 removed
// it everywhere, including the SteamVR app_key, action paths and
// overlay keys. That resets saved controller bindings and the
// SteamVR auto-launch flag once (re-bind / re-enable after
// upgrading), and settings/profiles from a19 and earlier are
// not migrated -- a20 starts with fresh defaults and asks for a
// new sign-in. See CHANGELOG.md (a20).

inline const char* appBaseName() {
    return "steamvr-voice-interface-for-muse";
}

inline const char* exeFileName() {
#ifdef _WIN32
    return "steamvr-voice-interface-for-muse.exe";
#else
    return "steamvr-voice-interface-for-muse";
#endif
}

inline const char* configFileName() {
    return "steamvr-voice-interface-for-muse.cfg";
}

// Updater asset pattern (see updater.cpp for the matching rules).
inline const char* defaultAssetPattern() {
    return "steamvr-voice-interface-for-muse-win64-*.zip";
}

// SteamVR identity. a20 changed this from the historical
// codename key, so bindings/auto-launch keyed by the old app_key
// do not carry over.
inline const char* steamVrAppKey() {
    return "com.namekotuki.steamvr-voice-interface-for-muse";
}

// Manifest path relative to the install dir. The -legacy variant
// is for the legacy (pre-SteamVR-Input) polling mode and carries
// no action manifest.
inline const char* manifestRelPath(bool legacyInputMode) {
    return legacyInputMode
               ? "assets/steamvr-voice-interface-for-muse-legacy.vrmanifest"
               : "assets/steamvr-voice-interface-for-muse.vrmanifest";
}

struct ResolvedConfigPath {
    std::string path;  // config file to load and save
};

// Picks the config file for a normal (no --config) start:
// the project-name file next to the exe, else in the CWD, else
// the exe-adjacent path (created on first save). No migration
// from pre-a20 config names.
ResolvedConfigPath resolveConfigPath(const std::string& exeDir,
                                     const std::string& cwdDir);

// Per-user data folder holding the dedicated browser / embedded
// profiles:
//   Windows: %LOCALAPPDATA%\SteamVRVoiceInterfaceForMuse
//   Linux:   $XDG_DATA_HOME/steamvr-voice-interface-for-muse or
//            ~/.local/share/steamvr-voice-interface-for-muse
std::string appDataBaseDir();

}  // namespace muse_voice
