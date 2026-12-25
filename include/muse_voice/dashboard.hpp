#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "muse_voice/chat_log.hpp"  // ChatLogFontSize (a43)
#include "muse_voice/i18n.hpp"
#include "muse_voice/panel.hpp"  // Panel::Rect
#include "muse_voice/placement.hpp"  // Transform (panel offset, a47)
#include "muse_voice/state.hpp"

namespace muse_voice {

// a42: settings tabs, reorganised in a47 to Call /
// Display+Input / Chat Log / Browser / Other. The tab state
// is shared between the SteamVR dashboard and the desktop
// settings window (one App state), so switching on either
// surface switches both.
enum class SettingsTab { Call, DisplayInput, ChatLog, Browser, Other };

// Controller family for the default-binding explanation on
// the Display+Input tab. The shipped default bindings cover
// Steam Frame, Oculus Touch and Index (Knuckles); anything
// else (Vive, unknown, not yet detected) is Unknown and the
// UI shows a generic "check the binding settings" note
// instead of another controller's buttons.
enum class ControllerKind {
    Unknown,
    SteamFrame,
    OculusTouch,
    Knuckles,
};
// OpenVR Prop_ControllerType_String -> kind.
ControllerKind parseControllerKind(const std::string& type);
// Left hand wins when both are known (the talk/call
// bindings are left-centric); a known right hand is used
// when the left is unknown/absent.
ControllerKind chooseControllerKind(const std::string& leftType,
                                    const std::string& rightType);
// Default-binding explanation lines for the Display+Input
// tab: title first, then talk / start-end / full-text /
// pointer / change-note lines for the controller family.
std::vector<std::string> dashboardBindingLines(
    ControllerKind kind, Language language, TalkMode talkMode,
    const std::string& museName);

// SteamVR dashboard settings panel (a3; tabbed since a42,
// a47 tab set above, shared verbatim
// with the desktop settings window, where the Browser tab
// hosts the embedded WebView2 page itself).
//
// The wrist panel is for quick talk actions; everything else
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
    ToggleConversation,  // Call tab: start/end call state (a47)
    // a19: only Browser / Embedded are shown in the UI. The two
    // values below stay for config-file-only connections; they
    // have no button and hitTest never returns them.
    AdapterLogging,
    AdapterHotkey,
    AdapterBrowser,  // a8: CDP-driven Muse web in a background browser
    AdapterEmbedded, // a14: WebView2 embedded Muse web (Windows)
    // Browser-kind selection (Call tab, external browser
    // only). Each kind has its own dedicated profile, so
    // switching kind needs a fresh sign-in. Windows offers
    // Auto/Chrome/Edge; other platforms also offer Chromium
    // (see DashboardView). BrowserFirefox is kept only as a
    // dead value: it has no button and is never hit (b7).
    BrowserAuto,
    BrowserChromium,
    BrowserFirefox,
    BrowserChrome,
    BrowserEdge,
    RelaunchBrowser,  // a11: manual browser recovery
    // a47: overlay-window follow target.
    FollowLeft,
    FollowRight,
    FollowHmd,
    PanelSizeDown,
    PanelSizeUp,
    ResetPlacement,
    ToggleWristPanel,  // show/hide the panel
    ToggleAutoLaunch,  // start with SteamVR (app manifest auto-launch)
    ToggleDesktopWindow,  // show settings on the desktop (a8/a47)
    // a15: GitHub Releases self-update. One button whose action
    // follows the updater state: CHECK UPDATE -> DOWNLOAD ->
    // APPLY + RESTART. Disabled until update_repo is configured.
    UpdateAction,
    // a21: UI language switch (labels stay in their own
    // language so they remain findable).
    LanguageEnglish,
    LanguageJapanese,
    // a23: talk button behaviour selector (Call tab).
    TalkHold,    // push-to-talk: open while held
    TalkToggle,  // each press flips talking on/off
    // b2: call-audio volume -/+ (Call tab, 0-100%, step 5).
    VolumeDown,
    VolumeUp,
    VolumeBar,  // b3: drag/click the bar itself (Call tab)
    // a25: chat-log popup settings (Chat Log tab since a47).
    ToggleChatLog,       // show/hide popups
    ChatLogSecondsDown,  // shorter display time (presets)
    ChatLogSecondsUp,    // longer display time (presets)
    // a26: expanded (full-text) entries do not expire.
    ToggleChatKeepExpanded,
    // a43: chat-log text size (with preview).
    ChatFontSmall,
    ChatFontMedium,
    ChatFontLarge,
    // a44: chat-log popup size (with preview).
    ChatPopupSmall,
    ChatPopupMedium,
    ChatPopupLarge,
    // a40: open SteamVR's controller-binding UI for this app
    // (IVRInput::OpenBindingUI).
    OpenBindingUi,
    // a41: laser-pointer angle adjustment. The own laser
    // itself is always on since a47 (no toggle).
    LaserPitchDown,
    LaserPitchUp,
    LaserYawDown,
    LaserYawUp,
    LaserAngleReset,
    // a47: panel position adjustment (Display+Input tab):
    // X/Y/Z move and pitch/yaw/roll rotate, relative to the
    // follow target. See adjustPanelOffset (placement.hpp).
    OffsetXDown,
    OffsetXUp,
    OffsetYDown,
    OffsetYUp,
    OffsetZDown,
    OffsetZUp,
    OffsetPitchDown,
    OffsetPitchUp,
    OffsetYawDown,
    OffsetYawUp,
    OffsetRollDown,
    OffsetRollUp,
    // Tab bar (always visible) + tab-specific actions.
    TabCall,
    TabDisplayInput,
    TabChatLog,
    TabBrowser,
    TabOther,
    OpenBrowserTab,       // Call tab -> Browser tab
    BrowserReload,        // Browser tab: reload embedded page
    BrowserSeparateWindow,  // Browser tab: embedded page in its
                            // own window <-> back into the tab
    OpenDesktopSettings,  // Browser tab placeholder (VR): show
                          // the desktop settings window
    OpenConfigFolder,     // Other tab: reveal the config file
    QuitApp,              // a48 Other tab: exit the app fully
    // a48: chat-log placement (Chat Log tab).
    ChatDocked,
    ChatSeparated,
    ChatFollowLeft,
    ChatFollowRight,
    ChatFollowHmd,
    ToggleChatAvatar,       // avatar beside separated log
    ToggleChatLagFollow,    // b5: delayed follow on/off
    ChatLagSpeedDown,       // b5: delayed follow speed
    ChatLagSpeedUp,
    ChatOffsetXDown,
    ChatOffsetXUp,
    ChatOffsetYDown,
    ChatOffsetYUp,
    ChatOffsetZDown,
    ChatOffsetZUp,
    ChatOffsetPitchDown,
    ChatOffsetPitchUp,
    ChatOffsetYawDown,
    ChatOffsetYawUp,
    ChatOffsetRollDown,
    ChatOffsetRollUp,
    ResetChatPlacement,
    // b3: chat-log max visible entries (Chat Log tab).
    ChatMaxVisible3,
    ChatMaxVisible5,
    ChatMaxVisible8,
    // b4: hide-when-not-looking + sensitivity
    // (Display+Input tab, hand following only).
    TogglePanelHideNotLooking,
    PanelLookSensitivityDown,
    PanelLookSensitivityUp,
    RefetchAvatar  // b4: Display+Input tab
};

