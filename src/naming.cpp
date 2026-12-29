#include "muse_voice/naming.hpp"

#include "muse_voice/json.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace muse_voice {
namespace fs = std::filesystem;
namespace {

// Paths are UTF-8 strings throughout the app; on Windows the
// ANSI APIs would mangle non-ASCII user names in
// %LOCALAPPDATA% (the a32 profile-path bug), so path handling
// goes through wide strings there.
#ifdef _WIN32
std::wstring widenUtf8(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(),
                                (int)s.size(), nullptr, 0);
    if (n <= 0) return L"";
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(),
                        w.data(), n);
    return w;
}
std::string narrowUtf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(),
                                (int)w.size(), nullptr, 0,
                                nullptr, nullptr);
    if (n <= 0) return "";
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(),
                        s.data(), n, nullptr, nullptr);
    return s;
}
fs::path fsPath(const std::string& utf8) {
    return fs::path(widenUtf8(utf8));
}
std::string pathString(const fs::path& p) {
    return narrowUtf8(p.wstring());
}
#else
fs::path fsPath(const std::string& utf8) { return fsPathUtf8(utf8); }
std::string pathString(const fs::path& p) { return p.u8string(); }
#endif

bool isRegularFile(const fs::path& p) {
    std::error_code ec;
    return fs::is_regular_file(p, ec);
}

// Byte-for-byte copy; never overwrites an existing target.
bool copyFileNoOverwrite(const fs::path& from, const fs::path& to) {
    std::error_code ec;
    if (fs::exists(to, ec)) return false;
    std::ifstream in(from, std::ios::binary);
    if (!in) return false;
    std::ofstream out(to, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << in.rdbuf();
    out.flush();
    if (!out.good()) {
        out.close();
        fs::remove(to, ec);  // no half-written config left behind
        return false;
    }
    return true;
}

}  // namespace

ResolvedConfigPath resolveConfigPath(const std::string& exeDir,
                                     const std::string& cwdDir,
                                     const std::string& appDataDir) {
    const std::string legacyDirs[2] = {exeDir, cwdDir};
    fs::path legacy;
    for (const std::string& dir : legacyDirs) {
        if (dir.empty()) continue;
        fs::path candidate = fsPath(dir) / configFileName();
        if (isRegularFile(candidate)) {
            legacy = candidate;
            break;
        }
    }

    if (!appDataDir.empty()) {
        fs::path target = fsPath(appDataDir) / configFileName();
        if (isRegularFile(target)) return {pathString(target), "", ""};
        if (!legacy.empty()) {
            // a35 first start: migrate the legacy config into
            // the data folder. Copy (not move) so the original
            // stays as a fallback; it is no longer used.
            std::error_code ec;
            fs::create_directories(fsPath(appDataDir), ec);
            if (copyFileNoOverwrite(legacy, target))
                return {pathString(target), pathString(legacy), ""};
            return {pathString(legacy), "",
                    "could not copy " + pathString(legacy) + " to " +
                        pathString(target)};
        }
        return {pathString(target), "", ""};
    }

    // Data folder unavailable: legacy behaviour.
    if (!legacy.empty()) return {pathString(legacy), "", ""};
    if (!exeDir.empty())
        return {pathString(fsPath(exeDir) / configFileName()), "", ""};
    return {configFileName(), "", ""};
}

std::string appDataBaseDir() {
#ifdef _WIN32
    // Wide API: getenv("LOCALAPPDATA") returns ANSI codepage
    // bytes, which mangled non-ASCII user names (a32).
    DWORD need = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
    if (need == 0) return "";
    std::vector<wchar_t> buf(need);
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf.data(),
                                      need);
    if (n == 0 || n >= need) return "";
    return pathString(fs::path(std::wstring(buf.data(), n)) /
                      "SteamVRVoiceInterfaceForMuse");
#else
    const char* xdg = std::getenv("XDG_DATA_HOME");
    const char* home = std::getenv("HOME");
    fs::path base;
    if (xdg && *xdg)
        base = fsPathUtf8(xdg);
    else if (home && *home)
        base = fsPathUtf8(home) / ".local" / "share";
    else
        return "";
    return (base / appBaseName()).u8string();
#endif
}

