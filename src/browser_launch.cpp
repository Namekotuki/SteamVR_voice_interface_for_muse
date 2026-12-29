#include "muse_voice/browser_launch.hpp"
#include "muse_voice/log.hpp"
#include "muse_voice/naming.hpp"
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <signal.h>
#include <sys/types.h>
#include <unistd.h>
#endif

namespace muse_voice {
namespace fs = std::filesystem;

BrowserKind parseBrowserKind(const std::string& s) {
    std::string v;
    for (unsigned char c : s) v += (char)std::tolower(c);
    if (v == "chromium") return BrowserKind::Chromium;
    if (v == "chrome") return BrowserKind::Chrome;
    if (v == "edge") return BrowserKind::Edge;
    if (v == "custom") return BrowserKind::Custom;
    return BrowserKind::Auto;  // "auto" and anything unknown
}

std::string normalizeBrowserKind(const std::string& kind,
                                 bool windows) {
    std::string v;
    for (unsigned char c : kind) v += (char)std::tolower(c);
    if (windows && v == "chromium") return "auto";
    // b12: off Windows there is no browser choice (the
    // system Chromium is the connection; the settings UI
    // no longer offers kinds), so a leftover Chrome/Edge
    // config is ignored in favour of auto, whose priority
    // is Chromium first. Custom (explicit executable)
    // remains as a config-file escape hatch.
    if (!windows && (v == "chrome" || v == "edge"))
        return "auto";
    // Unsupported kind values from old configs (anything
    // outside the list below) fall back to auto instead
    // of selecting a browser that cannot be driven.
    if (v == "auto" || v == "chromium" || v == "chrome" ||
        v == "edge" || v == "custom")
        return v;
    return "auto";
}

std::string toString(BrowserKind kind) {
    switch (kind) {
        case BrowserKind::Chromium: return "chromium";
        case BrowserKind::Chrome: return "chrome";
        case BrowserKind::Edge: return "edge";
        case BrowserKind::Custom: return "custom";
        case BrowserKind::Auto: break;
    }
    return "auto";
}

std::string browserKindLabel(BrowserKind kind) {
    std::string s = toString(kind);
    for (char& c : s) c = (char)std::toupper((unsigned char)c);
    return s;
}

BrowserKind inferBrowserKind(const std::string& executablePath) {
    std::string name = fsPathUtf8(executablePath).filename().u8string();
    for (char& c : name) c = (char)std::tolower((unsigned char)c);
    // Order matters: "chromium" contains "chrome"-like prefixes in
    // some distro names, and Edge must win over generic matches.
    if (name.find("msedge") != std::string::npos ||
        name.find("microsoft-edge") != std::string::npos)
        return BrowserKind::Edge;
    if (name.find("chromium") != std::string::npos)
        return BrowserKind::Chromium;
    if (name.find("chrome") != std::string::npos)
        return BrowserKind::Chrome;
    return BrowserKind::Custom;
}

std::vector<BrowserKind> browserKindPriority(bool windows) {
    if (windows) {
        // Edge ships with Windows and a8/a9 users already signed in
        // to the dedicated Edge profile; do not throw that away.
        // Chromium is not offered on Windows, so auto
        // never resolves to it either.
        return {BrowserKind::Edge, BrowserKind::Chrome};
    }
    // Linux / SteamOS: Chromium is the system browser on the Steam
    // Frame standalone, so it is the primary target there.
    return {BrowserKind::Chromium, BrowserKind::Chrome,
            BrowserKind::Edge};
}

std::vector<BrowserKind> browserKindPriority() {
#ifdef _WIN32
    return browserKindPriority(true);
#else
    return browserKindPriority(false);
#endif
}

int browserDebugPort(const BrowserConfig& cfg, BrowserKind resolved) {
    int offset = 3;  // Custom / Auto fallback
    switch (resolved) {
        case BrowserKind::Edge: offset = 0; break;      // a8/a9 port
        case BrowserKind::Chrome: offset = 1; break;
        case BrowserKind::Chromium: offset = 2; break;
        case BrowserKind::Custom:
        case BrowserKind::Auto: break;
    }
    return cfg.debugPort + offset;
}

std::string flatpakAppIdForKind(BrowserKind kind) {
    // Only the kinds SteamOS actually ships as Flatpaks
    // get a fallback; Edge/Custom stay native-only.
    switch (kind) {
        case BrowserKind::Chromium: return "org.chromium.Chromium";
        case BrowserKind::Chrome: return "com.google.Chrome";
        default: return "";
    }
}

std::vector<std::string> flatpakAppCandidateDirs(
    const std::string& appId, const std::string& homeDir) {
    std::vector<std::string> out;
    if (appId.empty()) return out;
    if (!homeDir.empty())
        out.push_back(homeDir + "/.local/share/flatpak/app/" + appId);
    out.push_back("/var/lib/flatpak/app/" + appId);
    return out;
}

namespace {

// Profiles live under the project-name data folder (see
// naming.hpp). Pre-a20 profiles are not migrated.
fs::path defaultProfileBase() {
    std::string base = appDataBaseDir();
    if (!base.empty()) return fsPathUtf8(base);
    // Data folder undeterminable (LOCALAPPDATA/HOME unset):
    // keep the pre-a35 relative fallback.
    return fsPathUtf8(".") / "SteamVRVoiceInterfaceForMuse";
}

// Candidate executable paths for one kind, most likely first.
// Windows: well-known install locations. Linux/SteamOS: PATH lookup
// plus the usual absolute locations. Note SteamOS on the Steam
// Frame standalone has NO native chromium executable at all --
// Chromium there is the Flatpak app org.chromium.Chromium, which
// findBrowser() below falls back to.
std::vector<fs::path> candidatesFor(BrowserKind kind) {
    std::vector<fs::path> out;
#ifdef _WIN32
    auto envPath = [&](const wchar_t* var, const char* rel) {
        DWORD need = GetEnvironmentVariableW(var, nullptr, 0);
        if (need == 0) return;
        std::vector<wchar_t> buf(need);
        DWORD n = GetEnvironmentVariableW(var, buf.data(), need);
        if (n > 0 && n < need)
            out.push_back(std::filesystem::path(
                              std::wstring(buf.data(), n)) /
                          rel);
    };
    switch (kind) {
        case BrowserKind::Edge:
            envPath(L"ProgramFiles(x86)",
                    "Microsoft\\Edge\\Application\\msedge.exe");
            envPath(L"ProgramFiles",
                    "Microsoft\\Edge\\Application\\msedge.exe");
            envPath(L"LOCALAPPDATA",
                    "Microsoft\\Edge\\Application\\msedge.exe");
            break;
        case BrowserKind::Chrome:
            envPath(L"ProgramFiles",
                    "Google\\Chrome\\Application\\chrome.exe");
            envPath(L"ProgramFiles(x86)",
                    "Google\\Chrome\\Application\\chrome.exe");
            envPath(L"LOCALAPPDATA",
                    "Google\\Chrome\\Application\\chrome.exe");
            break;
        case BrowserKind::Chromium:
            envPath(L"LOCALAPPDATA", "Chromium\\Application\\chrome.exe");
            envPath(L"ProgramFiles", "Chromium\\Application\\chrome.exe");
            envPath(L"ProgramFiles(x86)",
                    "Chromium\\Application\\chrome.exe");
            break;
        default:
            break;
    }
#else
    std::vector<std::string> names;
    switch (kind) {
        case BrowserKind::Chromium:
            names = {"chromium", "chromium-browser"};
            break;
        case BrowserKind::Chrome:
            names = {"google-chrome", "google-chrome-stable", "chrome"};
            break;
        case BrowserKind::Edge:
            names = {"microsoft-edge", "microsoft-edge-stable"};
            break;
        default:
            break;
    }
    const char* pathEnv = std::getenv("PATH");
    std::vector<std::string> dirs;
    if (pathEnv) {
        std::string paths = pathEnv;
        size_t pos = 0;
        while (pos <= paths.size()) {
            size_t colon = paths.find(':', pos);
            std::string dir = paths.substr(
                pos, colon == std::string::npos ? std::string::npos
                                                : colon - pos);
            if (!dir.empty()) dirs.push_back(dir);
            if (colon == std::string::npos) break;
            pos = colon + 1;
        }
    }
    for (const std::string& name : names) {
        for (const std::string& dir : dirs)
            out.push_back(fsPathUtf8(dir) / name);
        out.push_back(fsPathUtf8("/usr/bin") / name);
        out.push_back(fsPathUtf8("/usr/local/bin") / name);
    }
#endif
    return out;
}

std::string findExecutable(BrowserKind kind) {
    std::error_code ec;
    for (const fs::path& p : candidatesFor(kind))
        if (fs::exists(p, ec)) return p.u8string();
    return "";
}

#ifndef _WIN32
// Locate a bare program name on PATH, then the usual
// absolute locations (same search shape as candidatesFor).
std::string findNamedExecutable(const std::string& name) {
    std::error_code ec;
    const char* pathEnv = std::getenv("PATH");
    if (pathEnv) {
        std::string paths = pathEnv;
        size_t pos = 0;
        while (pos <= paths.size()) {
            size_t colon = paths.find(':', pos);
            std::string dir = paths.substr(
                pos, colon == std::string::npos ? std::string::npos
                                                : colon - pos);
            if (!dir.empty()) {
                fs::path p = fsPathUtf8(dir) / name;
                if (fs::exists(p, ec)) return p.u8string();
            }
            if (colon == std::string::npos) break;
            pos = colon + 1;
        }
    }
    for (const char* dir : {"/usr/bin", "/usr/local/bin"}) {
        fs::path p = fsPathUtf8(dir) / name;
        if (fs::exists(p, ec)) return p.u8string();
    }
    return "";
}

// Filesystem-only Flatpak detection (no subprocess): an
// installed app has a directory under the per-user or the
// system flatpak app dir.
bool flatpakAppInstalled(const std::string& appId) {
    const char* home = std::getenv("HOME");
    std::error_code ec;
    for (const std::string& dir :
         flatpakAppCandidateDirs(appId, home ? home : ""))
        if (fs::is_directory(fsPathUtf8(dir), ec)) return true;
    return false;
}
#endif  // !_WIN32

// Find a launchable browser for one kind: native executable
// first, then (Linux/SteamOS) the kind's Flatpak app when
// installed and the flatpak binary is available. On success
// executable/flatpakAppId describe how to launch it (see
// ResolvedBrowser); on failure both are left empty.
bool findBrowser(BrowserKind kind, std::string& executable,
                 std::string& flatpakAppId) {
    executable = findExecutable(kind);
    flatpakAppId.clear();
    if (!executable.empty()) return true;
#ifndef _WIN32
    std::string appId = flatpakAppIdForKind(kind);
    if (!appId.empty() && flatpakAppInstalled(appId)) {
        std::string flatpak = findNamedExecutable("flatpak");
        if (!flatpak.empty()) {
            executable = flatpak;
            flatpakAppId = appId;
            return true;
        }
    }
#endif
    executable.clear();
    return false;
}

}  // namespace

std::string browserProfileDir(const BrowserConfig& cfg,
                              BrowserKind resolved) {
    if (!cfg.profileDir.empty()) return cfg.profileDir;
    // Edge keeps the a8/a9 directory so the existing signed-in
    // profile carries over; other kinds get their own profile
    // (switching kind therefore needs a fresh sign-in).
    std::string leaf = resolved == BrowserKind::Edge
                           ? "browser-profile"
                           : "browser-profile-" + toString(resolved);
    return (defaultProfileBase() / leaf).u8string();
}

std::string browserRecoveryProfileDir(const ResolvedBrowser& browser) {
    return browser.profileDir + "-recovery";
}

int browserRecoveryDebugPort(const ResolvedBrowser& browser) {
    return browser.debugPort + 100;
}

ResolvedBrowser resolveBrowser(const BrowserConfig& cfg) {
    ResolvedBrowser r;
    // a47: a leftover Windows "chromium" config falls back
    // to auto (see normalizeBrowserKind).
#ifdef _WIN32
    BrowserKind wanted =
        parseBrowserKind(normalizeBrowserKind(cfg.kind, true));
#else
    BrowserKind wanted =
        parseBrowserKind(normalizeBrowserKind(cfg.kind, false));
#endif
    std::string explicitExe =
        !cfg.executable.empty() ? cfg.executable : cfg.browserPath;
    if (explicitExe.empty()) {
#ifdef _WIN32
        DWORD need = GetEnvironmentVariableW(
            L"STEAMVR_VOICE_INTERFACE_BROWSER_EXECUTABLE", nullptr, 0);
        if (need > 0) {
            std::vector<wchar_t> buf(need);
            DWORD n = GetEnvironmentVariableW(
                L"STEAMVR_VOICE_INTERFACE_BROWSER_EXECUTABLE",
                buf.data(), need);
            if (n > 0 && n < need)
                explicitExe = std::filesystem::path(
                                  std::wstring(buf.data(), n))
                                  .u8string();
        }
#else
        const char* env =
            std::getenv("STEAMVR_VOICE_INTERFACE_BROWSER_EXECUTABLE");
        if (env && *env) explicitExe = env;
#endif
    }
    // An explicitly configured Firefox executable (old
    // config / env override) cannot be driven over CDP
    // and must never be launched with Chromium flags:
    // ignore it and fall back to the default (auto)
    // browser choice, like an unsupported browser_kind.
    if (!explicitExe.empty()) {
        std::string name =
            fsPathUtf8(explicitExe).filename().u8string();
        for (char& c : name)
            c = (char)std::tolower((unsigned char)c);
        if (name.find("firefox") != std::string::npos) {
            logPrintf("[muse-voice][adapter:browser] "
                      "ignoring unsupported browser "
                      "executable %s; using the default "
                      "browser choice\n",
                      explicitExe.c_str());
            explicitExe.clear();
            wanted = BrowserKind::Auto;
        }
    }
    if (!explicitExe.empty()) {
        r.executable = explicitExe;
        r.kind = wanted == BrowserKind::Auto
                     ? inferBrowserKind(explicitExe)
                     : wanted;
    } else if (wanted != BrowserKind::Auto) {
        r.kind = wanted;
        findBrowser(wanted, r.executable, r.flatpakAppId);
    } else {
        // Auto: first kind in platform priority that is installed
        // (native executable, or its Flatpak app on SteamOS).
        // If none is, report the top priority kind so the error
        // message and port/profile still make sense.
        r.kind = browserKindPriority().front();
        for (BrowserKind kind : browserKindPriority()) {
            if (findBrowser(kind, r.executable, r.flatpakAppId)) {
                r.kind = kind;
                break;
            }
        }
    }
    r.profileDir = browserProfileDir(cfg, r.kind);
    r.debugPort = browserDebugPort(cfg, r.kind);
    return r;
}

std::string browserLaunchLanguage(const BrowserConfig& cfg) {
    return cfg.uiLanguage == "ja" ? "ja" : "en";
}

std::vector<std::string> browserLaunchArgs(
    const BrowserConfig& cfg, const ResolvedBrowser& browser) {
    // Launch flags (a9 notes still apply):
    //  - No --enable-automation / --disable-gpu: remote debugging
    //    alone does not flag the page as automated, and GPU stays
    //    on so the login page renders/hydrates at full speed.
    //  - Background/occlusion throttling is disabled so the page
    //    keeps running at full speed while the VR compositor
    //    covers the desktop window (a throttled renderer can look
    //    exactly like "the page is too heavy to log in").
    //  - --disable-sync trims first-run work in the fresh profile.
    //  - The debug port is loopback-only; the profile is dedicated
    //    to Muse (see README security note).
    //  - --lang=<app UI language>: Chromium-family UI
    //    language is fixed at process start. On
    //    Linux/SteamOS it otherwise follows the system
    //    locale (the Steam Frame standalone Chromium
    //    stayed English with no in-browser UI-language
    //    switch; "Preferred languages" there only covers
    //    web content), so pass the app language
    //    explicitly. Same flag works for Chrome/Edge on
    //    Windows. It only applies when this launch
    //    actually starts the browser process: reusing an
    //    already-running dedicated browser over CDP keeps
    //    that process's language until it is restarted.
    //    Placed before extraArgs so the user's escape
    //    hatch can still override it.
    //  - a12: NO URL argument. Passing cfg.url made every
    //    (re)launch hand a fresh muse.ai tab to the already
    //    running browser process (profile singleton handoff), so
    //    tabs piled up while CDP stayed unreachable. The tab is
    //    opened exactly once over CDP after connecting
    //    (/json/new or Target.createTarget, rate-limited), or an
    //    existing blank/new-tab page is navigated instead.
    std::vector<std::string> args = {
        "--remote-debugging-address=127.0.0.1",
        "--remote-debugging-port=" + std::to_string(browser.debugPort),
        "--user-data-dir=" + browser.profileDir,
        "--no-first-run",
        "--no-default-browser-check",
        "--disable-sync",
        "--disable-background-timer-throttling",
        "--disable-backgrounding-occluded-windows",
        "--disable-renderer-backgrounding",
        "--disable-features=CalculateNativeWinOcclusion",
        "--lang=" + browserLaunchLanguage(cfg),
    };
    // User escape hatch (SteamOS/Chromium quirks), simple
    // space-separated split; quoting is not supported on purpose.
    std::string extra = cfg.extraArgs;
    size_t pos = 0;
    while (pos < extra.size()) {
        size_t sp = extra.find_first_of(" \t", pos);
        std::string tok = extra.substr(
            pos, sp == std::string::npos ? std::string::npos : sp - pos);
        if (!tok.empty()) args.push_back(tok);
        if (sp == std::string::npos) break;
        pos = sp + 1;
    }
    // Deliberately no cfg.url here (a12, see above).
    return args;
}

std::vector<std::string> browserLaunchArgv(
    const BrowserConfig& cfg, const ResolvedBrowser& browser) {
    std::vector<std::string> args = browserLaunchArgs(cfg, browser);
    std::vector<std::string> argv;
    if (!browser.isFlatpak()) {
        argv.push_back(browser.executable);
        argv.insert(argv.end(), args.begin(), args.end());
        return argv;
    }
    // Flatpak: `flatpak run [--filesystem=<dir>] <app-id>
    // <chromium args...>`. The filesystem grant must come
    // before the app id. Granting the profile's parent
    // directory makes --user-data-dir work even when the
    // app has no general home access, and also covers the
    // recovery profile sitting next to the normal one.
    // No --no-sandbox: Flatpak Chromium runs its zygote
    // sandbox inside the Flatpak sandbox, and CDP does not
    // need it disabled. The debug port stays reachable
    // because Flatpak shares the host network namespace by
    // default, so 127.0.0.1 CDP works as with a native
    // browser.
    argv.push_back(browser.executable.empty() ? "flatpak"
                                              : browser.executable);
    argv.push_back("run");
    std::string parent =
        fsPathUtf8(browser.profileDir).parent_path().u8string();
    const std::string& grant =
        parent.empty() ? browser.profileDir : parent;
    if (!grant.empty()) argv.push_back("--filesystem=" + grant);
    argv.push_back(browser.flatpakAppId);
    argv.insert(argv.end(), args.begin(), args.end());
    return argv;
}

bool launchBrowserProcess(const BrowserConfig& cfg,
                          const ResolvedBrowser& browser,
                          std::string& error) {
    if (!browser.found()) {
        error = browserKindLabel(browser.kind) + " NOT FOUND";
        return false;
    }
    std::error_code ec;
    fs::create_directories(fsPathUtf8(browser.profileDir), ec);
    logPrintf("[muse-voice][adapter:browser] launching %s (%s, profile "
                "%s, debug port %d, ui language %s)\n",
                browser.label().c_str(), browser.describe().c_str(),
                browser.profileDir.c_str(), browser.debugPort,
                browserLaunchLanguage(cfg).c_str());
    std::fflush(stdout);
#ifdef _WIN32
    std::vector<std::string> args = browserLaunchArgs(cfg, browser);
    auto quote = [](const std::string& s) { return "\"" + s + "\""; };
    std::string cmd = quote(browser.executable);
    for (const std::string& a : args) cmd += " " + quote(a);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    int wn = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                 cmd.data(), (int)cmd.size(),
                                 nullptr, 0);
    if (wn <= 0) {
        error = "BROWSER LAUNCH FAILED";
        return false;
    }
    std::vector<wchar_t> cmdBuf((size_t)wn + 1, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, cmd.data(),
                        (int)cmd.size(), cmdBuf.data(), wn);
    if (!CreateProcessW(nullptr, cmdBuf.data(), nullptr, nullptr, FALSE,
                        0, nullptr, nullptr, &si, &pi)) {
        error = "BROWSER LAUNCH FAILED";
        return false;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
#else
    // Reap the browser automatically whenever it eventually exits;
    // it is detached on purpose (login window outlives this app).
    signal(SIGCHLD, SIG_IGN);
    pid_t pid = fork();
    if (pid < 0) {
        error = "BROWSER LAUNCH FAILED";
        return false;
    }
    if (pid == 0) {
        setsid();
        // Full argv: native executable, or
        // `flatpak run --filesystem=... <app-id> ...`.
        std::vector<std::string> fullArgv =
            browserLaunchArgv(cfg, browser);
        std::vector<char*> argv;
        for (std::string& a : fullArgv) argv.push_back(a.data());
        argv.push_back(nullptr);
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
        }
        // execvp so a bare name from the environment override or
        // browser_executable also works via PATH.
        execvp(fullArgv[0].c_str(), argv.data());
        _exit(127);
    }
    return true;
#endif
}


