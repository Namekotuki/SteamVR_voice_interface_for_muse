#include "muse_voice/log.hpp"
#include "muse_voice/naming.hpp"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace muse_voice {
namespace {

std::mutex g_mutex;
std::FILE* g_file = nullptr;
std::string g_path;
std::size_t g_bytes = 0;
bool g_stdout = true;  // a47: see setLogToStdout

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
#endif

// Paths are UTF-8 strings throughout the app; on Windows the
// ANSI file APIs would mangle non-ASCII user names (the a32
// profile-path bug), so file operations go through wide APIs.
std::FILE* openForWrite(const std::string& path) {
#ifdef _WIN32
    return _wfopen(widenUtf8(path).c_str(), L"wb");
#else
    return std::fopen(path.c_str(), "wb");
#endif
}

bool renameFile(const std::string& from, const std::string& to) {
#ifdef _WIN32
    return MoveFileExW(widenUtf8(from).c_str(),
                       widenUtf8(to).c_str(),
                       MOVEFILE_REPLACE_EXISTING) != 0;
#else
    std::error_code ec;
    std::filesystem::rename(from, to, ec);
    return !ec;
#endif
}

bool pathExists(const std::string& path) {
#ifdef _WIN32
    return GetFileAttributesW(widenUtf8(path).c_str()) !=
           INVALID_FILE_ATTRIBUTES;
#else
    std::error_code ec;
    return std::filesystem::exists(fsPathUtf8(path), ec);
#endif
}

bool makeDirs(const std::string& dir) {
#ifdef _WIN32
    // Create each level; existing levels are fine.
    std::wstring w = widenUtf8(dir);
    for (size_t i = 1; i < w.size(); ++i) {
        if (w[i] == L'\\' || w[i] == L'/') {
            std::wstring part = w.substr(0, i);
            if (part.size() > 2) CreateDirectoryW(part.c_str(), nullptr);
        }
    }
    CreateDirectoryW(w.c_str(), nullptr);
    return GetFileAttributesW(w.c_str()) !=
           INVALID_FILE_ATTRIBUTES;
#else
    std::error_code ec;
    std::filesystem::create_directories(fsPathUtf8(dir), ec);
    return std::filesystem::exists(fsPathUtf8(dir), ec);
#endif
}

std::string joinPath(const std::string& dir,
                     const std::string& name) {
    if (dir.empty()) return name;
    char last = dir.back();
    if (last == '/' || last == '\\') return dir + name;
#ifdef _WIN32
    return dir + "\\" + name;
#else
    return dir + "/" + name;
#endif
}

// a35: same per-user data folder as the config/profiles
// (naming.hpp). Only a fallback: the log itself stays next
// to the exe so it is easy to find and attach to a report.
std::string fallbackLogDir() { return appDataBaseDir(); }

// Caller holds g_mutex (or is in single-threaded init).
bool openLocked(const std::string& path) {
    if (g_file) {
        std::fclose(g_file);
        g_file = nullptr;
    }
    // Two previous generations: muse-voice.prev.log and
    // muse-voice.prev2.log. Two, not one: an auto-launched
    // copy that dies early is usually followed by a manual
    // launch, and with one generation that manual launch
    // rotated the auto-launch attempt's log away before it
    // could be attached to a report (b19 Steam Frame
    // auto-launch investigation).
    std::string prev = rotatedLogPath(path);
    std::string prev2 = prev;
    const std::string prevExt = ".prev.log";
    if (prev2.size() > prevExt.size() &&
        prev2.compare(prev2.size() - prevExt.size(),
                      prevExt.size(), prevExt) == 0)
        prev2 = prev2.substr(0, prev2.size() - prevExt.size()) +
                ".prev2.log";
    else
        prev2 += "2";
    if (pathExists(prev)) renameFile(prev, prev2);
    if (pathExists(path)) renameFile(path, prev);
    g_file = openForWrite(path);
    if (!g_file) {
        g_path.clear();
        g_bytes = 0;
        return false;
    }
    g_path = path;
    // UTF-8 BOM: Windows editors then read Japanese log lines
    // as UTF-8 instead of the console code page (mojibake).
    static const char kBom[] = "\xEF\xBB\xBF";
    std::fwrite(kBom, 1, 3, g_file);
    std::fflush(g_file);
    g_bytes = 3;
    return true;
}

void writeLocked(const std::string& text) {
    if (g_stdout) {
        std::fwrite(text.data(), 1, text.size(), stdout);
        std::fflush(stdout);
    }
    if (!g_file) return;
    if (g_bytes + text.size() > kLogMaxBytes) {
        // Cap a single run: rotate and continue in a fresh
        // file, noting it in both files' place.
        std::string path = g_path;
        if (openLocked(path)) {
            const char* note =
                "[muse-voice] log rotated (size cap); earlier "
                "lines are in muse-voice.prev.log\n";
            std::fwrite(note, 1, std::char_traits<char>::length(note),
                        g_file);
            g_bytes += std::char_traits<char>::length(note);
        }
        if (!g_file) return;
    }
    std::fwrite(text.data(), 1, text.size(), g_file);
    std::fflush(g_file);
    g_bytes += text.size();
}

}  // namespace