namespace {

bool isAbsoluteLinuxPath(const std::string& p) {
    return !p.empty() && p.front() == '/';
}

// Lexical relative path from one absolute directory to an
// absolute target (both '/'-separated, no symlinks): the
// vrmanifest schema resolves action_manifest_path and
// image_path relative to the manifest file.
std::string relativeLinuxPath(const std::string& fromDir,
                              const std::string& target) {
    auto split = [](const std::string& p) {
        std::vector<std::string> parts;
        size_t i = 0;
        while (i < p.size()) {
            size_t j = p.find('/', i);
            if (j == std::string::npos) j = p.size();
            if (j > i) parts.push_back(p.substr(i, j - i));
            i = j + 1;
        }
        return parts;
    };
    auto from = split(fromDir);
    auto to = split(target);
    size_t common = 0;
    while (common < from.size() && common < to.size() &&
           from[common] == to[common])
        ++common;
    std::string out;
    for (size_t i = common; i < from.size(); ++i)
        out += "../";
    for (size_t i = common; i < to.size(); ++i) {
        if (i > common) out += "/";
        out += to[i];
    }
    return out.empty() ? "." : out;
}

}  // namespace

std::string buildLinuxRuntimeManifestVariant(
    const LinuxRuntimeManifestPaths& paths, int variant) {
    if (variant < 0 ||
        variant >= linuxRuntimeManifestVariantCount())
        return "";
    if (!isAbsoluteLinuxPath(paths.manifestDirectory) ||
        !isAbsoluteLinuxPath(paths.binaryPath) ||
        !isAbsoluteLinuxPath(paths.workingDirectory) ||
        !isAbsoluteLinuxPath(paths.actionManifestPath) ||
        !isAbsoluteLinuxPath(paths.imagePath) ||
        (!paths.imagePathCapsule.empty() &&
         !isAbsoluteLinuxPath(paths.imagePathCapsule)))
        return "";
    // Variant ladder (see naming.hpp): 0 is the full shape,
    // 3 is the minimal WlxOverlay-S shape. Fields are only
    // ever dropped, never changed, so the first variant
    // SteamVR accepts keeps as much metadata as possible.
    const bool withAction = variant <= 2;
    const bool withWorkDir = variant == 0;
    const bool withImages = variant <= 1;
    const bool withCapsule = variant == 0;
    const bool withJa = variant <= 1;
    std::string out;
    out += "{\n  \"source\": \"builtin\",\n"
           "  \"applications\": [\n    {\n";
    out += "      \"app_key\": " +
           jsonEscape(steamVrAppKey()) + ",\n";
    if (withAction)
        out += "      \"action_manifest_path\": " +
               jsonEscape(relativeLinuxPath(
                   paths.manifestDirectory,
                   paths.actionManifestPath)) +
               ",\n";
    out += "      \"binary_path_linux\": " +
           jsonEscape(paths.binaryPath) + ",\n";
    // Steam Frame (ARM64 SteamOS) SteamVR rejects
    // binary_path_linux alone with "must specify
    // binary_path" and skips the app; it reads
    // binary_path_linux_arm instead. Emit both keys with
    // the same path so x86 Linux and the Frame each find
    // theirs.
    out += "      \"binary_path_linux_arm\": " +
           jsonEscape(paths.binaryPath) + ",\n";
    if (withWorkDir)
        out += "      \"working_directory\": " +
               jsonEscape(paths.workingDirectory) + ",\n";
    if (withImages)
        out += "      \"image_path\": " +
               jsonEscape(relativeLinuxPath(
                   paths.manifestDirectory, paths.imagePath)) +
               ",\n";
    if (withCapsule && !paths.imagePathCapsule.empty())
        out += "      \"image_path_capsule\": " +
               jsonEscape(relativeLinuxPath(
                   paths.manifestDirectory,
                   paths.imagePathCapsule)) +
               ",\n";
    out += "      \"is_dashboard_overlay\": true,\n";
    out += "      \"launch_type\": \"binary\",\n";
    out += "      \"strings\": {\n";
    out += "        \"en_us\": {\n";
    out += "          \"description\": " +
           jsonEscape("Talk to your Muse from inside SteamVR: "
                      "wrist panel, push-to-talk and dashboard "
                      "settings.") +
           ",\n";
    out += "          \"name\": " +
           jsonEscape("SteamVR Voice Interface for Muse") +
           (withJa ? "\n        },\n" : "\n        }\n");
    if (withJa) {
        out += "        \"ja_jp\": {\n";
        out += "          \"description\": " +
               jsonEscape("SteamVRの中からMuseと音声会話するための"
                          "手首パネルと設定画面。") +
               ",\n";
        out += "          \"name\": " +
               jsonEscape("SteamVR Voice Interface for Muse") +
               "\n        }\n";
    }
    out += "      }\n    }\n  ]\n}\n";
    return out;
}