bool cmdlineUsesProfile(const std::string& cmdline,
                        const std::string& profileDir) {
    if (profileDir.empty()) return false;
    const std::string flag = "--user-data-dir=" + profileDir;
    size_t pos = 0;
    bool prevWasFlag = false;
    while (pos < cmdline.size()) {
        size_t nul = cmdline.find('\0', pos);
        if (nul == std::string::npos) nul = cmdline.size();
        std::string arg = cmdline.substr(pos, nul - pos);
        if (arg == flag) return true;
        if (prevWasFlag && arg == profileDir) return true;
        prevWasFlag = arg == "--user-data-dir";
        pos = nul + 1;
    }
    return false;
}

int terminateBrowsersForProfiles(
    const std::vector<std::string>& profileDirs) {
#ifdef _WIN32
    (void)profileDirs;
    return 0;
#else
    auto scan = [&profileDirs]() {
        std::vector<pid_t> pids;
        std::error_code ec;
        for (const auto& entry :
             fs::directory_iterator("/proc", ec)) {
            std::string name =
                entry.path().filename().u8string();
            if (name.empty() ||
                name.find_first_not_of("0123456789") !=
                    std::string::npos)
                continue;
            pid_t pid = (pid_t)std::atoi(name.c_str());
            if (pid <= 1 || pid == ::getpid()) continue;
            std::ifstream in(entry.path() / "cmdline",
                             std::ios::binary);
            if (!in) continue;
            std::string cmdline(
                (std::istreambuf_iterator<char>(in)),
                std::istreambuf_iterator<char>());
            for (const std::string& dir : profileDirs) {
                if (cmdlineUsesProfile(cmdline, dir)) {
                    pids.push_back(pid);
                    break;
                }
            }
        }
        return pids;
    };
    std::vector<pid_t> pids = scan();
    if (pids.empty()) return 0;
    logPrintf("[muse-voice][adapter:browser] terminating %d "
              "browser process(es) on the dedicated profile "
              "before update restart\n",
              (int)pids.size());
    std::fflush(stdout);
    for (pid_t pid : pids) ::kill(pid, SIGTERM);
    // Chromium flushes the profile (login state) on SIGTERM;
    // give it a few seconds before escalating.
    for (int i = 0; i < 30 && !scan().empty(); ++i)
        std::this_thread::sleep_for(
            std::chrono::milliseconds(100));
    std::vector<pid_t> stubborn = scan();
    for (pid_t pid : stubborn) ::kill(pid, SIGKILL);
    for (int i = 0; i < 10 && !scan().empty(); ++i)
        std::this_thread::sleep_for(
            std::chrono::milliseconds(100));
    logPrintf("[muse-voice][adapter:browser] dedicated "
              "browser terminated (%d process(es), %d needed "
              "SIGKILL)\n",
              (int)pids.size(), (int)stubborn.size());
    std::fflush(stdout);
    return (int)pids.size();
#endif
}

}  // namespace muse_voice
