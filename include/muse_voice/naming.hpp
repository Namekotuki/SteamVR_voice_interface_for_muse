#pragma once
#include <filesystem>
#include <string>
#include <vector>

namespace muse_voice {

// All path strings in the app are UTF-8. On Windows,
// std::filesystem::path(std::string) interprets narrow strings
// in the ANSI code page and path.string() converts back the
// same way, which mangles non-ASCII install paths (Japanese
// folder names produced a mojibake manifest path and
// AddApplicationManifest failed with 107). Always convert
// through these helpers.
inline std::filesystem::path fsPathUtf8(const std::string& utf8) {
    return std::filesystem::u8path(utf8);
}
inline std::string pathStringUtf8(const std::filesystem::path& p) {
    return p.u8string();
}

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

// Linux runtime manifest (b19): the shipped
// assets/*.vrmanifest carries a relative
// "binary_path_linux": "../steamvr-voice-interface-for-muse".
// SteamVR for Linux treats that as an invalid binary path and
// skips the application entirely -- AddApplicationManifest
// still returns success, but the app stays unknown
// (installed=0, IdentifyApplication=104), never appears in
// the dashboard launch list, and SetApplicationAutoLaunch
// cannot take. Working Linux overlays register a generated
// manifest whose paths are absolute instead. So on Linux the
// app writes this manifest into the per-user data folder
// (next to the config file) at startup, pointing at the
// current install, and registers that; it is rewritten
// whenever the install location changes. Windows keeps
// registering the shipped manifest unchanged.
inline const char* runtimeManifestFileName() {
    return "steamvr-voice-interface-for-muse.vrmanifest";
}

// Runtime manifest path inside the per-user data folder.
// Registration, the auto-launch toggle's re-registration and
// --unregister must hand SteamVR the same path string, so all
// derive it here. An empty appDataDir yields "".
inline std::string runtimeManifestPathForAppDataDir(
    const std::string& appDataDir) {
    if (appDataDir.empty()) return "";
    char last = appDataDir.back();
    if (last == '/' || last == '\\')
        return appDataDir + runtimeManifestFileName();
    return appDataDir + "/" + runtimeManifestFileName();
}

// Absolute paths baked into the generated Linux manifest.
// binaryPath is the canonical executable path,
// workingDirectory the install dir, and the action/image
// paths point into the install's assets/. imagePathCapsule
// may be empty (the field is then omitted); every other path
// must be absolute or generation fails.
struct LinuxRuntimeManifestPaths {
    // Folder the generated .vrmanifest lives in; the
    // action/image paths are emitted relative to it (the
    // vrmanifest schema resolves those fields relative to
    // the manifest file, and SteamVR for Linux silently
    // skips an application whose manifest it cannot
    // resolve -- absolute values there, and a missing
    // top-level "source", left the app unknown on the
    // Steam Frame even though AddApplicationManifest
    // returned success).
    std::string manifestDirectory;
    std::string binaryPath;
    std::string workingDirectory;
    std::string actionManifestPath;
    std::string imagePath;
    std::string imagePathCapsule;
};

// Builds the runtime vrmanifest JSON: same app_key, strings,
// is_dashboard_overlay and launch_type as the shipped
// manifest, plus the top-level "source": "builtin" that
// working Linux overlays (WlxOverlay-S) emit. Only
// binary_path_linux / working_directory are absolute;
// action_manifest_path / image_path are relative to
// manifestDirectory, as the schema expects. Returns ""
// when any required path is
// empty or not absolute (does not start with '/').
std::string buildLinuxRuntimeManifest(
    const LinuxRuntimeManifestPaths& paths);

// Manifest variants tried in order on Linux (b19 round 3):
// SteamVR on the Steam Frame still skipped the full manifest
// (installed=0, identify=104) even with "source": "builtin"
// and relative action/image paths, so registration now walks
// down to the minimal shape working Linux overlays emit
// (WlxOverlay-S: source, app_key, launch_type,
// binary_path_linux absolute, is_dashboard_overlay, en_us
// name/description -- nothing else), stopping at the first
// variant SteamVR actually knows. Each step drops fields
// that could make SteamVR's manifest loader skip the app:
//   0 full (action + working dir + images + ja strings)
//   1 full minus image_path_capsule and working_directory
//   2 minimal plus action_manifest_path (binding UI)
//   3 minimal (WlxOverlay-S shape exactly)
inline int linuxRuntimeManifestVariantCount() { return 4; }
inline const char* linuxRuntimeManifestVariantName(int variant) {
    switch (variant) {
        case 0: return "full";
        case 1: return "no-capsule-no-workdir";
        case 2: return "minimal+action";
        case 3: return "minimal";
        default: return "unknown";
    }
}
std::string buildLinuxRuntimeManifestVariant(
    const LinuxRuntimeManifestPaths& paths, int variant);

// Writes the runtime manifest into appDataDir (creating the
// folder), but only when its content differs from what is
// already there -- i.e. first run, or the install moved.
// On success returns true, sets outPath to the manifest
// path and changed to whether the file was (re)written; a
// changed manifest means SteamVR's stored registration may
// still point at the old install, so the caller drops and
// re-adds the registration. On failure returns false and
// sets error.
bool writeLinuxRuntimeManifest(const std::string& appDataDir,
                               const LinuxRuntimeManifestPaths& paths,
                               std::string& outPath, bool& changed,
                               std::string& error);
bool writeLinuxRuntimeManifestVariant(
    const std::string& appDataDir,
    const LinuxRuntimeManifestPaths& paths, int variant,
    std::string& outPath, bool& changed, std::string& error);


// OpenVR runtime discovery on Linux (b19 auto-launch):
// VR_Init error 110 ("Installation path could not be
// located") means libopenvr_api could not find the runtime
// through $XDG_CONFIG_HOME/openvr/openvrpaths.vrpath
// (default ~/.config/openvr/openvrpaths.vrpath). A copy
// SteamVR auto-launches can inherit a different
// XDG_CONFIG_HOME / HOME than a manual desktop launch, so
// it waits forever while manual launches work. Pure
// helpers below; main.cpp owns env/filesystem/processes.
std::string openVrConfigDir(const std::string& home,
                            const std::string& xdgConfigHome);
std::string openVrPathsFilePath(const std::string& home,
                                const std::string& xdgConfigHome);
// Runtime root from a vrserver executable path:
// <runtime>/bin/<platform>/vrserver -> <runtime>.
// Returns "" when the shape does not match.
std::string steamVrRuntimeFromVrserverExe(
    const std::string& vrserverExePath);
// Ordered runtime candidates: vrserver-derived first (the
// SteamVR that is actually running), then the Steam Frame
// system runtime, then per-user Steam installs.
std::vector<std::string> steamVrRuntimeCandidates(
    const std::string& home,
    const std::string& vrserverExePath);
// openvrpaths.vrpath content pointing at runtimePath.
// configPath/logPath may be empty (derived as
// <home>/.local/share/Steam/{config,logs} by the caller is
// NOT assumed here; empty arrays are emitted instead).
std::string buildOpenVrPathsJson(const std::string& runtimePath,
                                 const std::string& configPath,
                                 const std::string& logPath);
// True when openvrpaths.vrpath content lists runtimePath in
// its "runtime" array. q-round logs: an existing file was
// kept merely for containing the word "runtime", so a stale
// runtime entry (pre-Frame Steam install) was never repaired
// and never even logged.
bool openVrPathsContainsRuntime(const std::string& content,
                                const std::string& runtimePath);

// Instance state file: the lock holder records pid/state so
// a later launch can tell a connected copy from a
// half-started one still waiting for VR_Init. A waiting
// copy older than the takeover threshold may be terminated
// by the new launch (its environment may be the broken
// auto-launch one; the new launch's may work), and a copy
// stuck on error 110 exits by itself after the give-up
// threshold so the dashboard tile / manual launch recover.
inline const char* instanceStateFileName() {
    return "steamvr-voice-interface-for-muse.instance";
}
inline long long waitingTakeoverSeconds() { return 45; }
inline long long vrInit110GiveUpSeconds() { return 120; }
struct InstanceState {
    long long pid = 0;
    std::string state;  // "waiting" | "connected"
    long long sinceEpoch = 0;
    std::string exePath;
};
std::string formatInstanceState(const InstanceState& st);
bool parseInstanceState(const std::string& text,
                        InstanceState& out);
bool shouldTakeOverWaitingInstance(const InstanceState& st,
                                   long long nowEpoch);

// VR_Init gating (Windows critical-error loop report):
// VR_Init itself launches SteamVR when vrserver is not
// running, and that auto-start is wanted -- launching
// the app should bring SteamVR up. What trapped the
// user was retrying VR_Init every 500 ms while SteamVR
// crash-looped (critical error -> user picks exit ->
// our next retry relaunches SteamVR -> critical error
// ...), with no tray icon to quit from. So: a bounded
// number of SteamVR-launching init attempts (with a
// long interval between them), then the app only inits
// while vrserver is already running and otherwise
// waits in the tray. While vrserver is up but VR_Init
// still fails (HMD not connected yet), retries back
// off. If vrserver keeps appearing and dying, init
// attempts pause for a cooldown so a crash-looping
// SteamVR is left alone.
// Pure decision logic; main.cpp owns processes/clock/UI.
enum class VrWaitState {
    WaitingSteamVr,  // vrserver not running; never init
    WaitingReady,    // vrserver up, init failing (HMD...)
    PausedCrashLoop, // vrserver flapping; cooldown
    Connected,
};
// Waiting-window status text (Windows): while VR_Init
// has not succeeded the desktop window shows only this
// status (plus a quit button) instead of the settings
// UI, which is not operable until SteamVR connects.
inline const char* vrWaitStatusText(VrWaitState state,
                                    bool japanese) {
    switch (state) {
        case VrWaitState::WaitingSteamVr:
            return japanese ? "SteamVRの起動を待機中"
                            : "Waiting for SteamVR to start";
        case VrWaitState::WaitingReady:
            return japanese
                       ? "ヘッドセットの接続を待機中"
                       : "Waiting for the headset to connect";
        case VrWaitState::PausedCrashLoop:
            return japanese
                       ? "SteamVRのエラーが続いたため待機中"
                       : "Paused after repeated SteamVR errors";
        case VrWaitState::Connected:
            return japanese ? "SteamVRに接続しました"
                            : "Connected to SteamVR";
    }
    return "";
}

struct VrInitGate {
    // Poll cadence while waiting for vrserver to appear.
    static constexpr long long kPollSeconds = 1;
    // vrserver deaths inside the window that count as a
    // crash loop, and the init pause that follows.
    static constexpr int kCrashLoopDeaths = 3;
    static constexpr long long kCrashLoopWindowSeconds = 180;
    static constexpr long long kCrashLoopPauseSeconds = 60;
    // SteamVR-launching init attempts (vrserver absent)
    // per process, and the minimum interval between
    // them: the first brings SteamVR up on direct app
    // launch; a second covers a slow/failed first start
    // long after; beyond that the user starts SteamVR
    // (or restarts the app) -- we never feed a loop.
    static constexpr int kMaxSteamVrLaunches = 2;
    static constexpr long long kSteamVrLaunchIntervalSeconds =
        90;

