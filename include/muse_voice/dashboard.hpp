#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "muse_voice/chat_log.hpp"  // ChatLogFontSize (a43)
#include "muse_voice/chat_switch.hpp"  // ChatEntry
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
// ChatList (チャット一覧) only exists while chat
// switching is enabled; it sits after Call in the tab
// bar. Appended last so existing values do not shift.
enum class SettingsTab {
    Call,
    DisplayInput,
    ChatLog,
    Browser,
    Other,
    ChatList
};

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
// (connection, hand, panel size, placement reset) lives in
// the SteamVR dashboard, opened with the system button, where the
// user always has laser input focus. Input diagnostics are
// log-only (see InputDiagnostics below).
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
    // Auto/Chrome/Edge (see DashboardView).
    BrowserAuto,
    BrowserChromium,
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
    CycleChatAvatar,        // avatar off/left/right cycle
    ChatAvatarSizeDown,     // avatar size percent -/+
    ChatAvatarSizeUp,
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
    RefetchAvatar,  // b4: Display+Input tab
    // Chat switching. ToggleChatSwitch is on the Call
    // tab; the dock controls beside it and the whole
    // ChatList tab exist only while switching is enabled
    // (HitContext::chatSwitchEnabled). ChatListRow0..5
    // are the six visible list rows (index into the
    // scrolled view: entry = chatListScroll + row).
    // Pressing a non-current row switches immediately;
    // the current row is not hit when the caller reports
    // HitContext::chatListCurrentIndex.
    ToggleChatSwitch,
    ChatDockToggleVisible,  // show/hide the panel dock
    ChatDockLeft,
    ChatDockRight,
    TabChatList,
    ChatListScrollUp,
    ChatListScrollDown,
    CreateSideChat,
    ChatListRow0,
    ChatListRow1,
    ChatListRow2,
    ChatListRow3,
    ChatListRow4,
    ChatListRow5,
    // Chat-list paging + draggable scrollbar. Entries are
    // grouped in pages of kChatListPageSize so the thumb
    // never shrinks below the 6-visible-of-20 proportion;
    // page buttons exist only when there is more than one
    // page. ChatListScrollbar is the thumb/track drag
    // target (like VolumeBar, press+move, not a click).
    ChatListPagePrev,
    ChatListPageNext,
    ChatListScrollbar,
    // Call tab in-call mute control: same talk gate as
    // the wrist panel button (hold while pressed in hold
    // mode, flip in toggle mode). Only exists in call,
    // beside the end button.
    Talk
};

// Live view of whether controller-button input reaches the app,
// kept for the diagnostic log dump (not drawn in the settings UI).
// bActive=false while the laser is off the panel means SteamVR is
// not delivering the (overlay-global) action set, which is exactly
// the a2 problem this helps diagnose from a pasted log.
struct InputDiagnostics {
    bool talkActive = false, talkPressed = false;
    bool toggleActive = false, togglePressed = false;
    bool expandActive = false, expandPressed = false;
    // SteamVR developer setting "Enable global input from overlays".
    bool globalInputKnown = false;
    bool globalInputOn = false;
    bool dashboardVisible = false;
    // Whether this app's own dashboard tab is the visible
    // one (IsOverlayVisible + Shown/Hidden events). The
    // chat-log settings preview keys off this as well as
    // dashboardVisible: on the standalone, closing the
    // dashboard left the preview bubbles up (b14 report),
    // so the tab's own visibility is the reliable edge.
    bool dashboardTabVisible = false;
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
    // Call phase for the header pill / Call-tab state row
    // (same derivation as the wrist panel).
    CallPhase phase = CallPhase::Standby;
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
    DashboardButton hover = DashboardButton::None;
    Language language = Language::English;  // a21: UI language
    TalkMode talkMode = TalkMode::Hold;  // a23: talk selector
    int callVolumePercent = 100;  // b2: Call tab volume
    // a25: chat-log popup settings.
    bool chatLogEnabled = true;
    int chatLogSeconds = 8;
    bool chatLogKeepExpanded = true;  // a26
    int chatLogMaxVisible = 3;  // b3: 3|5|8
    ChatLogFontSize chatLogFontSize = ChatLogFontSize::Small;  // a43
    ChatLogPopupSize chatLogPopupSize = ChatLogPopupSize::Medium;  // a44
    // a48: chat-log placement + separated offset.
    bool chatLogDocked = true;
    std::string chatLogFollowTarget = "left";
    ChatLogAvatarPosition chatLogAvatarPosition =
        ChatLogAvatarPosition::Off;
    int chatLogAvatarSizePercent = kChatLogAvatarSizeDefault;
    bool chatLogLagFollow = true;  // b5
    int chatLogLagSpeed = 50;      // b5: 0..100
    Transform chatOffset = Transform::identity();
    bool chatOffsetCustomized = false;
    float laserPitchDegrees = -40.0f;  // a41
    float laserYawDegrees = 0.0f;      // a41
    // Detected controller family (binding explanation).
    ControllerKind controllerKind = ControllerKind::Unknown;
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
    // Chat switching (Call-tab section + ChatList tab).
    // chatEntries is the full list (main first when
    // present); chatCurrentId is the entry the call
    // targets ("" / main entry = main chat).
    // chatSwitchNote is a status line for the list tab
    // (fallback / creation progress), already localized
    // by the shell; empty = no note.
    bool chatSwitchEnabled = false;
    bool chatDockVisible = true;
    bool chatDockRight = true;
    std::vector<ChatEntry> chatEntries;
    std::string chatCurrentId;
    // Localized current-chat display name (main / loading
    // / provisional new side chat / entry name), shown in
    // the Call-tab current-state box whether chat
    // switching is enabled or not.
    std::string chatCurrentName;
    int chatListScroll = 0;  // first visible entry index
    int chatListPage = 0;    // 20-entry page being shown
    // Scrollbar thumb is being dragged (press feedback;
    // hover alone covers the not-dragging highlight).
    bool chatListScrollbarDragging = false;
    std::string chatSwitchNote;
};

