#include "muse_voice/naming.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>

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
fs::path fsPath(const std::string& utf8) { return fs::path(utf8); }
std::string pathString(const fs::path& p) { return p.string(); }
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
    wchar_t buf[MAX_PATH];
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf,
                                      MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return "";
    return pathString(fs::path(std::wstring(buf, n)) /
                      "SteamVRVoiceInterfaceForMuse");
#else
    const char* xdg = std::getenv("XDG_DATA_HOME");
    const char* home = std::getenv("HOME");
    fs::path base;
    if (xdg && *xdg)
        base = fs::path(xdg);
    else if (home && *home)
        base = fs::path(home) / ".local" / "share";
    else
        return "";
    return (base / appBaseName()).string();
#endif
}

}  // namespace muse_voice
