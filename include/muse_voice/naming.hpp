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

// Updater asset patterns (see updater.cpp for the matching
// rules). Each platform downloads its own package from the
// same GitHub release: the Windows zip, or the Steam Frame
// standalone (Linux ARM64) tar.gz.
inline const char* windowsAssetPattern() {
    return "steamvr-voice-interface-for-muse-win64-*.zip";
}
inline const char* standaloneAssetPattern() {
    return "steamvr-voice-interface-for-muse-linux-arm64-*.tar.gz";
}
inline const char* defaultAssetPattern() {
#ifdef _WIN32
    return windowsAssetPattern();
#else
    return standaloneAssetPattern();
#endif
}

// SteamVR identity. a20 changed this from the historical
// codename key, so bindings/auto-launch keyed by the old app_key
// do not carry over.
inline const char* steamVrAppKey() {
    return "com.namekotuki.steamvr-voice-interface-for-muse";
}

// Manifest path relative to the install dir. a47: action
// input only, so there is a single manifest (the old
// -legacy variant was removed with legacy polling).
inline const char* manifestRelPath() {
    return "assets/steamvr-voice-interface-for-muse.vrmanifest";
}

// Manifest path for an install dir (the folder holding the
// executable). Registration and --unregister must hand
// SteamVR the same path string, so both derive it here;
// callers canonicalise it when the file exists. An empty
// exeDir yields the bare relative path.
inline std::string manifestPathForExeDir(const std::string& exeDir) {
    if (exeDir.empty()) return manifestRelPath();
    char last = exeDir.back();
    if (last == '/' || last == '\\')
        return exeDir + manifestRelPath();
    return exeDir + "/" + manifestRelPath();
}

// EVRApplicationError values that mean "--unregister has
// nothing (left) to remove": 0 (None) and 104
// (UnknownApplication -- SteamVR does not know this
// manifest/app, e.g. it was never registered or a previous
// uninstall already removed it). Both are success for an
// uninstall; anything else is a real failure. Kept as raw
// ints so this header stays OpenVR-free for the headless
// tests.
inline bool unregisterErrorIsBenign(int vrApplicationError) {
    return vrApplicationError == 0 || vrApplicationError == 104;
}

struct ResolvedConfigPath {
    std::string path;  // config file to load and save
    // a35: non-empty when a legacy config (next to the exe or
    // in the CWD) was copied into the per-user data folder on
    // this start; the original file is left in place but no
    // longer used.
    std::string migratedFrom;
    // a35: non-empty when a legacy config was found but could
    // not be copied into the data folder; path then still
    // points at the legacy file so no settings are lost, and
    // migration is retried on the next start.
    std::string migrationError;
};

// Picks the config file for a normal (no --config) start.
// a35: the config lives in the per-user data folder
// (appDataBaseDir()), next to the browser / embedded
// profiles, instead of next to the exe -- the install folder
// may be read-only, is replaced wholesale by updates, and
// differs per extracted version, while settings should
// survive all of that. On the first a35+ start, a legacy
// config next to the exe (else in the CWD) is copied into
// the data folder (original kept, no longer used); if the
// copy fails the legacy file keeps being used. With no
// config anywhere, the data-folder path is returned and the
// file is created on first save. An empty appDataDir (data
// folder unavailable) falls back to the legacy locations.
// No migration from pre-a20 config names.
ResolvedConfigPath resolveConfigPath(const std::string& exeDir,
                                     const std::string& cwdDir,
                                     const std::string& appDataDir);

// Per-user data folder holding the config file and the
// dedicated browser / embedded profiles:
//   Windows: %LOCALAPPDATA%\SteamVRVoiceInterfaceForMuse
//   Linux:   $XDG_DATA_HOME/steamvr-voice-interface-for-muse or
//            ~/.local/share/steamvr-voice-interface-for-muse
// Local (not Roaming / LocalLow): the profiles are large,
// machine-bound data (login state, caches), and the config
// holds machine-specific values (panel offset/size, hand,
// browser kind), so neither should roam to another PC;
// LocalLow is for low-integrity processes, which this app
// is not. Returns "" when the folder cannot be determined.
// The returned path is UTF-8 (on Windows it is read through
// the wide API, so non-ASCII user names survive).
std::string appDataBaseDir();

}  // namespace muse_voice
