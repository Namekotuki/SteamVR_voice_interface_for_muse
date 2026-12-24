#include "kleia/naming.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

namespace kleia {
namespace fs = std::filesystem;
namespace {

std::string lowerCopy(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return s;
}

bool dirHasContent(const fs::path& dir) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return false;
    return fs::directory_iterator(dir, ec) != fs::directory_iterator();
}

}  // namespace

bool shouldForwardLegacyExe(const std::string& exeFileNameOnly,
                            bool renamedSiblingExists) {
    if (!renamedSiblingExists) return false;
    // Windows file names are case-insensitive; compare lowered
    // everywhere so a renamed-by-hand copy still forwards.
    return lowerCopy(exeFileNameOnly) == legacyExeFileName();
}

ResolvedConfigPath resolveConfigPath(const std::string& exeDir,
                                     const std::string& cwdDir) {
    std::error_code ec;
    const std::string dirs[2] = {exeDir, cwdDir};
    for (const std::string& dir : dirs) {
        if (dir.empty()) continue;
        fs::path current = fs::path(dir) / configFileName();
        if (fs::is_regular_file(current, ec))
            return {current.string(), ""};
        fs::path legacy = fs::path(dir) / legacyConfigFileName();
        if (fs::is_regular_file(legacy, ec)) {
            // Copy (not move): the legacy file stays as a
            // fallback and keeps a downgrade to a17 configured.
            // From now on saves go to the new file.
            if (fs::copy_file(legacy, current, ec)) {
                std::printf(
                    "[kleia][config] migrated %s -> %s (legacy file "
                    "kept; edit the new file from now on)\n",
                    legacy.string().c_str(), current.string().c_str());
                return {current.string(), legacy.string()};
            }
            std::printf(
                "[kleia][config] could not copy %s to %s (%s); "
                "using the legacy config file for this run\n",
                legacy.string().c_str(), current.string().c_str(),
                ec.message().c_str());
            return {legacy.string(), ""};
        }
    }
    // No config anywhere: defaults now, created next to the exe
    // on first save.
    if (!exeDir.empty())
        return {(fs::path(exeDir) / configFileName()).string(), ""};
    return {configFileName(), ""};
}

std::string migrateAppDataBaseDir(const std::string& newDir,
                                  const std::string& legacyDir) {
    std::error_code ec;
    if (dirHasContent(newDir)) return newDir;  // already migrated
    if (!dirHasContent(legacyDir)) return newDir;
    // An empty new folder (created by a stray earlier run) must
    // not block the move, or the signed-in profile is orphaned.
    if (fs::is_directory(newDir, ec)) fs::remove(newDir, ec);
    fs::path parent = fs::path(newDir).parent_path();
    if (!parent.empty()) fs::create_directories(parent, ec);
    ec.clear();
    fs::rename(legacyDir, newDir, ec);
    if (!ec) {
        std::printf("[kleia] migrated profile folder %s -> %s\n",
                    legacyDir.c_str(), newDir.c_str());
        return newDir;
    }
    // Locked (browser from the old build still running) or a
    // cross-device folder: keep using the legacy folder so the
    // sign-in survives; the move is retried on the next start.
    std::printf(
        "[kleia] profile folder %s could not move to %s (%s); "
        "using the legacy folder for this run\n",
        legacyDir.c_str(), newDir.c_str(), ec.message().c_str());
    return legacyDir;
}

std::string appDataBaseDir() {
#ifdef _WIN32
    const char* local = std::getenv("LOCALAPPDATA");
    fs::path base = (local && *local) ? fs::path(local) : fs::path(".");
    return migrateAppDataBaseDir(
        (base / "SteamVRVoiceInterfaceForMuse").string(),
        (base / "KleiaVROverlay").string());
#else
    const char* xdg = std::getenv("XDG_DATA_HOME");
    const char* home = std::getenv("HOME");
    fs::path base;
    if (xdg && *xdg)
        base = fs::path(xdg);
    else if (home && *home)
        base = fs::path(home) / ".local" / "share";
    else
        base = fs::path(".");
    return migrateAppDataBaseDir((base / appBaseName()).string(),
                                 (base / legacyBaseName()).string());
#endif
}

}  // namespace kleia
