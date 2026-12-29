#include "muse_voice/config.hpp"
#include "muse_voice/browser_launch.hpp"  // normalizeBrowserKind (a47)
#include "muse_voice/log.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace muse_voice {

int clampCallVolumePercent(int percent) {
    return std::clamp(percent, kCallVolumeMin, kCallVolumeMax);
}

int snapChatLogMaxVisible(int count) {
    // b3: only 3 / 5 / 8 are offered (see config.hpp).
    if (count >= 8) return 8;
    if (count >= 5) return 5;
    return 3;
}
namespace {

// a35: the config now lives under %LOCALAPPDATA%, whose path
// is a UTF-8 string here; the ANSI file APIs would mangle
// non-ASCII user names (the a32 profile-path bug), so open
// through wide paths on Windows.
#ifdef _WIN32
std::filesystem::path fsPath(const std::string& utf8) {
    if (utf8.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(),
                                (int)utf8.size(), nullptr, 0);
    if (n <= 0) return std::filesystem::path(utf8);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(),
                        (int)utf8.size(), w.data(), n);
    return std::filesystem::path(w);
}
#else
std::filesystem::path fsPath(const std::string& utf8) {
    return std::filesystem::path(utf8);
}
#endif

std::ifstream openConfigIn(const std::string& path) {
    return std::ifstream(fsPath(path));
}

}  // namespace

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

std::string normalizeAdapterForPlatform(
    const std::string& adapter, bool windows) {
    if (!windows && adapter == "embedded") return "browser";
    return adapter;
}