std::string buildLinuxRuntimeManifest(
    const LinuxRuntimeManifestPaths& paths) {
    return buildLinuxRuntimeManifestVariant(paths, 0);
}


std::string openVrConfigDir(const std::string& home,
                            const std::string& xdgConfigHome) {
    if (!xdgConfigHome.empty() && xdgConfigHome.front() == '/')
        return xdgConfigHome + "/openvr";
    if (!home.empty() && home.front() == '/')
        return home + "/.config/openvr";
    return "";
}

std::string openVrPathsFilePath(const std::string& home,
                                const std::string& xdgConfigHome) {
    std::string dir = openVrConfigDir(home, xdgConfigHome);
    return dir.empty() ? "" : dir + "/openvrpaths.vrpath";
}

std::string steamVrRuntimeFromVrserverExe(
    const std::string& vrserverExePath) {
    // <runtime>/bin/<platform>/vrserver
    const std::string suffix = "/vrserver";
    if (vrserverExePath.size() <= suffix.size() ||
        vrserverExePath.compare(vrserverExePath.size() -
                                    suffix.size(),
                                suffix.size(), suffix) != 0)
        return "";
    std::string dir = vrserverExePath.substr(
        0, vrserverExePath.size() - suffix.size());
    size_t platformSlash = dir.rfind('/');
    if (platformSlash == std::string::npos) return "";
    std::string binDir = dir.substr(0, platformSlash);
    const std::string binSuffix = "/bin";
    if (binDir.size() <= binSuffix.size() ||
        binDir.compare(binDir.size() - binSuffix.size(),
                       binSuffix.size(), binSuffix) != 0)
        return "";
    std::string runtime =
        binDir.substr(0, binDir.size() - binSuffix.size());
    return runtime.empty() ? "" : runtime;
}

std::vector<std::string> steamVrRuntimeCandidates(
    const std::string& home,
    const std::string& vrserverExePath) {
    std::vector<std::string> out;
    auto add = [&out](const std::string& p) {
        if (p.empty()) return;
        for (const std::string& c : out)
            if (c == p) return;
        out.push_back(p);
    };
    add(steamVrRuntimeFromVrserverExe(vrserverExePath));
    add("/opt/steamvr");
    if (!home.empty() && home.front() == '/') {
        add(home +
            "/.local/share/Steam/steamapps/common/SteamVR");
        add(home + "/.steam/steam/steamapps/common/SteamVR");
        add(home + "/.steam/root/steamapps/common/SteamVR");
    }
    return out;
}

std::string buildOpenVrPathsJson(const std::string& runtimePath,
                                 const std::string& configPath,
                                 const std::string& logPath) {
    if (runtimePath.empty() || runtimePath.front() != '/')
        return "";
    auto arrayOf = [](const std::string& p) {
        return p.empty() ? std::string("[]")
                         : "[ " + jsonEscape(p) + " ]";
    };
    std::string out = "{\n";
    out += "  \"config\": " + arrayOf(configPath) + ",\n";
    out += "  \"external_drivers\": null,\n";
    out += "  \"jsonid\": \"vrpathreg\",\n";
    out += "  \"log\": " + arrayOf(logPath) + ",\n";
    out += "  \"runtime\": [ " + jsonEscape(runtimePath) +
           " ],\n";
    out += "  \"version\": 1\n}\n";
    return out;
}

bool openVrPathsContainsRuntime(const std::string& content,
                                const std::string& runtimePath) {
    if (content.empty() || runtimePath.empty()) return false;
    Json root;
    if (!parseJson(content, root)) return false;
    for (const Json& entry : root["runtime"].array)
        if (entry.asString() == runtimePath) return true;
    return false;
}

std::string formatInstanceState(const InstanceState& st) {
    return "pid=" + std::to_string(st.pid) +
           "\nstate=" + st.state +
           "\nsince=" + std::to_string(st.sinceEpoch) +
           "\nexe=" + st.exePath + "\n";
}

