#pragma once
#include <string>
#include "muse_voice/adapter.hpp"
#include "muse_voice/browser_adapter.hpp"
#include "muse_voice/embedded_adapter.hpp"
#include "muse_voice/placement.hpp"
#include "muse_voice/updater.hpp"

namespace muse_voice {

// a19: connection shown in the settings UI. Windows defaults to
// the embedded (WebView2) connection; other platforms, where
// embedded is unavailable, default to the external-browser (CDP)
// connection. An explicit adapter value in the config file always
// wins over this default.
const char* defaultAdapterForPlatform(bool windows);
const char* defaultAdapterName();  // for the platform built for

struct Config {
    // a17: display name of the connected Muse. Empty or "auto" =
    // detect it from the Muse web page, falling back to "Muse";
    // any other value is shown as-is (display_name in the config file).
    std::string displayName;
    std::string adapter = defaultAdapterName();  // browser|embedded
    BrowserConfig browser;            // a8: CDP browser adapter
    EmbeddedConfig embedded;          // a14: WebView2 embedded
    // a15: GitHub Releases self-update. Disabled unless
    // update_repo ("owner/repo", public repo) is set; the app
    // itself needs no GitHub account or token.
    UpdateConfig update;
    // Controller button input: "legacy" polls raw button state and
    // never consumes it (game keeps its buttons; default since a5).
    // "actionset" uses SteamVR Input actions at overlay-global
    // priority (rebindable, but bound buttons are taken from the
    // game). Switching needs an app restart: legacy state stops
    // being delivered once an action manifest is set.
    std::string inputMode = "actionset";  // "legacy" | "actionset"
    HotkeyConfig hotkeys;
    std::string hand = "left";        // wrist the panel follows: left|right
    float panelWidthMeters = 0.32f;
    // Panel offset/tilt relative to the controller (tune on device).
    float offsetX = 0.0f, offsetY = 0.04f, offsetZ = 0.02f;
    float tiltDegrees = -55.0f;       // rotation about controller X axis
    bool startVisible = true;
    // Windows PC only (a8): show the dashboard settings UI in a
    // desktop window too. Omitted in a future Steam Frame
    // standalone build; see src/desktop_window.* (Win32-only).
    bool desktopSettingsWindow = true;
    // Saved wrist offset restored at startup: where the panel sits
    // relative to the controller, as last set by grabbing/dropping it
    // (written automatically; see saveOffsetToConfig). When absent,
    // offsetX/Y/Z + tiltDegrees above define the default offset.
    bool hasSavedOffset = false;
    Transform savedOffset = Transform::identity();
};

// Loads a simple key=value config file. Missing file => defaults.
// Returns false only on a malformed hotkey value (message in `error`).
bool loadConfig(const std::string& path, Config& cfg, std::string& error);
Config defaultConfig();

// The default wrist offset implied by offsetX/Y/Z + tiltDegrees.
Transform defaultWristOffset(const Config& cfg);

// Persist the wrist offset into the config file, preserving all other
// lines. Creates the file if it does not exist.
// Returns false if the file cannot be written.
bool saveOffsetToConfig(const std::string& path, const Transform& offset);

// Persist dashboard-editable settings (adapter, hand, panel width,
// wrist panel visibility) the same way, preserving other lines.
// Other config-file-only keys are not rewritten.
bool saveSettingsToConfig(const std::string& path, const Config& cfg);

}  // namespace muse_voice