// b1/b3/b4: whether the real chat log shows the
// settings preview test bubbles because the Chat Log
// tab is up. Only the SteamVR dashboard (VR) counts:
// the desktop settings window showing the Chat Log tab
// must not replace the in-VR log with test bubbles
// (b4; b3's last-operated-surface exception is gone).
// Closing the dashboard therefore always returns the
// log to normal. Pure for tests.
bool chatTabPreviewShown(SettingsTab tab, bool dashboardVisible,
                         bool dashboardTabVisible);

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
        // Call phase lays out the Call-tab call row: one
        // wide start/retry button while standby/connecting,
        // a narrower end button (+ mute control)
        // in call, matching the wrist panel.
        CallPhase phase = CallPhase::Standby;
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
        // Chat switching: the ChatList tab, the Call-tab
        // dock controls and the 6-tab bar exist only while
        // enabled. chatListCount/chatListScroll lay out
        // the list rows and scroll buttons;
        // chatListCurrentIndex (entry index of the
        // current chat, -1 = unknown) makes the current
        // row non-pressable.
        bool chatSwitchEnabled = false;
        int chatListCount = 0;
        int chatListScroll = 0;
        int chatListPage = 0;
        int chatListCurrentIndex = -1;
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

    // Chat-list paging/scrollbar geometry. Six rows are
    // visible; entries are grouped into pages of 20 so
    // scrolling (buttons + draggable thumb) only ever
    // covers one page and the thumb length bottoms out
    // at the 6-of-20 proportion instead of shrinking
    // with the total count. Scroll values are absolute
    // first-visible entry indices, clamped inside the
    // page. All pure for tests; rendering and both
    // pointer paths (dashboard laser, desktop mouse)
    // share these.
    static constexpr int kChatListVisibleRows = 6;
    static constexpr int kChatListPageSize = 20;
    static int chatListPageCount(int count);
    static int chatListClampPage(int page, int count);
    static int chatListPageStart(int page);
    static int chatListPageEntryCount(int count, int page);
    // Largest first-visible index reachable on the page
    // (page start when the page fits on screen).
    static int chatListMaxScroll(int count, int page);
    static int chatListClampScroll(int count, int page,
                                   int scroll);
    // Scrollbar track (drawn) and thumb rects for the
    // given state; zero rects when the page fits.
    static Panel::Rect chatListScrollbarTrackRect(
        int count, int page);
    static Panel::Rect chatListScrollbarThumbRect(
        int count, int page, int scroll);
    // Drag mapping: pointer y plus the grab offset
    // inside the thumb (pointerY - thumbY at press;
    // thumbH/2 for a track press, which centres the
    // thumb on the pointer) -> clamped scroll.
    static int chatListScrollForDragY(int pointerY,
                                      int grabOffset,
                                      int count, int page);
    // List area (rows + scrollbar column) for wheel /
    // thumbstick scrolling: those inputs act only while
    // the cursor is inside it, the ChatList tab is open
    // and chat switching is enabled.
    static Panel::Rect chatListAreaRect();
    static bool chatListScrollGate(int x, int y,
                                   SettingsTab tab,
                                   bool chatSwitchEnabled);
    // Apply signed scroll steps (positive = down),
    // clamped inside the page.
    static int chatListApplyScrollSteps(int scroll, int steps,
                                        int count, int page);
    // Desktop wheel: one notch (delta 120) = 3 rows;
    // wheel up (positive delta) scrolls up. Sub-notch
    // remainders are the caller's to accumulate.
    static int chatListWheelSteps(int wheelDelta);
    // SteamVR overlay scroll events (VREvent_ScrollDiscrete
    // / ScrollSmooth, opt-in via overlay flags): ydelta
    // accumulates across events (smooth trackpad deltas
    // are fractional); each whole unit is one row.
    // Positive ydelta is wheel-up, scrolling up
    // (negative steps), matching the desktop wheel.
    // Returns signed steps; remainder stays in
    // accumulator.
    static int chatListScrollEventSteps(float& accumulator,
                                        float ydelta);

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

// Thumbstick chat-list scrolling (VR dashboard): axis Y
// with a deadzone, an immediate first step when the
// stick engages, then repeats that quicken with
// deflection. update() returns signed steps for this
// frame (positive = scroll down; stick up is +Y and
// scrolls up). Gate false (cursor outside the list,
// wrong tab, feature off) or a centred stick resets
// the pacing, so re-engaging steps at once again.
class ChatListStickScroller {
public:
    static constexpr float kDeadzone = 0.35f;
    int update(float axisY, float dtSeconds, bool gate);
    void reset() {
        direction_ = 0;
        timer_ = 0.0f;
    }

private:
    int direction_ = 0;  // +1 down, -1 up, 0 centred
    float timer_ = 0.0f;
};

// What pressing the Call-tab call button does per phase,
// aligned with the wrist panel: standby starts, connecting
// re-runs call start (never cancels, so a failed start
// cannot lock the user out), in call ends. Pure for tests;
// the shell maps RetryCallStart to the same retry path as
// the panel's connecting button.
enum class DashboardCallAction {
    StartCall,
    RetryCallStart,
    EndCall
};
DashboardCallAction dashboardCallAction(CallPhase phase);
// In-call mute-control button beside the end button.
// Rendering and hit-testing use this rect, so tests pin
// the real position; it is hit only in call.
Panel::Rect dashboardMuteStateRect();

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