    VrWaitState state = VrWaitState::WaitingSteamVr;
    bool vrserverWasRunning = false;
    long long pauseUntilEpoch = 0;
    int consecutiveInitFailures = 0;
    std::vector<long long> vrserverDeaths;  // epochs
    int steamVrLaunches = 0;
    long long lastSteamVrLaunchEpoch = -1000000;
    // True when the permitted attempt would launch
    // SteamVR (vrserver absent) rather than connect to
    // a running one; main.cpp logs the difference.
    bool lastPermitWasLaunch = false;

    // Observe vrserver presence; returns true when a
    // VR_Init attempt may be made now. While vrserver
    // is absent that is only within the launch budget
    // above (and never during a crash-loop pause).
    bool observeVrserver(bool running, long long nowEpoch);
    int lastInitError = 0;
    void recordInitFailure(int errorCode = 0);
    void recordInitSuccess();
    // Seconds to wait before the next poll/attempt:
    // 1 s polling for vrserver, exponential backoff
    // (1,2,4,... capped 5 s) while init keeps failing,
    // the remaining cooldown while paused.
    long long nextDelaySeconds(long long nowEpoch) const;
};

// systemd user-unit fallback for auto-launch on Linux, used
// only when SteamVR refuses to know the application at all
// (manifest registration skipped): a user service that waits
// for vrserver, starts the app once per SteamVR session, and
// waits for SteamVR to go away before arming again. The
// single-instance lock makes the start a no-op when a copy
// is already running. Pure string builders so tests can pin
// the unit content; main.cpp owns the systemctl calls.
inline const char* linuxAutoLaunchUnitName() {
    return "steamvr-voice-interface-for-muse-autostart.service";
}
std::string buildLinuxAutoLaunchUnit(const std::string& exePath);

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