Config defaultConfig() {
    Config c;
    parseHotkey("ctrl+shift+k", c.hotkeys.talk);
    parseHotkey("ctrl+shift+j", c.hotkeys.toggleConversation);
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
    // New avatar-position key wins over the old boolean
    // wherever each appears in the file.
    bool sawAvatarPosition = false;
    std::ifstream in = openConfigIn(path);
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
        else if (key == "language") cfg.language = parseLanguage(val);
        else if (key == "talk_mode") cfg.talkMode = parseTalkMode(val);
        // b2: call-audio volume 0-100 (default 100). A
        // malformed value keeps the default instead of
        // failing the whole config load.
        else if (key == "call_volume_percent") {
            try {
                cfg.callVolumePercent =
                    clampCallVolumePercent(std::stoi(val));
            } catch (...) {
            }
        }
        else if (key == "chat_log_enabled")
            cfg.chatLogEnabled = (val == "true" || val == "1");
        else if (key == "chat_log_seconds")
            cfg.chatLogSeconds = clampChatLogSeconds(std::stoi(val));
        // b3: max entries shown at once (3|5|8, default 3).
        // A malformed value keeps the default; old config
        // files without the key load unchanged.
        else if (key == "chat_log_max_visible") {
            try {
                cfg.chatLogMaxVisible =
                    snapChatLogMaxVisible(std::stoi(val));
            } catch (...) {
            }
        }
        else if (key == "chat_log_keep_expanded")
            cfg.chatLogKeepExpanded = (val == "true" || val == "1");
        else if (key == "chat_log_font_size")
            cfg.chatLogFontSize = parseChatLogFontSize(val);
        else if (key == "chat_log_popup_size")
            cfg.chatLogPopupSize = parseChatLogPopupSize(val);
        // a48: chat-log placement (docked / separated).
        else if (key == "chat_log_docked")
            cfg.chatLogDocked = (val == "true" || val == "1");
        else if (key == "chat_log_follow") {
            if (val == "left" || val == "right" || val == "hmd")
                cfg.chatLogFollowTarget = val;
        }
        else if (key == "chat_log_avatar_position") {
            sawAvatarPosition = true;
            cfg.chatLogAvatarPosition =
                parseChatLogAvatarPosition(val);
        }
        // Migration: pre-position configs carry only the
        // boolean (true showed the avatar at the left).
        else if (key == "chat_log_show_avatar") {
            if (!sawAvatarPosition)
                cfg.chatLogAvatarPosition =
                    (val == "true" || val == "1")
                        ? ChatLogAvatarPosition::Left
                        : ChatLogAvatarPosition::Off;
        }
        else if (key == "chat_log_avatar_size_percent") {
            try {
                cfg.chatLogAvatarSizePercent =
                    clampChatLogAvatarSizePercent(
                        std::stoi(val));
            } catch (...) {
            }
        }
        // b5: the full-text button is always on; the old
        // on/off key is ignored (dropped on save).
        else if (key == "chat_log_expand_button")
            logPrintf("[muse-voice][config] ignoring removed "
                      "'chat_log_expand_button = %s' (b5: "
                      "always on)\n",
                      val.c_str());
        else if (key == "chat_log_lag_follow")
            cfg.chatLogLagFollow = (val == "true" || val == "1");
        else if (key == "chat_log_lag_speed") {
            try {
                cfg.chatLogLagSpeed =
                    clampChatLagSpeed(std::stoi(val));
            } catch (...) {
            }
        }
        // Chat switching (side chats). Default disabled =
        // pre-feature behaviour. An invalid selected id is
        // dropped to the main chat rather than reaching a
        // URL; a bad dock side keeps the default.
        else if (key == "chat_switch_enabled")
            cfg.chatSwitch.enabled = (val == "true" || val == "1");
        else if (key == "chat_dock_visible")
            cfg.chatSwitch.dockVisible =
                (val == "true" || val == "1");
        else if (key == "chat_dock_side") {
            if (val == "left") cfg.chatSwitch.dockRight = false;
            else if (val == "right")
                cfg.chatSwitch.dockRight = true;
        }
        else if (key.rfind("chat_known_", 0) == 0) {
            // Learned display name -> thread id (the web
            // sidebar rows carry no id in the DOM).
            std::string id = key.substr(11);
            if (validChatId(id) && !val.empty() &&
                cfg.chatSwitch.knownIds.size() < 100)
                cfg.chatSwitch.knownIds[val] = id;
        }
        else if (key == "avatar_accepted_fp")
            cfg.avatarAcceptedFp = val;
        else if (key == "avatar_accepted_name")
            cfg.avatarAcceptedName = val;
        else if (key == "avatar_accepted_source")
            cfg.avatarAcceptedSource = val;
        else if (key == "chat_selected_id") {
            if (val.empty() || validChatId(val))
                cfg.chatSwitch.selectedId = val;
            else
                logPrintf("[muse-voice][config] ignoring "
                          "invalid chat_selected_id '%s' "
                          "(main chat selected)\n",
                          val.c_str());
        }
        else if (key == "adapter") {
            // b7: embedded is Windows-only; elsewhere the
            // external browser takes over (see config.hpp).
#ifdef _WIN32
            cfg.adapter = normalizeAdapterForPlatform(val, true);
#else
            cfg.adapter = normalizeAdapterForPlatform(val, false);
            if (cfg.adapter != val)
                logPrintf("[muse-voice][config] adapter '%s' "
                          "is unavailable on this platform; "
                          "using '%s'\n",
                          val.c_str(), cfg.adapter.c_str());
#endif
        }
        // a47: legacy button input was removed; old
        // input_mode / button_input_mode lines are ignored
        // (action input is the only mode now) and dropped on
        // the next settings save.
        else if (key == "input_mode" ||
                 key == "button_input_mode")
            logPrintf("[muse-voice][config] ignoring removed "
                        "'%s = %s' (a47: action input only)\n",
                        key.c_str(), val.c_str());
        else if (key == "talk_hotkey") { if (!hotkey(cfg.hotkeys.talk)) return false; }
        else if (key == "toggle_conversation_hotkey") { if (!hotkey(cfg.hotkeys.toggleConversation)) return false; }
        // b1: the explicit mute operation was removed; an old
        // toggle_mute_hotkey line is ignored (and dropped on
        // the next settings save), never a load error.
        else if (key == "toggle_mute_hotkey")
            logPrintf("[muse-voice][config] ignoring removed "
                      "'%s = %s' (b1: no mute operation)\n",
                      key.c_str(), val.c_str());
        // a8 browser adapter (CDP). Selectors/patterns let a Muse
        // web redesign be fixed in config without recompiling.
        else if (key == "browser_url") cfg.browser.url = val;
        // a10: Chromium-family selection. browser_path (a8/a9) is
        // kept as an alias of browser_executable.
        else if (key == "browser_kind")
            // a47: Windows "chromium" leftovers fall back to
            // auto (the choice left the Windows UI).
#ifdef _WIN32
            cfg.browser.kind = normalizeBrowserKind(val, true);
#else
            cfg.browser.kind = normalizeBrowserKind(val, false);
#endif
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
        // a24: connected Muse's avatar image for the top-left
        // icon (fetched from the page; generic mark fallback).
        else if (key == "browser_avatar_selector")
            cfg.browser.avatarSelector = val;
        else if (key == "browser_detect_avatar")
            cfg.browser.detectAvatar = (val == "true" || val == "1");
        // a25: chat transcript reading for the popup.
        else if (key == "browser_chat_selector")
            cfg.browser.chatSelector = val;
        else if (key == "browser_detect_chat")
            cfg.browser.detectChat = (val == "true" || val == "1");
        // a48: element that means "Muse is typing /
        // generating" when set (exact); empty = heuristics.
        else if (key == "browser_thinking_selector")
            cfg.browser.thinkingSelector = val;
        // Chat switching: chat-list discovery selector
        // override (see BrowserConfig::chatListSelector).
        else if (key == "browser_chat_list_selector")
            cfg.browser.chatListSelector = val;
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
        // a32: software rendering by default (blank-window /
        // GPU-compositing workaround; see embedded_adapter.hpp).
        else if (key == "embedded_disable_gpu")
            cfg.embedded.disableGpu = (val == "true" || val == "1");
        // a38: embedded audio output mute (default false; the
        // webview is explicitly unmuted at startup).
        else if (key == "embedded_mute_audio")
            cfg.embedded.muteAudio = (val == "true" || val == "1");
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
        else if (key == "update_asset_pattern")
            cfg.update.assetPattern = val;
        else if (key == "hand") {
            // Pre-a47 key. Also accept hand = hmd.
            if (val == "hmd") cfg.followTarget = "hmd";
            else if (val == "left" || val == "right") {
                cfg.hand = val;
                if (cfg.followTarget != "hmd")
                    cfg.followTarget = val;
            }
        }
        else if (key == "panel_follow") {
            if (val == "left" || val == "right" ||
                val == "hmd") {
                cfg.followTarget = val;
                if (val != "hmd") cfg.hand = val;
            }
        }
        // b4: hide-when-not-looking (hand following only).
        // Malformed sensitivity keeps the default; old
        // config files without the keys load unchanged.
        else if (key == "panel_hide_when_not_looking")
            cfg.panelHideWhenNotLooking =
                (val == "true" || val == "1");
        else if (key == "panel_look_sensitivity") {
            try {
                cfg.panelLookSensitivity =
                    clampPanelLookSensitivity(std::stoi(val));
            } catch (...) {
            }
        }
        else if (key == "panel_width_meters") cfg.panelWidthMeters = std::stof(val);
        else if (key == "offset_x") cfg.offsetX = std::stof(val);
        else if (key == "offset_y") cfg.offsetY = std::stof(val);
        else if (key == "offset_z") cfg.offsetZ = std::stof(val);
        else if (key == "tilt_degrees") cfg.tiltDegrees = std::stof(val);
        else if (key == "start_visible") cfg.startVisible = (val == "true" || val == "1");
        // a47: the own laser is always on; an old own_laser
        // line is ignored (and dropped on save).
        else if (key == "own_laser")
            logPrintf("[muse-voice][config] ignoring removed "
                        "'own_laser = %s' (a47: own laser is "
                        "always on)\n",
                        val.c_str());
        // a41: own-laser ray angle (clamped to the UI range).
        else if (key == "laser_pitch_degrees")
            cfg.laserPitchDegrees = clampLaserPitch(std::stof(val));
        else if (key == "laser_yaw_degrees")
            cfg.laserYawDegrees = clampLaserYaw(std::stof(val));
        else if (key == "desktop_settings_window")
            cfg.desktopSettingsWindow = (val == "true" || val == "1");
        else if (key.rfind("wrist_offset_", 0) == 0 ||
                 key.rfind("wrist_left_offset_", 0) == 0 ||
                 key.rfind("wrist_right_offset_", 0) == 0) {
            // Shared legacy + per-hand wrist offsets.
            Transform* t = &cfg.savedOffset;
            bool* has = &cfg.hasSavedOffset;
            std::string field = key.substr(13);
            if (key.rfind("wrist_left_offset_", 0) == 0) {
                t = &cfg.savedOffsetLeft;
                has = &cfg.hasSavedOffsetLeft;
                field = key.substr(18);
            } else if (key.rfind("wrist_right_offset_", 0) == 0) {
                t = &cfg.savedOffsetRight;
                has = &cfg.hasSavedOffsetRight;
                field = key.substr(19);
            }
            float v = std::stof(val);
            if (field == "pos_x") { t->position.x = v; *has = true; }
            else if (field == "pos_y") t->position.y = v;
            else if (field == "pos_z") t->position.z = v;
            else if (field == "quat_x") t->rotation.x = v;
            else if (field == "quat_y") t->rotation.y = v;
            else if (field == "quat_z") t->rotation.z = v;
            else if (field == "quat_w") t->rotation.w = v;
        }
        else if (key == "hmd_offset_pos_x") { cfg.savedHmdOffset.position.x = std::stof(val); cfg.hasSavedHmdOffset = true; }
        else if (key == "hmd_offset_pos_y") cfg.savedHmdOffset.position.y = std::stof(val);
        else if (key == "hmd_offset_pos_z") cfg.savedHmdOffset.position.z = std::stof(val);
        else if (key == "hmd_offset_quat_x") cfg.savedHmdOffset.rotation.x = std::stof(val);
        else if (key == "hmd_offset_quat_y") cfg.savedHmdOffset.rotation.y = std::stof(val);
        else if (key == "hmd_offset_quat_z") cfg.savedHmdOffset.rotation.z = std::stof(val);
        else if (key == "hmd_offset_quat_w") cfg.savedHmdOffset.rotation.w = std::stof(val);
        else if (key == "chat_offset_pos_x") { cfg.savedChatOffset.position.x = std::stof(val); cfg.hasSavedChatOffset = true; }
        else if (key == "chat_offset_pos_y") cfg.savedChatOffset.position.y = std::stof(val);
        else if (key == "chat_offset_pos_z") cfg.savedChatOffset.position.z = std::stof(val);
        else if (key == "chat_offset_quat_x") cfg.savedChatOffset.rotation.x = std::stof(val);
        else if (key == "chat_offset_quat_y") cfg.savedChatOffset.rotation.y = std::stof(val);
        else if (key == "chat_offset_quat_z") cfg.savedChatOffset.rotation.z = std::stof(val);
        else if (key == "chat_offset_quat_w") cfg.savedChatOffset.rotation.w = std::stof(val);
        else if (key == "chat_hmd_offset_pos_x") { cfg.savedChatHmdOffset.position.x = std::stof(val); cfg.hasSavedChatHmdOffset = true; }
        else if (key == "chat_hmd_offset_pos_y") cfg.savedChatHmdOffset.position.y = std::stof(val);
        else if (key == "chat_hmd_offset_pos_z") cfg.savedChatHmdOffset.position.z = std::stof(val);
        else if (key == "chat_hmd_offset_quat_x") cfg.savedChatHmdOffset.rotation.x = std::stof(val);
        else if (key == "chat_hmd_offset_quat_y") cfg.savedChatHmdOffset.rotation.y = std::stof(val);
        else if (key == "chat_hmd_offset_quat_z") cfg.savedChatHmdOffset.rotation.z = std::stof(val);
        else if (key == "chat_hmd_offset_quat_w") cfg.savedChatHmdOffset.rotation.w = std::stof(val);
        else logPrintf("[muse-voice][config] ignoring unknown key '%s'\n", key.c_str());
    }
    cfg.savedOffset.rotation = cfg.savedOffset.rotation.normalized();
    cfg.savedOffsetLeft.rotation =
        cfg.savedOffsetLeft.rotation.normalized();
    cfg.savedOffsetRight.rotation =
        cfg.savedOffsetRight.rotation.normalized();
    // Migration: a legacy shared wrist offset seeds both
    // hands until each hand saves its own.
    if (cfg.hasSavedOffset && !cfg.hasSavedOffsetLeft) {
        cfg.savedOffsetLeft = cfg.savedOffset;
        cfg.hasSavedOffsetLeft = true;
    }
    if (cfg.hasSavedOffset && !cfg.hasSavedOffsetRight) {
        cfg.savedOffsetRight = cfg.savedOffset;
        cfg.hasSavedOffsetRight = true;
    }
    cfg.savedHmdOffset.rotation =
        cfg.savedHmdOffset.rotation.normalized();
    cfg.savedChatOffset.rotation =
        cfg.savedChatOffset.rotation.normalized();
    cfg.savedChatHmdOffset.rotation =
        cfg.savedChatHmdOffset.rotation.normalized();
    return true;
}

