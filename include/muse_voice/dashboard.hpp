#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "muse_voice/panel.hpp"  // Panel::Rect
#include "muse_voice/state.hpp"

namespace muse_voice {

// SteamVR dashboard settings panel (a3).
//
// The wrist panel is for quick talk/mute actions; everything else
// (connection, hand, panel size, placement reset, diagnostics) lives in
// the SteamVR dashboard, opened with the system button, where the
// user always has laser input focus. That also gives a reliable way
// to operate the app while controller-button input outside the
// dashboard is being diagnosed (see InputDiagnostics below).
//
// Like Panel, this is pure CPU RGBA rendering: the same code feeds
// the dashboard overlay texture on device and a preview PNG
// headlessly, and render() only reports a change when pixels differ
// (re-uploading identical textures is what flickered in v0.2).

enum class DashboardButton {
    None,
    ToggleConversation,
    ToggleMute,
    // a19: only Browser / Embedded are shown in the UI. The two
    // values below stay for config-file-only connections; they
    // have no button and hitTest never returns them.
    AdapterLogging,
    AdapterHotkey,
    AdapterBrowser,  // a8: CDP-driven Muse web in a background browser
    AdapterEmbedded, // a14: WebView2 embedded Muse web (Windows)
    // a10: Chromium-family browser selection. Each kind has its own
    // dedicated profile, so switching kind needs a fresh sign-in.
    BrowserAuto,
    BrowserChromium,
    BrowserChrome,
    BrowserEdge,
    RelaunchBrowser,  // a11: manual browser recovery
    HandLeft,
    HandRight,
    PanelSizeDown,
    PanelSizeUp,
    ResetPlacement,
    ToggleWristPanel,  // show/hide the wrist panel
    ToggleAutoLaunch,  // start with SteamVR (app manifest auto-launch)
    ToggleGlobalInput,  // SteamVR global overlay input setting (a4)
    InputLegacy,        // raw button polling, game keeps buttons (a5)
    InputActionSet,     // SteamVR Input actions, rebindable (a5)
    ToggleDesktopWindow,  // Windows desktop settings window (a8)
    // a15: GitHub Releases self-update. One button whose action
    // follows the updater state: CHECK UPDATE -> DOWNLOAD ->
    // APPLY + RESTART. Disabled until update_repo is configured.
    UpdateAction
};

// Live view of whether controller-button input reaches the app.
// bActive=false while the laser is off the panel means SteamVR is
// not delivering the (overlay-global) action set, which is exactly
// the a2 problem this panel helps diagnose from inside the dashboard.
struct InputDiagnostics {
    bool talkActive = false, talkPressed = false;
    bool toggleActive = false, togglePressed = false;
    bool muteActive = false, mutePressed = false;
    // SteamVR developer setting "Enable global input from overlays".
    bool globalInputKnown = false;
    bool globalInputOn = false;
    bool dashboardVisible = false;
    std::string lastEvent = "NONE YET";  // e.g. "PUSH_TO_TALK PRESSED"
    int lastEventAgeSec = -1;  // seconds since lastEvent, -1 = none yet
    // Set when the user toggles the global-input setting from this UI:
    // SteamVR may only honour the change after an app restart, so the
    // diagnostics line says so until the next launch.
    bool globalInputJustChanged = false;
    // a5: active input mode and raw legacy buttons currently held,
    // e.g. "L:APP_MENU R:-", so the Frame controller's legacy
    // mapping can be identified on device.
    bool legacyMode = false;
    std::string rawPressed = "-";
    // a6 focus diagnostics: whether SteamVR laser-mouse mode is being
    // requested for the wrist panel (only while aiming at it), whether
    // the pointer ray currently intersects the panel, whether the app
    // is receiving system input at all, controller device indices and
    // the scene (game) process id (0 = no game).
    bool laserInteractive = false;
    bool aimingAtPanel = false;
    bool inputAvailable = false;
    int leftDevice = -1, rightDevice = -1;
    int scenePid = 0;
    bool operator==(const InputDiagnostics& o) const {
        return talkActive == o.talkActive && talkPressed == o.talkPressed &&
               toggleActive == o.toggleActive &&
               togglePressed == o.togglePressed &&
               muteActive == o.muteActive && mutePressed == o.mutePressed &&
               globalInputKnown == o.globalInputKnown &&
               globalInputOn == o.globalInputOn &&
               dashboardVisible == o.dashboardVisible &&
               lastEvent == o.lastEvent &&
               lastEventAgeSec == o.lastEventAgeSec &&
               globalInputJustChanged == o.globalInputJustChanged &&
               legacyMode == o.legacyMode && rawPressed == o.rawPressed &&
               laserInteractive == o.laserInteractive &&
               aimingAtPanel == o.aimingAtPanel &&
               inputAvailable == o.inputAvailable &&
               leftDevice == o.leftDevice && rightDevice == o.rightDevice &&
               scenePid == o.scenePid;
    }
    bool operator!=(const InputDiagnostics& o) const { return !(*this == o); }
};

struct DashboardView {
    // a17: ASCII display name of the connected Muse,
    // resolved by the shell; empty = plain "MUSE".
    std::string museName;
    std::string version = "a0-dev";  // from VERSION file via the shell
    Status status = Status::Idle;
    bool conversationActive = false;
    bool muted = false;
    std::string adapter = "embedded";  // browser|embedded (UI choices)
    // Browser adapter status line ("CONNECTED IN CALL", "LOGIN
    // WAIT IN BROWSER", ...); empty when not the active adapter.
    std::string browserStatus;
    // a9: browser is waiting for the user to sign in; the settings
    // UI shows sign-in guidance meanwhile.
    bool browserLoginWait = false;
    // a10: configured browser kind ("auto"|"chromium"|"chrome"|
    // "edge") and the resolved/running browser label ("EDGE", ...;
    // empty when the browser adapter is not active).
    std::string browserKind = "auto";
    std::string browserRunning;
    // a11: recovery diagnostics under the BROWSER: line (port
    // closed / profile held / retry countdown / recovery profile
    // guidance). Empty when healthy or adapter not selected.
    std::string browserDetail;
    std::string inputMode = "actionset";  // configured: legacy|actionset
    bool inputRestartNeeded = false;   // configured != running mode
    std::string hand = "left";        // "left" | "right"
    float panelWidthMeters = 0.32f;
    bool wristPanelVisible = true;
    bool autoLaunch = false;
    bool desktopWindowVisible = false;  // a8, Windows PC only
    // a15 self-update: status line + state-dependent button label.
    std::string updateStatus = "UPDATE: OFF (SET update_repo)";
    std::string updateButtonLabel = "UPDATE OFF";
    bool updateAttention = false;  // newer/ready: highlight the row
    bool offsetCustomized = false;
    InputDiagnostics input;
    DashboardButton hover = DashboardButton::None;
};

class DashboardPanel {
public:
    static constexpr int kWidth = 1024;
    static constexpr int kHeight = 720;
    // Dashboard tab icon (thumbnail overlay) size.
    static constexpr int kThumbSize = 256;

