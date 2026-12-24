#include "kleia/config.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <vector>

namespace kleia {

const char* defaultAdapterForPlatform(bool windows) {
    return windows ? "embedded" : "browser";
}

const char* defaultAdapterName() {
#ifdef _WIN32
    return defaultAdapterForPlatform(true);
#else
    return defaultAdapterForPlatform(false);
#endif
}

Config defaultConfig() {
    Config c;
    parseHotkey("ctrl+shift+k", c.hotkeys.talk);
    parseHotkey("ctrl+shift+j", c.hotkeys.toggleConversation);
    parseHotkey("ctrl+shift+m", c.hotkeys.toggleMute);
    return c;
}

static std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

bool loadConfig(const std::string& path, Config& cfg, std::string& error) {
    cfg = defaultConfig();
    std::ifstream in(path);
    if (!in) return true;  // missing file => defaults
    std::string line;
    int lineno = 0;
    while (std::getline(in, line)) {
        ++lineno;
        std::string t = trim(line);
        if (t.empty() || t[0] == '#' || t[0] == ';') continue;
        size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        std::string key = trim(t.substr(0, eq));
        std::string val = trim(t.substr(eq + 1));
        auto hotkey = [&](Hotkey& hk) {
            if (!parseHotkey(val, hk)) {
                error = path + ":" + std::to_string(lineno) +
                        ": invalid hotkey '" + val + "'";
                return false;
            }
            return true;
        };
        if (key == "display_name") cfg.displayName = val;
        else if (key == "adapter") cfg.adapter = val;
        // a7: the config key was renamed from input_mode to
        // button_input_mode. a5 defaulted to legacy polling, which
        // never delivered buttons on Steam Frame (RAW stayed OFF),
        // and an a5 config carried "input_mode = legacy" into
        // a6, silently keeping the broken mode. The old key is
        // therefore ignored on purpose; only an explicit new key
        // (written by the dashboard toggle) selects legacy.
        else if (key == "input_mode")
            std::printf("[kleia][config] ignoring legacy "
                        "'input_mode = %s' (a7 migration; using "
                        "actionset unless button_input_mode is "
                        "set)\n", val.c_str());
        else if (key == "button_input_mode") cfg.inputMode = val;
        else if (key == "talk_hotkey") { if (!hotkey(cfg.hotkeys.talk)) return false; }
        else if (key == "toggle_conversation_hotkey") { if (!hotkey(cfg.hotkeys.toggleConversation)) return false; }
        else if (key == "toggle_mute_hotkey") { if (!hotkey(cfg.hotkeys.toggleMute)) return false; }
        // a8 browser adapter (CDP). Selectors/patterns let a Muse
        // web redesign be fixed in config without recompiling.
        else if (key == "browser_url") cfg.browser.url = val;
        // a10: Chromium-family selection. browser_path (a8/a9) is
        // kept as an alias of browser_executable.
        else if (key == "browser_kind") cfg.browser.kind = val;
        else if (key == "browser_executable")
            cfg.browser.executable = val;
        else if (key == "browser_path") cfg.browser.browserPath = val;
        else if (key == "browser_extra_args")
            cfg.browser.extraArgs = val;
        else if (key == "browser_profile_dir") cfg.browser.profileDir = val;
        else if (key == "browser_debug_port")
            cfg.browser.debugPort = std::stoi(val);
        else if (key == "browser_auto_launch")
            cfg.browser.autoLaunch = (val == "true" || val == "1");
        // a11 recovery budget / cooldown between relaunches.
        else if (key == "browser_max_launch_attempts")
            cfg.browser.maxLaunchAttempts = std::stoi(val);
        else if (key == "browser_relaunch_cooldown_seconds")
            cfg.browser.relaunchCooldownSeconds = std::stoi(val);
        else if (key == "browser_ptt_mode") cfg.browser.pttMode = val;
        // a13: PTT mode starts a fresh call muted (default true).
        else if (key == "browser_start_muted")
            cfg.browser.startMuted = (val == "true" || val == "1");
        // a9: probe cadence; login wait polls slowly (min 5s) so
        // the sign-in form is left alone while typing.
        else if (key == "browser_poll_seconds")
            cfg.browser.pollSeconds = std::stoi(val);
        else if (key == "browser_login_poll_seconds")
            cfg.browser.loginPollSeconds = std::stoi(val);
        else if (key == "browser_login_selector")
            cfg.browser.loginSelector = val;
        else if (key == "browser_start_selector")
            cfg.browser.startSelector = val;
        else if (key == "browser_end_selector")
            cfg.browser.endSelector = val;
        else if (key == "browser_mute_selector")
            cfg.browser.muteSelector = val;
        else if (key == "browser_unmute_selector")
            cfg.browser.unmuteSelector = val;
        else if (key == "browser_caption_selector")
            cfg.browser.captionSelector = val;
        // a17: Muse display-name detection on the page.
        else if (key == "browser_name_selector")
            cfg.browser.nameSelector = val;
        else if (key == "browser_detect_name")
            cfg.browser.detectName = (val == "true" || val == "1");
        else if (key == "browser_start_patterns")
            cfg.browser.startPatterns = val;
        else if (key == "browser_end_patterns")
            cfg.browser.endPatterns = val;
        else if (key == "browser_mute_patterns")
            cfg.browser.mutePatterns = val;
        else if (key == "browser_unmute_patterns")
            cfg.browser.unmutePatterns = val;
        // a14 embedded (WebView2) adapter. Page control reuses
        // the browser_* selectors/patterns above: the same
        // in-page JS clicks the Muse web UI buttons (including
        // its mute button; the OS microphone is never touched).
        else if (key == "embedded_profile_dir")
            cfg.embedded.profileDir = val;
        else if (key == "embedded_show_window")
            cfg.embedded.showWindow = (val == "true" || val == "1");
        else if (key == "embedded_mic_permission")
            cfg.embedded.micPermission = val;
        // a15 GitHub Releases self-update. Since a16 the default
        // repo is the official public repository; "off"/"none"/
        // empty disables it completely: no network access.
        else if (key == "update_repo")
            cfg.update.repo =
                (val == "off" || val == "none") ? "" : val;
        else if (key == "update_check_on_start")
            cfg.update.checkOnStart = (val == "true" || val == "1");
        else if (key == "update_auto_download")
            cfg.update.autoDownload = (val == "true" || val == "1");
        else if (key == "update_asset_pattern") {
            // a18 zip rename: a config copied from an old example
            // still names the legacy zip. That exact value was
            // the old default, so upgrade it; any other pattern
            // is the user's own and stays untouched.
            if (val == legacyAssetPattern()) {
                cfg.update.assetPattern = defaultAssetPattern();
                std::printf("[kleia][config] update_asset_pattern "
                            "upgraded to %s (a18 rename)\n",
                            defaultAssetPattern());
            } else {
                cfg.update.assetPattern = val;
            }
        }
        else if (key == "hand") cfg.hand = val;
        else if (key == "panel_width_meters") cfg.panelWidthMeters = std::stof(val);
        else if (key == "offset_x") cfg.offsetX = std::stof(val);
        else if (key == "offset_y") cfg.offsetY = std::stof(val);
        else if (key == "offset_z") cfg.offsetZ = std::stof(val);
        else if (key == "tilt_degrees") cfg.tiltDegrees = std::stof(val);
        else if (key == "start_visible") cfg.startVisible = (val == "true" || val == "1");
        else if (key == "desktop_settings_window")
            cfg.desktopSettingsWindow = (val == "true" || val == "1");
        else if (key == "wrist_offset_pos_x") { cfg.savedOffset.position.x = std::stof(val); cfg.hasSavedOffset = true; }
        else if (key == "wrist_offset_pos_y") cfg.savedOffset.position.y = std::stof(val);
        else if (key == "wrist_offset_pos_z") cfg.savedOffset.position.z = std::stof(val);
        else if (key == "wrist_offset_quat_x") cfg.savedOffset.rotation.x = std::stof(val);
        else if (key == "wrist_offset_quat_y") cfg.savedOffset.rotation.y = std::stof(val);
        else if (key == "wrist_offset_quat_z") cfg.savedOffset.rotation.z = std::stof(val);
        else if (key == "wrist_offset_quat_w") cfg.savedOffset.rotation.w = std::stof(val);
        else std::printf("[kleia][config] ignoring unknown key '%s'\n", key.c_str());
    }
    cfg.savedOffset.rotation = cfg.savedOffset.rotation.normalized();
    return true;
}

Transform defaultWristOffset(const Config& cfg) {
    float half = cfg.tiltDegrees * 3.14159265f / 360.0f;
    Transform t;
    t.position = {cfg.offsetX, cfg.offsetY, cfg.offsetZ};
    t.rotation = Quat{std::sin(half), 0, 0, std::cos(half)}.normalized();
    return t;
}

static std::string fmtFloat(float v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.6f", (double)v);
    return std::string(buf);
}

// Replace the given keys in place (preserving all other lines,
// including comments), append any that were missing, create the
// file if needed.
static bool saveKeyValues(const std::string& path,
                          std::map<std::string, std::string> kv) {
    // Read existing lines, replace our keys in place, append the rest.
    std::vector<std::string> lines;
    {
        std::ifstream in(path);
        std::string line;
        while (std::getline(in, line)) lines.push_back(line);
    }
    for (std::string& line : lines) {
        std::string t = trim(line);
        size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        std::string key = trim(t.substr(0, eq));
        auto it = kv.find(key);
        if (it != kv.end()) {
            line = key + " = " + it->second;
            kv.erase(it);
        }
    }
    if (!kv.empty() && lines.empty())
        lines.push_back("# SteamVR Voice Interface for Muse config "
                            "(saved automatically)");
    for (const auto& [key, val] : kv) lines.push_back(key + " = " + val);

    std::ofstream out(path, std::ios::trunc);
    if (!out) return false;
    for (const std::string& line : lines) out << line << "\n";
    return out.good();
}

bool saveOffsetToConfig(const std::string& path, const Transform& offset) {
    return saveKeyValues(path,
                         {{"wrist_offset_pos_x", fmtFloat(offset.position.x)},
                          {"wrist_offset_pos_y", fmtFloat(offset.position.y)},
                          {"wrist_offset_pos_z", fmtFloat(offset.position.z)},
                          {"wrist_offset_quat_x", fmtFloat(offset.rotation.x)},
                          {"wrist_offset_quat_y", fmtFloat(offset.rotation.y)},
                          {"wrist_offset_quat_z", fmtFloat(offset.rotation.z)},
                          {"wrist_offset_quat_w", fmtFloat(offset.rotation.w)}});
}

bool saveSettingsToConfig(const std::string& path, const Config& cfg) {
    return saveKeyValues(path,
                         {{"adapter", cfg.adapter},
                          {"browser_kind", cfg.browser.kind},
                          {"button_input_mode", cfg.inputMode},
                          {"hand", cfg.hand},
                          {"panel_width_meters", fmtFloat(cfg.panelWidthMeters)},
                          {"start_visible", cfg.startVisible ? "true" : "false"},
                          {"desktop_settings_window",
                           cfg.desktopSettingsWindow ? "true" : "false"}});
}

}  // namespace kleia