Transform defaultWristOffset(const Config& cfg) {
    float half = cfg.tiltDegrees * 3.14159265f / 360.0f;
    Transform t;
    t.position = {cfg.offsetX, cfg.offsetY, cfg.offsetZ};
    t.rotation = Quat{std::sin(half), 0, 0, std::cos(half)}.normalized();
    return t;
}

Transform defaultHmdOffset() {
    // 55 cm in front of the HMD, 18 cm below eye line,
    // tilted up 20 degrees toward the eyes. Adjustable in
    // the settings UI (Display+Input tab, position rows).
    float half = -20.0f * 3.14159265f / 360.0f;
    Transform t;
    t.position = {0.0f, -0.18f, -0.55f};
    t.rotation = Quat{std::sin(half), 0, 0, std::cos(half)}.normalized();
    return t;
}

Transform defaultFollowOffset(const Config& cfg,
                              const std::string& followTarget) {
    return followTarget == "hmd" ? defaultHmdOffset()
                                 : defaultWristOffset(cfg);
}

Transform defaultChatFollowOffset(const Config& cfg,
                                  const std::string& followTarget) {
    // The strip is anchored by its centre; bubbles stack
    // upward from its bottom edge. Hand: above the wrist
    // panel's default spot, same tilt. HMD: in front of
    // the eyes, slightly above centre, tilted up.
    Transform t;
    if (followTarget == "hmd") {
        float half = -20.0f * 3.14159265f / 360.0f;
        t.position = {0.0f, 0.02f, -0.55f};
        t.rotation =
            Quat{std::sin(half), 0, 0, std::cos(half)}.normalized();
        return t;
    }
    t = defaultWristOffset(cfg);
    t.position.y += 0.24f;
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
static bool saveKeyValues(
    const std::string& path,
    std::map<std::string, std::string> kv,
    const std::vector<std::string>& removeKeys = {}) {
    // Read existing lines, replace our keys in place, append the rest.
    std::vector<std::string> lines;
    {
        std::ifstream in = openConfigIn(path);
        std::string line;
        while (std::getline(in, line)) lines.push_back(line);
    }
    std::vector<std::string> kept;
    for (std::string& line : lines) {
        std::string t = trim(line);
        size_t eq = t.find('=');
        if (eq == std::string::npos) {
            kept.push_back(line);
            continue;
        }
        std::string key = trim(t.substr(0, eq));
        // a47: drop removed settings (input_mode /
        // button_input_mode / own_laser) on save.
        bool removed = false;
        for (const std::string& rk : removeKeys)
            if (key == rk) removed = true;
        if (removed) continue;
        kept.push_back(line);
        auto it = kv.find(key);
        if (it != kv.end()) {
            kept.back() = key + " = " + it->second;
            kv.erase(it);
        }
    }
    lines = kept;
    if (!kv.empty() && lines.empty())
        lines.push_back("# SteamVR Voice Interface for Muse config "
                            "(saved automatically)");
    for (const auto& [key, val] : kv) lines.push_back(key + " = " + val);

    // a35: the config folder (per-user data folder) may not
    // exist yet on first save.
    {
        std::error_code ec;
        std::filesystem::path parent = fsPath(path).parent_path();
        if (!parent.empty())
            std::filesystem::create_directories(parent, ec);
    }
    std::ofstream out(fsPath(path), std::ios::trunc);
    if (!out) return false;
    for (const std::string& line : lines) out << line << "\n";
    return out.good();
}

bool savedOffsetForTarget(const Config& cfg,
                          const std::string& followTarget,
                          Transform& out) {
    if (followTarget == "hmd") {
        if (!cfg.hasSavedHmdOffset) return false;
        out = cfg.savedHmdOffset;
        return true;
    }
    if (followTarget == "right") {
        if (cfg.hasSavedOffsetRight) {
            out = cfg.savedOffsetRight;
            return true;
        }
    } else if (cfg.hasSavedOffsetLeft) {
        out = cfg.savedOffsetLeft;
        return true;
    }
    if (cfg.hasSavedOffset) {
        out = cfg.savedOffset;
        return true;
    }
    return false;
}

bool saveOffsetToConfig(const std::string& path,
                        const Transform& offset,
                        const std::string& followTarget) {
    auto kv = [&](const std::string& p) {
        return std::map<std::string, std::string>{
            {p + "pos_x", fmtFloat(offset.position.x)},
            {p + "pos_y", fmtFloat(offset.position.y)},
            {p + "pos_z", fmtFloat(offset.position.z)},
            {p + "quat_x", fmtFloat(offset.rotation.x)},
            {p + "quat_y", fmtFloat(offset.rotation.y)},
            {p + "quat_z", fmtFloat(offset.rotation.z)},
            {p + "quat_w", fmtFloat(offset.rotation.w)}};
    };
    if (followTarget == "hmd")
        return saveKeyValues(path, kv("hmd_offset_"));
    // Per-hand keys, plus the legacy shared keys holding
    // the last hand used so older builds keep a position.
    auto entries = kv(followTarget == "right"
                          ? "wrist_right_offset_"
                          : "wrist_left_offset_");
    auto legacy = kv("wrist_offset_");
    entries.insert(legacy.begin(), legacy.end());
    return saveKeyValues(path, entries);
}

bool saveOffsetToConfig(const std::string& path,
                        const Transform& offset, bool hmd) {
    // std::string explicitly: a const char* would prefer
    // the bool overload and recurse forever.
    return saveOffsetToConfig(
        path, offset,
        std::string(hmd ? "hmd" : "left"));
}

bool saveChatOffsetToConfig(const std::string& path,
                            const Transform& offset, bool hmd) {
    std::string p = hmd ? "chat_hmd_offset_" : "chat_offset_";
    return saveKeyValues(
        path,
        {{p + "pos_x", fmtFloat(offset.position.x)},
         {p + "pos_y", fmtFloat(offset.position.y)},
         {p + "pos_z", fmtFloat(offset.position.z)},
         {p + "quat_x", fmtFloat(offset.rotation.x)},
         {p + "quat_y", fmtFloat(offset.rotation.y)},
         {p + "quat_z", fmtFloat(offset.rotation.z)},
         {p + "quat_w", fmtFloat(offset.rotation.w)}});
}

bool saveSettingsToConfig(const std::string& path, const Config& cfg) {
    std::map<std::string, std::string> kv{
                          {"language", languageCode(cfg.language)},
                          {"talk_mode", talkModeCode(cfg.talkMode)},
                          {"call_volume_percent",
                           std::to_string(clampCallVolumePercent(
                               cfg.callVolumePercent))},
                          {"chat_log_enabled",
                           cfg.chatLogEnabled ? "true" : "false"},
                          {"chat_log_seconds",
                           std::to_string(
                               clampChatLogSeconds(cfg.chatLogSeconds))},
                          {"chat_log_max_visible",
                           std::to_string(snapChatLogMaxVisible(
                               cfg.chatLogMaxVisible))},
                          {"chat_log_keep_expanded",
                           cfg.chatLogKeepExpanded ? "true" : "false"},
                          {"chat_log_font_size",
                           chatLogFontSizeCode(cfg.chatLogFontSize)},
                          {"chat_log_popup_size",
                           chatLogPopupSizeCode(cfg.chatLogPopupSize)},
                          {"chat_log_docked",
                           cfg.chatLogDocked ? "true" : "false"},
                          {"chat_log_follow",
                           cfg.chatLogFollowTarget},
                          {"chat_log_avatar_position",
                           chatLogAvatarPositionCode(
                               cfg.chatLogAvatarPosition)},
                          {"chat_log_avatar_size_percent",
                           std::to_string(
                               clampChatLogAvatarSizePercent(
                                   cfg.chatLogAvatarSizePercent))},
                          {"chat_log_lag_follow",
                           cfg.chatLogLagFollow ? "true" : "false"},
                          {"chat_log_lag_speed",
                           std::to_string(clampChatLagSpeed(
                               cfg.chatLogLagSpeed))},
                          {"chat_switch_enabled",
                           cfg.chatSwitch.enabled ? "true"
                                                  : "false"},
                          {"chat_dock_visible",
                           cfg.chatSwitch.dockVisible
                               ? "true"
                               : "false"},
                          {"chat_dock_side",
                           cfg.chatSwitch.dockRight ? "right"
                                                    : "left"},
                          {"chat_selected_id",
                           validChatId(cfg.chatSwitch.selectedId)
                               ? cfg.chatSwitch.selectedId
                               : ""},
                          {"adapter", cfg.adapter},
                          {"browser_kind", cfg.browser.kind},
                          {"panel_follow", cfg.followTarget},
                          // hand = last hand used (older-build
                          // compat); when following a hand it
                          // is that hand.
                          {"hand", cfg.followTarget == "hmd"
                                       ? cfg.hand
                                       : cfg.followTarget},
                          {"panel_hide_when_not_looking",
                           cfg.panelHideWhenNotLooking
                               ? "true"
                               : "false"},
                          {"panel_look_sensitivity",
                           std::to_string(
                               clampPanelLookSensitivity(
                                   cfg.panelLookSensitivity))},
                          {"panel_width_meters", fmtFloat(cfg.panelWidthMeters)},
                          {"start_visible", cfg.startVisible ? "true" : "false"},
                          {"laser_pitch_degrees",
                           fmtFloat(clampLaserPitch(
                               cfg.laserPitchDegrees))},
                          {"laser_yaw_degrees",
                           fmtFloat(clampLaserYaw(
                               cfg.laserYawDegrees))},
                          {"desktop_settings_window",
                           cfg.desktopSettingsWindow ? "true" : "false"}};
    for (const auto& [name, id] : cfg.chatSwitch.knownIds)
        if (validChatId(id) && !name.empty())
            kv["chat_known_" + id] = name;
    if (!cfg.avatarAcceptedFp.empty()) {
        kv["avatar_accepted_fp"] = cfg.avatarAcceptedFp;
        kv["avatar_accepted_name"] = cfg.avatarAcceptedName;
        kv["avatar_accepted_source"] =
            cfg.avatarAcceptedSource;
    }
    return saveKeyValues(
        path, kv,
        {"input_mode", "button_input_mode", "own_laser",
         "toggle_mute_hotkey", "chat_log_expand_button",
         "chat_log_show_avatar"});
}

}  // namespace muse_voice
