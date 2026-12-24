#include "muse_voice/naming.hpp"

#include <cstdlib>
#include <filesystem>

namespace muse_voice {
namespace fs = std::filesystem;

ResolvedConfigPath resolveConfigPath(const std::string& exeDir,
                                     const std::string& cwdDir) {
    std::error_code ec;
    const std::string dirs[2] = {exeDir, cwdDir};
    for (const std::string& dir : dirs) {
        if (dir.empty()) continue;
        fs::path candidate = fs::path(dir) / configFileName();
        if (fs::is_regular_file(candidate, ec))
            return {candidate.string()};
    }
    if (!exeDir.empty())
        return {(fs::path(exeDir) / configFileName()).string()};
    return {configFileName()};
}

std::string appDataBaseDir() {
#ifdef _WIN32
    const char* local = std::getenv("LOCALAPPDATA");
    fs::path base = (local && *local) ? fs::path(local) : fs::path(".");
    return (base / "SteamVRVoiceInterfaceForMuse").string();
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
    return (base / appBaseName()).string();
#endif
}

}  // namespace muse_voice