bool parseInstanceState(const std::string& text,
                        InstanceState& out) {
    out = InstanceState{};
    size_t i = 0;
    while (i < text.size()) {
        size_t j = text.find('\n', i);
        if (j == std::string::npos) j = text.size();
        std::string line = text.substr(i, j - i);
        i = j + 1;
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string key = line.substr(0, eq);
        std::string value = line.substr(eq + 1);
        if (key == "pid" || key == "since") {
            try {
                long long v = std::stoll(value);
                if (key == "pid") out.pid = v;
                else out.sinceEpoch = v;
            } catch (...) {
                return false;
            }
        } else if (key == "state") {
            out.state = value;
        } else if (key == "exe") {
            out.exePath = value;
        }
    }
    return out.pid > 0 && !out.state.empty() &&
           out.sinceEpoch > 0;
}

bool shouldTakeOverWaitingInstance(const InstanceState& st,
                                   long long nowEpoch) {
    return st.state == "waiting" && st.pid > 0 &&
           nowEpoch - st.sinceEpoch >=
               waitingTakeoverSeconds();
}

bool VrInitGate::observeVrserver(bool running,
                                 long long nowEpoch) {
    if (state == VrWaitState::Connected) return false;
    if (!running) {
        if (vrserverWasRunning) {
            // vrserver died under us (SteamVR exit or
            // crash). Repeated deaths in a short window
            // mean SteamVR is crash-looping; pause init
            // attempts so we never feed the loop, even
            // if vrserver flickers back.
            vrserverDeaths.push_back(nowEpoch);
            std::vector<long long> recent;
            for (long long t : vrserverDeaths)
                if (nowEpoch - t <= kCrashLoopWindowSeconds)
                    recent.push_back(t);
            vrserverDeaths = recent;
            if ((int)vrserverDeaths.size() >=
                kCrashLoopDeaths) {
                state = VrWaitState::PausedCrashLoop;
                pauseUntilEpoch =
                    nowEpoch + kCrashLoopPauseSeconds;
                vrserverDeaths.clear();
            } else if (state != VrWaitState::PausedCrashLoop) {
                state = VrWaitState::WaitingSteamVr;
            }
            consecutiveInitFailures = 0;
            // A SteamVR that just died (critical-error
            // exit included) must not be relaunched by
            // the next poll: restart the launch interval
            // from the death.
            if (nowEpoch > lastSteamVrLaunchEpoch)
                lastSteamVrLaunchEpoch = nowEpoch;
        }
        vrserverWasRunning = false;
        lastPermitWasLaunch = false;
        // SteamVR auto-start on direct app launch is
        // wanted, but bounded: at most kMaxSteamVrLaunches
        // launching attempts per process, far apart, and
        // never during a crash-loop pause. After the
        // budget, wait in the tray for the user to start
        // SteamVR -- exiting a critical-error SteamVR
        // must not make us relaunch it seconds later.
        if (state == VrWaitState::PausedCrashLoop) {
            if (nowEpoch < pauseUntilEpoch) return false;
            state = VrWaitState::WaitingSteamVr;
        }
        if (steamVrLaunches < kMaxSteamVrLaunches &&
            nowEpoch - lastSteamVrLaunchEpoch >=
                kSteamVrLaunchIntervalSeconds) {
            ++steamVrLaunches;
            lastSteamVrLaunchEpoch = nowEpoch;
            lastPermitWasLaunch = true;
            return true;
        }
        return false;
    }
    vrserverWasRunning = true;
    lastPermitWasLaunch = false;
    if (state == VrWaitState::PausedCrashLoop) {
        if (nowEpoch < pauseUntilEpoch) return false;
        // Cooldown over: try again (vrserver may have
        // been fixed / restarted cleanly by the user).
        state = VrWaitState::WaitingReady;
        consecutiveInitFailures = 0;
    }
    if (state == VrWaitState::WaitingSteamVr)
        state = VrWaitState::WaitingReady;
    return true;
}

void VrInitGate::recordInitFailure(int errorCode) {
    ++consecutiveInitFailures;
    lastInitError = errorCode;
}

void VrInitGate::recordInitSuccess() {
    state = VrWaitState::Connected;
    consecutiveInitFailures = 0;
    vrserverDeaths.clear();
}

long long VrInitGate::nextDelaySeconds(
    long long nowEpoch) const {
    if (state == VrWaitState::PausedCrashLoop) {
        long long left = pauseUntilEpoch - nowEpoch;
        return left > kPollSeconds ? left : kPollSeconds;
    }
    if (state == VrWaitState::WaitingSteamVr)
        return kPollSeconds;
    // Error 215 (wireless HMD driver present, HMD not
    // connected -- the Windows log): nothing changes
    // until the user connects the headset, so retry on
    // a long cadence instead of hammering VR_Init (the
    // old 500 ms loop) against a half-up SteamVR.
    if (lastInitError == 215) return 15;
    // WaitingReady: 1,2,4,5,5,... between init attempts
    // (HMD connecting later still lands within seconds,
    // without hammering a half-up SteamVR).
    long long delay = 1;
    for (int i = 0; i < consecutiveInitFailures && delay < 5;
         ++i)
        delay *= 2;
    return delay > 5 ? 5 : delay;
}