    DashboardPanel()
        : pixels_(kWidth * kHeight * 4, 0),
          scratch_(kWidth * kHeight * 4, 0) {}
    // Returns true only if pixels changed since the last render.
    bool render(const DashboardView& view);
    const uint8_t* data() const { return pixels_.data(); }

    static DashboardButton hitTest(int x, int y);
    static Panel::Rect rectFor(DashboardButton b);  // zero rect for None

    // Renders the dashboard tab thumbnail (panther medallion) into a
    // caller-provided kThumbSize*kThumbSize RGBA buffer.
    static void renderThumbnail(uint8_t* rgba);

private:
    std::vector<uint8_t> pixels_;
    std::vector<uint8_t> scratch_;
    bool hasFrame_ = false;
};

// Per-button hover tracking for the dashboard, same anti-flicker
// contract as HoverTracker: update() returns true only when the
// hovered button changes (with edge hysteresis).
class DashboardHoverTracker {
public:
    DashboardButton button() const { return button_; }
    bool update(int x, int y);
    bool clear();

private:
    DashboardButton button_ = DashboardButton::None;
};

// Panel width bounds/step shared by UI, config clamp and tests.
constexpr float kPanelWidthMin = 0.16f;
constexpr float kPanelWidthMax = 0.60f;
constexpr float kPanelWidthStep = 0.04f;
float clampPanelWidth(float meters);

}  // namespace muse_voice
