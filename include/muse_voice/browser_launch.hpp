#pragma once
#include <string>
#include <vector>
#include "muse_voice/browser_adapter.hpp"

namespace muse_voice {

// Browser discovery + launch for the CDP browser adapter (a10).
//
// All Chromium-family browsers (Chromium / Chrome / Edge) speak the
// same DevTools Protocol, so the adapter itself is browser-agnostic.
// What differs per platform is only: where the executable lives,
// where the dedicated profile goes, and how a process is spawned.
// That platform-dependent part lives here, separated from the CDP
// client in browser_adapter.cpp, so the same adapter can run on
// Windows (PC streaming) and on SteamOS / ARM64 (Steam Frame
// standalone, where the system browser is Chromium).
//
// Design decisions (a10):
//  - browser_kind = auto | chromium | chrome | edge (b7:
//    Windows offers auto/chrome/edge, other platforms also
//    chromium; a leftover "firefox" config falls back to
//    auto -- see normalizeBrowserKind), plus
//    browser_executable for an explicit path (any Chromium-family
//    build: Brave, Vivaldi, a portable Chromium, ...).
//  - "auto" priority is platform-dependent. Windows: Edge first,
//    because Edge ships with Windows and existing users already
//    have a signed-in dedicated Edge profile from a8/a9 that must
//    not be thrown away. Linux/SteamOS: Chromium first, because
//    that is the system browser on the Steam Frame standalone
//    (there it exists only as the Flatpak app
//    org.chromium.Chromium, so discovery falls back to Flatpak
//    when no native executable is present).
//  - Each browser kind gets its own dedicated profile directory
//    and its own CDP debug port (base + offset). Switching kind
//    therefore never connects to the previous browser by mistake,
//    and both can even run side by side. The price is that
//    switching kind means signing in again in the new profile;
//    the UI and README say so. The Edge profile keeps its a8/a9
//    path ("browser-profile") so the existing login carries over.
//  - STEAMVR_VOICE_INTERFACE_BROWSER_EXECUTABLE in the
//    environment overrides
//    auto-detection (but not an explicit config path). On SteamOS
//    this is the escape hatch if Chromium lives somewhere unusual.

enum class BrowserKind { Auto, Chromium, Chrome, Edge, Firefox, Custom };

// Whether this kind can actually be driven today.
// Chromium-family kinds speak CDP; Firefox would need a
// WebDriver BiDi transport (session / browsingContext /
// script.evaluate), a different launch/profile/permission
// model, and on-device verification. It is no longer
// offered (b7); the kind remains only so an explicitly
// configured Firefox executable is refused clearly instead
// of being launched with Chromium/CDP flags.
bool browserKindSupported(BrowserKind kind);
// Normalize a configured kind string for a platform.
// On Windows a leftover "chromium" falls back to "auto"
// instead of breaking, as does a leftover "firefox" on
// every platform (b7); anything else passes through
// lower-cased.
std::string normalizeBrowserKind(const std::string& kind, bool windows);

BrowserKind parseBrowserKind(const std::string& s);
std::string toString(BrowserKind kind);       // "auto", "chromium", ...
std::string browserKindLabel(BrowserKind k);  // "AUTO", "CHROMIUM", ...
// Guess the kind from an executable path/name ("msedge.exe" -> Edge,
// "chromium" -> Chromium, unknown Chromium-family -> Custom).
BrowserKind inferBrowserKind(const std::string& executablePath);

// Auto-detection priority for this platform (see header comment).
std::vector<BrowserKind> browserKindPriority();
// Same, with the platform chosen explicitly (for tests).
std::vector<BrowserKind> browserKindPriority(bool windows);

// CDP port for a resolved kind: cfg.debugPort + offset
// (edge +0 keeps the a8/a9 port, chrome +1, chromium +2,
// custom +3, firefox +4 -- reserved for a future BiDi port).
int browserDebugPort(const BrowserConfig& cfg, BrowserKind resolved);

// Dedicated profile directory for a resolved kind. An explicit
// cfg.profileDir always wins (shared across kinds, user's choice).
std::string browserProfileDir(const BrowserConfig& cfg,
                              BrowserKind resolved);


struct ResolvedBrowser {
    BrowserKind kind = BrowserKind::Custom;  // never Auto
    // Native executable path. For a Flatpak browser this is
    // the flatpak binary itself and flatpakAppId names the
    // app to run. Empty when nothing was found.
    std::string executable;
    // Non-empty when the browser is a Flatpak app
    // (Linux/SteamOS only; see flatpakAppIdForKind).
    std::string flatpakAppId;
    std::string profileDir;
    int debugPort = 0;
    bool found() const {
        return !executable.empty() || !flatpakAppId.empty();
    }
    bool isFlatpak() const { return !flatpakAppId.empty(); }
    std::string label() const { return browserKindLabel(kind); }
    // Human-readable launch target for log lines:
    // "/usr/bin/chromium", or
    // "flatpak:org.chromium.Chromium (/usr/bin/flatpak)".
    std::string describe() const {
        if (flatpakAppId.empty()) return executable;
        return "flatpak:" + flatpakAppId + " (" +
               (executable.empty() ? std::string("flatpak")
                                   : executable) +
               ")";
    }
};

// Flatpak app id for a kind, or "" when the kind has no
// Flatpak fallback. On SteamOS (Steam Frame standalone)
// Chromium ships only as the Flatpak app
// org.chromium.Chromium -- there is no native chromium
// executable -- so discovery must know about it. Chrome's
// Flatpak is com.google.Chrome. Pure function, for tests.
std::string flatpakAppIdForKind(BrowserKind kind);

// Directories whose existence means a Flatpak app is
// installed: the per-user install under homeDir and the
// system install. homeDir may be empty (then only the
// system directory is returned). Pure function, for tests.
std::vector<std::string> flatpakAppCandidateDirs(
    const std::string& appId, const std::string& homeDir);

// a11 recovery fallback: when the dedicated profile is held by a
// browser process that was started WITHOUT a debug port (window
// reopened from the taskbar, Edge update restart, startup boost),
// relaunching with the same profile just hands off to that process
// and the port never opens. The recovery profile/port sidestep it;
// the price is signing in again in the fresh profile.
std::string browserRecoveryProfileDir(const ResolvedBrowser& browser);
int browserRecoveryDebugPort(const ResolvedBrowser& browser);

// Resolve config + environment + filesystem into a concrete browser.
// Even when no executable is found, kind/profile/port are filled in
// so the adapter can still try connecting to an already-running
// browser on the right port and report a precise error.
ResolvedBrowser resolveBrowser(const BrowserConfig& cfg);

// UI language code for the browser launch flag: "ja"
// when cfg.uiLanguage asks for Japanese, "en" otherwise
// (the app only has those two UI languages). Pure
// function, exposed for tests.
std::string browserLaunchLanguage(const BrowserConfig& cfg);

// Command-line arguments for launching the resolved browser
// (dedicated profile, loopback-only CDP port, no throttling,
// --lang matching the app UI language).
// Pure function, exposed for tests.
std::vector<std::string> browserLaunchArgs(const BrowserConfig& cfg,
                                           const ResolvedBrowser& browser);

// Full argv for launching the resolved browser, argv[0]
// included. Native: {executable, browserLaunchArgs...}.
// Flatpak: {flatpak, "run", "--filesystem=<profile parent>",
// appId, browserLaunchArgs...} -- the filesystem grant
// (which must precede the app id) makes the dedicated
// profile under ~/.local/share reachable inside the
// sandbox even if the app has no general home access, and
// granting the parent also covers the recovery profile
// next to it. Pure function, exposed for tests.
std::vector<std::string> browserLaunchArgv(const BrowserConfig& cfg,
                                           const ResolvedBrowser& browser);

// Spawn the browser process (detached; it outlives this app so the
// login window stays usable). Platform-dependent: CreateProcess on
// Windows, fork/exec on Linux/SteamOS.
bool launchBrowserProcess(const BrowserConfig& cfg,
                          const ResolvedBrowser& browser,
                          std::string& error);

// Whether a /proc/<pid>/cmdline blob (NUL-separated argv)
// carries exactly --user-data-dir=<profileDir> (or the
// two-argument form). Exact match only: a profile path that
// merely contains the string, or another browser's profile,
// never matches. Pure function, exposed for tests.
bool cmdlineUsesProfile(const std::string& cmdline,
                        const std::string& profileDir);

// Terminate every process using one of the given dedicated
// profile dirs (Linux/SteamOS: /proc scan + SIGTERM, then
// SIGKILL for stragglers; returns how many processes were
// signalled). Used before an update restart so the browser
// this app launched does not outlive the old version: it
// held the single-instance lock fd it had inherited and
// blocked the new version from starting (b14 report), and
// a fresh browser is cleaner for the new version anyway.
// Only processes whose argv names the exact dedicated
// profile are touched -- the user's own browser is never
// matched. The profile itself (login state) is untouched.
// Windows: no-op (the named mutex is not inherited and the
// external browser is reused across restarts there).
int terminateBrowsersForProfiles(
    const std::vector<std::string>& profileDirs);

}  // namespace muse_voice