std::string rotatedLogPath(const std::string& path) {
    const std::string ext = ".log";
    if (path.size() > ext.size() &&
        path.compare(path.size() - ext.size(), ext.size(),
                     ext) == 0)
        return path.substr(0, path.size() - ext.size()) +
               ".prev.log";
    return path + ".prev";
}

bool initLogFileAt(const std::string& path) {
    std::lock_guard<std::mutex> lock(g_mutex);
    return openLocked(path);
}

bool initLogFile(const std::string& exeDir) {
    // a35 decision: keep the log next to the exe (unlike the
    // config, which moved to the per-user data folder). The
    // log's job is to be found and pasted into a bug report;
    // the extract folder the user just opened beats a hidden
    // AppData folder for that. The data folder is only the
    // fallback when the exe folder is not writable.
    std::string dir = exeDir.empty() ? "." : exeDir;
    if (initLogFileAt(joinPath(dir, "muse-voice.log")))
        return true;
    // Exe folder not writable (e.g. Program Files): per-user
    // app-data folder instead.
    std::string fallback = fallbackLogDir();
    if (!fallback.empty() && makeDirs(fallback))
        return initLogFileAt(joinPath(fallback, "muse-voice.log"));
    return false;
}

std::string logFilePath() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_path;
}

void closeLogFile() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_file) {
        std::fclose(g_file);
        g_file = nullptr;
    }
    g_path.clear();
    g_bytes = 0;
}

bool appendLogLine(const std::string& exeDir,
                   const std::string& line) {
    // Deliberately not initLogFile(): that rotates the
    // previous run's file away, which a refused duplicate
    // launch must not do to the running copy's log. Append
    // mode + one short line; the running copy flushes after
    // every line, so interleaving risk is negligible.
    auto appendTo = [&line](const std::string& path) {
#ifdef _WIN32
        std::FILE* f = _wfopen(widenUtf8(path).c_str(), L"ab");
#else
        std::FILE* f = std::fopen(path.c_str(), "ab");
#endif
        if (!f) return false;
        bool ok = std::fwrite(line.data(), 1, line.size(), f) ==
                  line.size();
        std::fclose(f);
        return ok;
    };
    std::string dir = exeDir.empty() ? "." : exeDir;
    if (appendTo(joinPath(dir, "muse-voice.log"))) return true;
    std::string fallback = fallbackLogDir();
    if (!fallback.empty() && makeDirs(fallback))
        return appendTo(joinPath(fallback, "muse-voice.log"));
    return false;
}

void setLogToStdout(bool enabled) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_stdout = enabled;
}

bool logToStdout() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_stdout;
}

void logPrintf(const char* fmt, ...) {
    std::string text;
    va_list ap;
    va_start(ap, fmt);
    va_list ap2;
    va_copy(ap2, ap);
    int n = std::vsnprintf(nullptr, 0, fmt, ap);
    va_end(ap);
    if (n >= 0) {
        std::vector<char> buf((size_t)n + 1);
        std::vsnprintf(buf.data(), buf.size(), fmt, ap2);
        text.assign(buf.data(), (size_t)n);
    }
    va_end(ap2);
    if (text.empty()) return;
    std::lock_guard<std::mutex> lock(g_mutex);
    writeLocked(text);
}

}  // namespace muse_voice
