#pragma once
#include <string>
#include "muse_voice/adapter.hpp"
#include "muse_voice/browser_adapter.hpp"
#include "muse_voice/chat_log.hpp"  // chat-log popup (a25)
#include "muse_voice/embedded_adapter.hpp"
#include "muse_voice/i18n.hpp"
#include "muse_voice/placement.hpp"
#include "muse_voice/state.hpp"  // TalkMode (a23)
#include "muse_voice/updater.hpp"

namespace muse_voice {

// a19: connection shown in the settings UI. Windows defaults to
// the embedded (WebView2) connection; other platforms, where
// embedded is unavailable, default to the external-browser (CDP)
// connection. An explicit adapter value in the config file always
// wins over this default.
const char* defaultAdapterForPlatform(bool windows);
const char* defaultAdapterName();  // for the platform built for
// b7: the embedded connection is Windows-only. A config
// naming it on another platform falls back to the
// external-browser connection instead of breaking; every
// other value passes through unchanged.
std::string normalizeAdapterForPlatform(
    const std::string& adapter, bool windows);

struct Config {
    // a17: display name of the connected Muse. Empty or "auto" =
    // detect it from the Muse web page, falling back to "Muse";
    // any other value is shown as-is (display_name in the config file).
    std::string displayName;
    // a21: UI language (language = en|ja). Also switchable from
    // the settings UI header; saved back automatically.
    Language language = Language::English;
    // a23: talk button behaviour (talk_mode = hold|toggle).
    // Also switchable from the settings UI; saved back
    // automatically. Default hold = classic push-to-talk.
    TalkMode talkMode = TalkMode::Hold;
    // b2: call-audio volume, 0-100 percent (call_volume_percent).
    // Applied to the page's call media elements by the probe;
    // 100 is the pre-b2 behaviour. Adjustable on the Call tab.
    int callVolumePercent = 100;
    // a25: chat-log popup above the wrist panel. Also
    // switchable from the settings UI; saved back automatically.
    bool chatLogEnabled = true;
    int chatLogSeconds = kChatLogSecondsDefault;
    // b3: maximum chat-log entries shown at once
    // (chat_log_max_visible = 3|5|8, default 3 = pre-b3).
    // Also switchable from the settings UI (Chat Log tab,
    // with a live preview); saved back automatically. An
    // expanded entry kept by chatLogKeepExpanded may still
    // exceed this temporarily, as before.
    int chatLogMaxVisible = 3;
    // a26: an expanded (full-text) log entry does not expire
    // while this is on (chat_log_keep_expanded, default true).
    bool chatLogKeepExpanded = true;
    // a43: chat-log text size (chat_log_font_size =
    // small|medium|large). Small is the pre-a43 size and
    // stays the default. Also switchable from the settings
    // UI (Chat Log tab, with a live preview); saved back
    // automatically.
    ChatLogFontSize chatLogFontSize = ChatLogFontSize::Small;
    // a44: chat-log popup size (chat_log_popup_size =
    // small|medium|large), independent of the text size.
    // Medium is the pre-a44 popup size and the default.
    // Also switchable from the settings UI (Chat Log tab,
    // with a live preview); saved back automatically.
    ChatLogPopupSize chatLogPopupSize = ChatLogPopupSize::Medium;
    // a48: chat-log placement. Docked = above the panel
    // (pre-a48). Separated = its own overlay following
    // chatLogFollowTarget ("left"|"right"|"hmd"), with its
    // own saved offset, optional avatar beside the bubbles
    // (chat_log_avatar_position = off|left|right, size
    // chat_log_avatar_size_percent 50..200, default 100;
    // the old chat_log_show_avatar boolean migrates), and
    // a controller-button full-text action.
    bool chatLogDocked = true;
    std::string chatLogFollowTarget = "left";
    ChatLogAvatarPosition chatLogAvatarPosition =
        ChatLogAvatarPosition::Off;
    int chatLogAvatarSizePercent = kChatLogAvatarSizeDefault;
    // b5: delayed follow for the separated log
    // (chat_log_lag_follow, default true; speed
    // chat_log_lag_speed 0..100, default 50). The
    // controller full-text action is always on since
    // b5 (its on/off setting was removed; unbind it in
    // SteamVR bindings to disable). An old
    // chat_log_expand_button line is ignored and
    // dropped on the next settings save.
    bool chatLogLagFollow = true;
    int chatLogLagSpeed = kChatLagSpeedDefault;
    // Chat switching (side chats): chat_switch_enabled,
    // chat_dock_visible, chat_dock_side=left|right,
    // chat_selected_id ("" = main chat). Default disabled,
    // which keeps the pre-feature behaviour exactly (the
    // adapters navigate to the plain base URL). Also
    // switchable from the settings UI; saved back
    // automatically.
    ChatSwitchSettings chatSwitch;
    // Bounded suspect-avatar acceptance (internal, saved
    // automatically): avatar_accepted_fp (hex fingerprint),
    // avatar_accepted_name, avatar_accepted_source. Lets a
    // Muse genuinely using the default / a low-colour
    // avatar settle across restarts instead of re-checking
    // forever; stops applying when name or source changes.
    std::string avatarAcceptedFp;
    std::string avatarAcceptedName;
    std::string avatarAcceptedSource;
    std::string adapter = defaultAdapterName();  // browser|embedded
    BrowserConfig browser;            // a8: CDP browser adapter
    EmbeddedConfig embedded;          // a14: WebView2 embedded
    // a15: GitHub Releases self-update. Disabled unless
    // update_repo ("owner/repo", public repo) is set; the app
    // itself needs no GitHub account or token.
    UpdateConfig update;
    // a47: controller button input is SteamVR Input actions
    // only; the legacy polling mode was removed. Old
    // input_mode / button_input_mode config lines are ignored
    // (and dropped on the next settings save).
    HotkeyConfig hotkeys;
    // a47: what the overlay window follows:
    // "left" | "right" (controller) | "hmd". Stored as
    // panel_follow; the old hand = left|right line is still
    // read (and still written, holding the last hand used,
    // so older builds keep working).
    std::string followTarget = "left";
    std::string hand = "left";  // last hand: left|right
    // b4: while following a hand, hide the panel unless
    // the HMD is on its front side and looking at it
    // (panel_hide_when_not_looking, default false = the
    // pre-b4 always-shown behaviour). Sensitivity 0..100
    // widens the look angles (panel_look_sensitivity,
    // default 50). The settings rows only appear while
    // hand-following; HMD following ignores both.
    bool panelHideWhenNotLooking = false;
    int panelLookSensitivity = kPanelLookSensitivityDefault;
    // a43: default wrist-panel width 0.32 -> 0.20 m (the size
    // the owner actually uses). A saved panel_width_meters
    // still wins; placement reset also returns to 0.20.
    float panelWidthMeters = 0.20f;
    // Panel offset/tilt relative to the controller (tune on device).
    // a23: default raised (offsetY 0.04 -> 0.09) so the panel
    // clears the controller instead of overlapping it. A saved
    // wrist offset (below) or explicit offset_* lines in the
    // config file still win over this default; RESET returns
    // to this raised default.
    float offsetX = 0.0f, offsetY = 0.09f, offsetZ = 0.02f;
    float tiltDegrees = -55.0f;       // rotation about controller X axis
    bool startVisible = true;
    // a47: the app's own laser pointer is always on (the
    // own_laser on/off setting was removed; an old own_laser
    // line is ignored and dropped on save). SteamVR
    // laser-mouse mode is never requested for the panel/chat
    // strip: that mode gated the conversation buttons while
    // aiming (the a40 finding).
    // a41: own-laser ray angle (laser_pitch_degrees /
    // laser_yaw_degrees). Defaults match SteamVR's laser
    // (pitched down from the controller axis; see
    // placement.hpp). Adjustable in the settings UI.
    float laserPitchDegrees = kLaserPitchDefaultDegrees;
    float laserYawDegrees = kLaserYawDefaultDegrees;
    // Windows PC only (a8): show the dashboard settings UI in a
    // desktop window too. The Steam Frame standalone build has
    // no desktop window; see src/desktop_window.* (Win32-only).
    bool desktopSettingsWindow = true;
    // Saved wrist offset restored at startup: where the panel sits
    // relative to the controller, as last set by grabbing/dropping it
    // (written automatically; see saveOffsetToConfig). When absent,
    // offsetX/Y/Z + tiltDegrees above define the default offset.
    bool hasSavedOffset = false;
    Transform savedOffset = Transform::identity();
    // Per-hand wrist offsets (wrist_left_offset_* /
    // wrist_right_offset_*): left and right wrists keep
    // separate panel positions. The legacy shared
    // wrist_offset_* above migrates to both hands as the
    // initial value when no per-hand keys exist, and is
    // still written (last hand used) for older builds.
    bool hasSavedOffsetLeft = false;
    Transform savedOffsetLeft = Transform::identity();
    bool hasSavedOffsetRight = false;
    Transform savedOffsetRight = Transform::identity();
    // a47: same, for HMD following (hmd_offset_*). Hand and
    // HMD offsets are kept separately: a wrist offset applied
    // to the HMD would put the panel inside the user's face.
    bool hasSavedHmdOffset = false;
    Transform savedHmdOffset = Transform::identity();
    // a48: separated chat-log offsets (hand / HMD kept
    // apart, like the panel's).
    bool hasSavedChatOffset = false;
    Transform savedChatOffset = Transform::identity();
    bool hasSavedChatHmdOffset = false;
    Transform savedChatHmdOffset = Transform::identity();
};

// b2: call volume bounds/step shared by UI, config clamp
// and tests (Call tab -/+ buttons step by 5).
constexpr int kCallVolumeMin = 0;
constexpr int kCallVolumeMax = 100;
constexpr int kCallVolumeStep = 5;
int clampCallVolumePercent(int percent);

// b3: snap a chat-log max-visible value to the offered
// 3 / 5 / 8 choices (anything below 5 -> 3, 5..7 -> 5,
// 8 or more -> 8), so hand-edited config values land on
// a supported choice instead of an arbitrary count.
int snapChatLogMaxVisible(int count);

// Loads a simple key=value config file. Missing file => defaults.
// Returns false only on a malformed hotkey value (message in `error`).
bool loadConfig(const std::string& path, Config& cfg, std::string& error);
Config defaultConfig();

// The default wrist offset implied by offsetX/Y/Z + tiltDegrees.
Transform defaultWristOffset(const Config& cfg);
// a47: default panel offset relative to the HMD: in front
// of and below the eyes, tilted up toward them.
Transform defaultHmdOffset();
// Default offset for a follow target ("hmd" or a hand).
Transform defaultFollowOffset(const Config& cfg,
                              const std::string& followTarget);
// a48: default separated chat-log offset for a follow
// target: above the wrist (hand) or in front of the eyes
// (HMD), roughly where the docked strip used to sit.
Transform defaultChatFollowOffset(const Config& cfg,
                                  const std::string& followTarget);

// Persist the wrist offset into the config file, preserving all other
// lines. Creates the file if it does not exist.
// Returns false if the file cannot be written.
bool saveOffsetToConfig(const std::string& path, const Transform& offset,
                        bool hmd = false);
// Per-target form: "left" / "right" write that hand's
// wrist_<hand>_offset_* keys (plus the legacy shared
// wrist_offset_* for older builds); "hmd" writes
// hmd_offset_*.
bool saveOffsetToConfig(const std::string& path,
                        const Transform& offset,
                        const std::string& followTarget);
// Saved offset for a follow target, when one exists.
bool savedOffsetForTarget(const Config& cfg,
                          const std::string& followTarget,
                          Transform& out);
// a48: same for the separated chat log
// (chat_offset_* / chat_hmd_offset_* keys).
bool saveChatOffsetToConfig(const std::string& path,
                            const Transform& offset, bool hmd);

// Persist dashboard-editable settings (language, talk mode,
// volume, chat-log, adapter/browser kind, follow target, panel
// size/visibility, laser angle, desktop window) the same way,
// preserving other lines. Other config-file-only keys are not
// rewritten; removed keys are dropped.
bool saveSettingsToConfig(const std::string& path, const Config& cfg);

}  // namespace muse_voice