std::string buildLinuxAutoLaunchUnit(const std::string& exePath) {
    if (!isAbsoluteLinuxPath(exePath)) return "";
    // The script rides inside a double-quoted ExecStart
    // argument; refuse paths that could break out of it.
    if (exePath.find_first_of("\"$`\\\n") != std::string::npos)
        return "";
    // Quote the exe path for /bin/sh: single quotes, with
    // embedded single quotes escaped the POSIX way.
    std::string quoted = "'";
    for (char c : exePath) {
        if (c == '\'') quoted += "'\\''";
        else quoted += c;
    }
    quoted += "'";
    // Wait for vrserver, start the app once, then wait for
    // SteamVR to go away before arming again -- quitting the
    // app by hand mid-session must not relaunch it. The
    // bracket trick keeps pgrep from matching this script's
    // own command line. KillMode=process so disabling the
    // unit never kills an app instance it started.
    std::string script =
        "while :; do "
        "while ! pgrep -f 'vrserve[r]' >/dev/null 2>&1; "
        "do sleep 5; done; " +
        quoted +
        "; while pgrep -f 'vrserve[r]' >/dev/null 2>&1; "
        "do sleep 5; done; done";
    std::string out;
    out += "[Unit]\n";
    out += "Description=SteamVR Voice Interface for Muse "
           "(start with SteamVR)\n";
    out += "After=graphical-session.target\n\n";
    out += "[Service]\n";
    out += "Type=simple\n";
    out += "ExecStart=/bin/sh -c \"" + script + "\"\n";
    out += "Restart=on-failure\n";
    out += "RestartSec=10\n";
    out += "KillMode=process\n\n";
    out += "[Install]\n";
    out += "WantedBy=default.target\n";
    return out;
}

bool writeLinuxRuntimeManifestVariant(
    const std::string& appDataDir,
    const LinuxRuntimeManifestPaths& paths, int variant,
    std::string& outPath, bool& changed, std::string& error) {
    outPath.clear();
    changed = false;
    error.clear();
    LinuxRuntimeManifestPaths effective = paths;
    if (isAbsoluteLinuxPath(appDataDir))
        effective.manifestDirectory = appDataDir;
    std::string content =
        buildLinuxRuntimeManifestVariant(effective, variant);
    if (content.empty()) {
        error = "runtime manifest paths must all be absolute";
        return false;
    }
    outPath = runtimeManifestPathForAppDataDir(appDataDir);
    if (outPath.empty()) {
        error = "no per-user data folder for the runtime manifest";
        return false;
    }
    fs::path target = fsPath(outPath);
    std::error_code ec;
    fs::create_directories(target.parent_path(), ec);
    // Rewrite only when the content differs (first run, or
    // the install moved): an unchanged file keeps SteamVR's
    // existing registration valid as-is.
    {
        std::ifstream in(target, std::ios::binary);
        if (in) {
            std::string existing(
                (std::istreambuf_iterator<char>(in)),
                std::istreambuf_iterator<char>());
            if (existing == content) return true;
        }
    }
    // Write via a sibling temp file + rename so SteamVR can
    // never read a half-written manifest.
    fs::path tmp = target;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            error = "could not write " + pathString(tmp);
            return false;
        }
        out << content;
        out.flush();
        if (!out.good()) {
            out.close();
            fs::remove(tmp, ec);
            error = "could not write " + pathString(tmp);
            return false;
        }
    }
    fs::rename(tmp, target, ec);
    if (ec) {
        fs::remove(tmp, ec);
        error = "could not move the runtime manifest into place "
                "at " +
                outPath;
        return false;
    }
    changed = true;
    return true;
}

bool writeLinuxRuntimeManifest(const std::string& appDataDir,
                               const LinuxRuntimeManifestPaths& paths,
                               std::string& outPath, bool& changed,
                               std::string& error) {
    return writeLinuxRuntimeManifestVariant(
        appDataDir, paths, 0, outPath, changed, error);
}

}  // namespace muse_voice