// Live view of whether controller-button input reaches the app.
// bActive=false while the laser is off the panel means SteamVR is
// not delivering the (overlay-global) action set, which is exactly
// the a2 problem this panel helps diagnose from inside the dashboard.
struct InputDiagnostics {
    bool talkActive = false, talkPressed = false;
    bool toggleActive = false, togglePressed = false;
    bool expandActive = false, expandPressed = false;
    // SteamVR developer setting "Enable global input from overlays".
    bool globalInputKnown = false;
    bool globalInputOn = false;
    bool dashboardVisible = false;
    std::string lastEvent = "NONE YET";  // e.g. "PUSH_TO_TALK PRESSED"
    int lastEventAgeSec = -1;  // seconds since lastEvent, -1 = none yet
    // a47: global input is fixed off from this app's side
    // (no setting writes it); the state is only read so an
    // ON state can be noted in the log. Not shown in the UI.
    // Whether the own-laser ray currently intersects the
    // panel, whether the app is receiving system input at
    // all, controller device indices and the scene (game)
    // process id (0 = no game).
    bool aimingAtPanel = false;
    bool inputAvailable = false;
    int leftDevice = -1, rightDevice = -1;
    int scenePid = 0;
    bool operator==(const InputDiagnostics& o) const {
        return talkActive == o.talkActive && talkPressed == o.talkPressed &&
               toggleActive == o.toggleActive &&
               togglePressed == o.togglePressed &&
               expandActive == o.expandActive &&
               expandPressed == o.expandPressed &&
               globalInputKnown == o.globalInputKnown &&
               globalInputOn == o.globalInputOn &&
               dashboardVisible == o.dashboardVisible &&
               lastEvent == o.lastEvent &&
               lastEventAgeSec == o.lastEventAgeSec &&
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
    // a24: connected Muse's avatar for the header icon;
    // null = generic Muse mark.
    AvatarImagePtr avatar;
    std::string version = "a0-dev";  // from VERSION file via the shell
    Status status = Status::Idle;
    bool conversationActive = false;
    bool talkHeld = false;  // mic gate open (else muted)
    std::string adapter = "embedded";  // browser|embedded (UI choices)
    // Browser adapter status line ("CONNECTED IN CALL", "LOGIN
    // WAIT IN BROWSER", ...); empty when not the active adapter.
    std::string browserStatus;
    // a9: browser is waiting for the user to sign in; the settings
    // UI shows sign-in guidance meanwhile.
    bool browserLoginWait = false;
    // Configured browser kind ("auto"|"chromium"|"chrome"|
    // "edge") and the resolved/running browser label
    // ("EDGE", ...; empty when the browser adapter is not
    // active). The kind row is shown only for the
    // external-browser connection.
    std::string browserKind = "auto";
    std::string browserRunning;
#ifdef _WIN32
    bool windowsBrowserKinds = true;
    // b7: the embedded connection exists on Windows only;
    // elsewhere its option is not shown at all.
    bool embeddedAvailable = true;
#else
    bool windowsBrowserKinds = false;
    bool embeddedAvailable = false;
#endif
    // a11: recovery diagnostics under the BROWSER: line (port
    // closed / profile held / retry countdown / recovery profile
    // guidance). Empty when healthy or adapter not selected.
    std::string browserDetail;
    // a47: follow target "left" | "right" | "hmd", and the
    // panel offset relative to it (position rows display).
    std::string followTarget = "left";
    bool panelHideWhenNotLooking = false;  // b4
    int panelLookSensitivity = 50;         // b4: 0..100
    bool avatarRefetching = false;  // b4: button label
    Transform panelOffset = Transform::identity();
    float panelWidthMeters = 0.20f;  // a43 default (was 0.32)
    bool wristPanelVisible = true;
    bool autoLaunch = false;
    bool desktopWindowVisible = false;  // a8, Windows PC only
    // a15 self-update: status line + state-dependent button label.
    std::string updateStatus = "UPDATE: OFF (SET update_repo)";
    std::string updateButtonLabel = "UPDATE OFF";
    bool updateAttention = false;  // newer/ready: highlight the row
    // Footer notice (all tabs): shown left of the
    // bottom-right version when the startup/manual update
    // check found a newer release. Empty latest version
    // still shows the plain notice.
    bool updateNotice = false;
    std::string updateLatestVersion;
    bool offsetCustomized = false;
    InputDiagnostics input;
    DashboardButton hover = DashboardButton::None;
    Language language = Language::English;  // a21: UI language
    TalkMode talkMode = TalkMode::Hold;  // a23: talk selector
    int callVolumePercent = 100;  // b2: Call tab volume
    // a25: chat-log popup settings + acquisition diagnostics.
    bool chatLogEnabled = true;
    int chatLogSeconds = 8;
    bool chatLogKeepExpanded = true;  // a26
    int chatLogMaxVisible = 3;  // b3: 3|5|8
    ChatLogFontSize chatLogFontSize = ChatLogFontSize::Small;  // a43
    ChatLogPopupSize chatLogPopupSize = ChatLogPopupSize::Medium;  // a44
    // a48: chat-log placement + separated offset.
    bool chatLogDocked = true;
    std::string chatLogFollowTarget = "left";
    bool chatLogShowAvatar = false;
    bool chatLogLagFollow = true;  // b5
    int chatLogLagSpeed = 50;      // b5: 0..100
    Transform chatOffset = Transform::identity();
    bool chatOffsetCustomized = false;
    float laserPitchDegrees = -40.0f;  // a41
    float laserYawDegrees = 0.0f;      // a41
    // Detected controller family (binding explanation).
    ControllerKind controllerKind = ControllerKind::Unknown;
    // Chat acquisition diagnostics. Kept for the log; no
    // longer drawn in the settings UI.
    std::string chatDiag;  // "CHAT: 3 MSG (DOM)" etc.
    // a42: tabbed settings UI.
    SettingsTab tab = SettingsTab::Call;
    // Embedded page shown in its own window instead of the
    // Browser tab (session choice, toggled from that tab).
    bool browserSeparateWindow = false;
    // True when this surface hosts the embedded page over
    // browserRect() (desktop settings window, Browser tab,
    // embedded connection, not separate-window mode): the
    // placeholder guidance is then not drawn under the page.
    bool browserHostedHere = false;
    // Config file path for the Other tab (display + reveal).
    std::string configPath;
};

// b1/b3/b4: whether the real chat log shows the
// settings preview test bubbles because the Chat Log
// tab is up. Only the SteamVR dashboard (VR) counts:
// the desktop settings window showing the Chat Log tab
// must not replace the in-VR log with test bubbles
// (b4; b3's last-operated-surface exception is gone).
// Closing the dashboard therefore always returns the
// log to normal. Pure for tests.
bool chatTabPreviewShown(SettingsTab tab, bool dashboardVisible);

// Chat Log tab display-time value, e.g. "8秒" / "8s".
// The meaning is carried by the "ログの表示時間" /
// "LOG DISPLAY TIME" heading above the value (a label
// inside the value box alone was not clear enough).
// Pure for tests.
std::string chatLogSecondsValueLabel(Language language,
                                     int seconds);
// Rect of that heading: on the section-label line,
// above the -/value/+ seconds controls. Rendering uses
// this, so tests pin the real position.
Panel::Rect dashboardChatLogDisplayTimeHeadingRect(
    Language language);
// Footer update notice label, e.g. "更新があります（b6）" /
// "UPDATE AVAILABLE (b6)"; plain notice when the latest
// version is empty. Long tags are truncated so the notice
// always fits left of the footer version. Pure for tests.
std::string dashboardUpdateNoticeLabel(
    Language language, const std::string& latestVersion);
// Footer geometry (scale-2 text at y=852): x of the
// bottom-right version text, and the rect the update
// notice occupies immediately left of it (zero width when
// there is no notice label). Rendering uses these, so
// tests pin the real position.
int dashboardFooterVersionX(Language language,
                            const std::string& version);
Panel::Rect dashboardFooterUpdateNoticeRect(
    Language language, const std::string& version,
    const std::string& latestVersion);

class DashboardPanel {
public:
    static constexpr int kWidth = 1024;
    // a25: 720 -> 800 for the chat-log settings row.
    // a41: 800 -> 884 for the talk-mode / laser-angle row
    // (the talk selector used to be a small pair of buttons
    // inside the bindings box and was easy to miss).
    // a42: same 1024x884 canvas, reorganised into tabs.
    static constexpr int kHeight = 884;
    // Dashboard tab icon (thumbnail overlay) size.
    static constexpr int kThumbSize = 256;

    DashboardPanel()
        : pixels_(kWidth * kHeight * 4, 0),
          scratch_(kWidth * kHeight * 4, 0) {}
    // Returns true only if pixels changed since the last render.
    bool render(const DashboardView& view);
    const uint8_t* data() const { return pixels_.data(); }

    // Hit-testing is tab-aware: only the tab bar plus the
    // active tab's buttons can be hit. The browser-kind row
    // additionally only exists for the external-browser
    // connection, its buttons differ by platform, and the
    // embedded option exists on Windows only, so callers
    // pass that context (defaults: kind row visible,
    // platform kinds/availability).
    struct HitContext {
        SettingsTab tab = SettingsTab::Call;
        bool browserKindVisible = true;
        // a48: separated-only chat rows (follow target,
        // avatar toggle, position) exist only when the log
        // is separated; docked hides them.
        bool chatSeparated = false;
        // b4: hide-when-not-looking rows exist only while
        // the panel follows a hand (not the HMD).
        bool panelWristFollowing = true;
        // Log display off: every Chat Log row below the
        // on/off toggle (and the preview) is hidden and
        // unhittable; only the toggle itself remains.
        bool chatLogEnabled = true;
#ifdef _WIN32
        bool windowsBrowserKinds = true;
        bool embeddedAvailable = true;  // b7: Windows only
#else
        bool windowsBrowserKinds = false;
        bool embeddedAvailable = false;
#endif
    };
    static DashboardButton hitTest(int x, int y,
                                   const HitContext& ctx);
    static DashboardButton hitTest(
        int x, int y, SettingsTab tab = SettingsTab::Call) {
        HitContext ctx;
        ctx.tab = tab;
        return hitTest(x, y, ctx);
    }
    // rectFor returns the button's rect on its owning tab
    // (zero rect for None, the config-file-only connections,
    // and options the context's platform does not offer).
    // The context form lays out the platform-dependent rows
    // (connection choice, browser kinds); the plain form
    // uses the build platform's defaults.
    static Panel::Rect rectFor(DashboardButton b,
                               const HitContext& ctx);
    static Panel::Rect rectFor(DashboardButton b) {
        return rectFor(b, HitContext{});
    }
    // The tab a button belongs to (tab-bar buttons report
    // their own tab; they are hit-testable from every tab).
    static SettingsTab tabFor(DashboardButton b);
    // Browser tab page area: on the desktop settings window
    // the embedded WebView2 page is hosted exactly over this
    // rect (scaled to the window); in VR a placeholder with
    // guidance is drawn there instead.
    static Panel::Rect browserRect();
    // b3: volume bar hit rect (taller than the drawn track
    // so a laser can grab it) and the raw 0-100 percent a
    // dashboard x maps to on it (clamped at both ends).
    // Snapping to the 5% step happens in the shell.
    static Panel::Rect volumeBarRect();
    static int volumePercentForX(int x);

    // Renders the dashboard tab thumbnail into a caller-provided
    // kThumbSize*kThumbSize RGBA buffer: the connected Muse's
    // avatar when given (a24; a49 keeps avatar priority here,
    // including the saved avatar cache), else the generic
    // Muse mark -- the same tile design as the Windows app
    // icon (tools/gen-app-icon.py mirrors this rendering).
    static void renderThumbnail(uint8_t* rgba,
                                const AvatarImagePtr& avatar = nullptr);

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
    bool update(int x, int y,
                const DashboardPanel::HitContext& ctx);
    bool update(int x, int y,
                SettingsTab tab = SettingsTab::Call) {
        DashboardPanel::HitContext ctx;
        ctx.tab = tab;
        return update(x, y, ctx);
    }
    bool clear();

private:
    DashboardButton button_ = DashboardButton::None;
};

// Panel width bounds/step shared by UI, config clamp and tests.
constexpr float kPanelWidthDefault = 0.20f;  // a43 (was 0.32)
constexpr float kPanelWidthMin = 0.16f;
constexpr float kPanelWidthMax = 0.60f;
constexpr float kPanelWidthStep = 0.04f;
float clampPanelWidth(float meters);

}  // namespace muse_voice
