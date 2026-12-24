// SteamVR Voice Interface for Muse — SteamVR wrist panel.
// (a20: all names follow the project name; see
// include/muse_voice/naming.hpp.)
//
// PC mode (now): OpenVR overlay app attached to the left controller,
// SteamVR Input actions for push-to-talk / toggle / mute, clickable
// panel via overlay mouse events, events forwarded to a connection
// driving Muse web (embedded WebView2 window, or an external
// Chromium-family browser over CDP).
//
// Steam Frame standalone (future): the core library (state/panel/
// adapter/config) is platform-independent C++17. The OpenVR shell in
// this file is the part to re-target (SteamOS ARM64 OpenVR if available
// on-device, otherwise an OpenXR composition-layer / WebXR shell).
// See README.md "Steam Frame単体へのロードマップ".
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "muse_voice/adapter.hpp"
#include "muse_voice/log.hpp"
#include "muse_voice/branding.hpp"
#include "muse_voice/browser_adapter.hpp"
#include "muse_voice/chat_log.hpp"
#include "muse_voice/embedded_adapter.hpp"
#include "muse_voice/config.hpp"
#include "muse_voice/dashboard.hpp"
#include "muse_voice/legacy_input.hpp"
#include "muse_voice/naming.hpp"
#include "muse_voice/panel.hpp"
#include "muse_voice/placement.hpp"
#include "muse_voice/state.hpp"
#include "muse_voice/updater.hpp"
#ifdef _WIN32
#include "desktop_window.hpp"  // a8, Windows PC only
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>
#else
#include <unistd.h>
#endif

#ifdef MUSE_VOICE_HAVE_OPENVR
#include <openvr.h>
#endif

#if defined(_WIN32) && defined(MUSE_VOICE_HAVE_OPENVR)
#define MUSE_VOICE_HAVE_D3D11 1
#include <d3d11.h>
#include <dxgi.h>
#endif

namespace fs = std::filesystem;
using namespace muse_voice;

#ifndef MUSE_VOICE_VERSION_LABEL
#define MUSE_VOICE_VERSION_LABEL "a0-dev"
#endif

namespace {

std::unique_ptr<IAdapter> makeAdapter(const Config& cfg);

#ifdef _WIN32
// UTF-8 -> wide for Win32 calls with user paths (a42 config
// folder reveal; the ANSI APIs would mangle non-ASCII user
// names, the a32 profile-path lesson).
std::wstring widenUtf8Settings(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(),
                                (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(),
                        w.data(), n);
    return w;
}
#endif

struct App {
    Config cfg;
    ConversationState state;
    std::unique_ptr<IAdapter> adapter;
    Panel panel;
    DashboardPanel dashboard;
    // a25: chat-log popup strip above the wrist panel.
    ChatPopupPanel chatPanel;
    ChatLogPopups chatPopups;
    int chatHoverEntry = -1;  // a26: arrow under the laser
    PanelPlacement placement;
    HoverTracker hover;  // button under the laser (not raw pixels)
    DashboardHoverTracker dashHover;
    InputDiagnostics diag;
    bool panelTalkHeld = false;
    bool wristVisible = true;
    std::string runningInputMode = "actionset";  // mode this process uses
    bool autoLaunch = false;
    std::string browserStatusOverride;  // preview rendering only
    std::string museNameOverride;       // preview rendering only
    AvatarImagePtr avatarOverride;      // preview rendering only
    // a24: connected Muse's avatar (fetched by the adapter from
    // the web page); null = generic mark in the top-left icon.
    AvatarImagePtr museAvatar() const {
        if (avatarOverride) return avatarOverride;
        return adapter ? adapter->museAvatar() : nullptr;
    }
    // a17: resolved display name of the connected Muse:
    // display_name config > name detected on the web page >
    // "Muse". ASCII form for the bitmap-font panels.
    std::string museName() const {
        std::string detected = museNameOverride;
        if (detected.empty() && adapter)
            detected = adapter->museName();
        return resolveMuseName(cfg.displayName, detected);
    }
    std::string museNameAscii() const {
        return asciiDisplayName(museName());
    }
    bool desktopWindowVisible = false;  // a8, Windows PC only
    // a42: tabbed settings UI state, shared by the SteamVR
    // dashboard and the desktop settings window.
    SettingsTab settingsTab = SettingsTab::Call;
    bool browserSeparateWindow = false;
    std::string configPath;  // for the Other tab
    UpdateManager updater;              // a15: GitHub Releases update
    std::string exePath;                // for relaunch after applying
    bool restartForUpdate = false;      // set by the UPDATE button
    std::string lastUpdateLine;         // dashboard refresh tracking
    bool dirty = true;
    bool dashDirty = true;

    // a44: page state is the truth for the displayed call
    // state, except while a start/end transition the user
    // asked for is still converging (then the desire shows).
    void syncCallStateFromAdapter() {
        if (!adapter) return;
        bool inCall = false, pending = false;
        if (!adapter->pageCallState(inCall, pending)) return;
        if (pending) return;
        if (state.syncConversationActive(inCall)) {
            dirty = true;
            dashDirty = true;
            logPrintf("[muse-voice] call state synced from "
                        "page: %s\n",
                        inCall ? "in call" : "ended");
            std::fflush(stdout);
        }
    }
    void dispatch(UiEvent ev) {
        AdapterEvent out;
        if (state.apply(ev, out)) adapter->onEvent(out);
        dirty = true;
        dashDirty = true;
    }
    // a23: switch hold/toggle talk live. Closing the gate on
    // toggle->hold (state.setTalkMode) is forwarded so the web
    // UI mute button is clicked back to muted.
    void setTalkMode(TalkMode mode) {
        if (cfg.talkMode == mode) return;
        cfg.talkMode = mode;
        panelTalkHeld = false;
        AdapterEvent out;
        if (state.setTalkMode(mode, out) && adapter)
            adapter->onEvent(out);
        dirty = true;
        dashDirty = true;
        logPrintf("[muse-voice] talk mode: %s\n",
                    talkModeCode(mode));
    }
    // Switch connection live from the dashboard, handing the
    // current conversation state over to the new connection.
    void setAdapter(const std::string& name) {
        if (cfg.adapter == name && adapter) return;
        if (adapter) {
            if (state.talkHeld()) adapter->onEvent(AdapterEvent::TalkStopped);
            if (state.muted()) adapter->onEvent(AdapterEvent::MuteOff);
            if (state.conversationActive())
                adapter->onEvent(AdapterEvent::ConversationStopped);
        }
        cfg.adapter = name;
        adapter = makeAdapter(cfg);
        chatPopups.reset();  // a25: fresh baseline, no backlog
        if (state.conversationActive())
            adapter->onEvent(AdapterEvent::ConversationStarted);
        // Hand the mic gate over as-is: explicit mute wins,
        // otherwise an open talk gate (held or toggled on)
        // reopens on the new connection.
        if (state.muted()) adapter->onEvent(AdapterEvent::MuteOn);
        else if (state.talkHeld())
            adapter->onEvent(AdapterEvent::TalkStarted);
        dirty = true;
        dashDirty = true;
        logPrintf("[muse-voice] adapter switched to %s\n", name.c_str());
    }
    // a10: switch the Chromium-family browser kind. Each kind has
    // its own dedicated profile and CDP port, so switching means
    // signing in again in the new browser; the old browser window
    // is left running untouched. Recreates the browser adapter
    // when it is the active one.
    void setBrowserKind(const std::string& kind) {
        if (cfg.browser.kind == kind) return;
        cfg.browser.kind = kind;
        logPrintf("[muse-voice] browser kind set to %s (separate "
                    "profile: sign-in required in the new "
                    "browser)\n",
                    kind.c_str());
        if (cfg.adapter == "browser" && adapter) {
            if (state.talkHeld())
                adapter->onEvent(AdapterEvent::TalkStopped);
            if (state.muted()) adapter->onEvent(AdapterEvent::MuteOff);
            if (state.conversationActive())
                adapter->onEvent(AdapterEvent::ConversationStopped);
            adapter = makeAdapter(cfg);
            if (state.conversationActive())
                adapter->onEvent(AdapterEvent::ConversationStarted);
            // Hand the mic gate over as-is: explicit mute wins,
            // otherwise an open talk gate (held or toggled on)
            // reopens on the new connection.
            if (state.muted()) adapter->onEvent(AdapterEvent::MuteOn);
            else if (state.talkHeld())
                adapter->onEvent(AdapterEvent::TalkStarted);
        }
        dirty = true;
        dashDirty = true;
    }
    PanelView view() const {
        PanelView v;
        v.status = state.status();
        v.conversationActive = state.conversationActive();
        v.talkHeld = state.talkHeld();
        v.muted = state.muted();
        v.language = cfg.language;
        v.talkMode = cfg.talkMode;
        v.museName = museNameAscii();
        v.avatar = museAvatar();
        v.subtitle = subtitleText(cfg.language, state.status(),
                                  state.conversationActive(),
                                  v.museName, cfg.talkMode);
        if (adapter) {
            std::string override_ = adapter->subtitleOverride();
            if (!override_.empty())
                v.subtitle = localizeLine(cfg.language, override_);
        }
        v.hover = hover.button();
        v.version = MUSE_VOICE_VERSION_LABEL;
        v.grabbing = placement.grabbing();
        v.offsetCustomized = placement.isCustomized();
        return v;
    }
    DashboardView dashboardView() const {
        DashboardView v;
        v.language = cfg.language;
        v.talkMode = cfg.talkMode;
        v.chatLogEnabled = cfg.chatLogEnabled;
        v.chatLogSeconds = cfg.chatLogSeconds;
        v.chatLogKeepExpanded = cfg.chatLogKeepExpanded;
        v.chatLogFontSize = cfg.chatLogFontSize;  // a43
        v.chatLogPopupSize = cfg.chatLogPopupSize;  // a44
        v.ownLaser = cfg.ownLaser;  // a40
        v.laserPitchDegrees = cfg.laserPitchDegrees;  // a41
        v.laserYawDegrees = cfg.laserYawDegrees;
        if (adapter) v.chatDiag = adapter->chatDiag();
        v.museName = museNameAscii();
        v.avatar = museAvatar();
        v.version = MUSE_VOICE_VERSION_LABEL;
        v.status = state.status();
        v.conversationActive = state.conversationActive();
        v.muted = state.muted();
        v.adapter = cfg.adapter;
        if (adapter) v.browserStatus = adapter->statusLine();
        if (!browserStatusOverride.empty())
            v.browserStatus = browserStatusOverride;
        v.browserLoginWait =
            v.browserStatus.find("LOGIN WAIT") != std::string::npos;
        v.browserKind = cfg.browser.kind;
        if (adapter) v.browserDetail = adapter->detailLine();
        // a24: surface avatar-fetch diagnostics in the settings
        // UI when there is no more urgent detail line, so a
        // generic-mark fallback is explainable on device
        // (full detail is in the console log).
        if (adapter && !adapter->avatarDiag().empty() &&
            adapter->avatarDiag().find("OK") == std::string::npos &&
            (v.browserDetail.empty() ||
             v.browserDetail.rfind("EMBEDDED", 0) == 0 ||
             v.browserDetail.rfind("RECOVERY", 0) == 0))
            v.browserDetail = adapter->avatarDiag();
        if (auto* browser =
                dynamic_cast<BrowserAdapter*>(adapter.get())) {
            v.browserRunning = browser->status().browserName;
        }
        if (!browserStatusOverride.empty() &&
            v.browserRunning.empty())
            v.browserRunning = "EDGE";  // preview rendering only
        v.inputMode = cfg.inputMode;
        v.inputRestartNeeded = (cfg.inputMode != runningInputMode);
        v.hand = cfg.hand;
        v.panelWidthMeters = cfg.panelWidthMeters;
        v.wristPanelVisible = wristVisible;
        v.autoLaunch = autoLaunch;
        v.desktopWindowVisible = desktopWindowVisible;
        v.offsetCustomized = placement.isCustomized();
        v.input = diag;
        v.updateStatus = updater.statusLine();
        if (v.updateStatus.empty())
            v.updateStatus = "UPDATE: OFF (SET update_repo)";
        v.updateButtonLabel = updater.buttonLabel();
        UpdateState us = updater.status().state;
        v.updateAttention = us == UpdateState::UpdateAvailable ||
                            us == UpdateState::ReadyToApply;
        v.hover = dashHover.button();
        v.tab = settingsTab;  // a42
        v.browserSeparateWindow = browserSeparateWindow;
        v.configPath = configPath;
        return v;
    }
    // a25: feed the adapter's transcript (or caption fallback)
    // into the popup tracker. Returns true when popups changed.
    bool updateChatPopups(double now) {
        chatPopups.setEnabled(cfg.chatLogEnabled);
        chatPopups.setSeconds(cfg.chatLogSeconds);
        chatPopups.setKeepExpanded(cfg.chatLogKeepExpanded);
        std::vector<ChatMessage> msgs;
        if (adapter) msgs = adapter->chatMessages();
        if (msgs.empty() && adapter &&
            !adapter->captionText().empty())
            msgs.push_back({"muse", adapter->captionText()});
        bool changed = chatPopups.update(msgs, now);
        changed = chatPopups.expire(now) || changed;
        return changed;
    }
    ChatPopupView chatView(double now) const {
        ChatPopupView v;
        v.entries = chatPopups.entries();
        v.now = now;
        v.seconds = cfg.chatLogSeconds;
        v.language = cfg.language;
        v.museName = museNameAscii();
        v.keepExpanded = cfg.chatLogKeepExpanded;
        v.fontSize = cfg.chatLogFontSize;  // a43
        v.popupSize = cfg.chatLogPopupSize;  // a44
        v.hoverEntry = chatHoverEntry;
        return v;
    }
};

std::unique_ptr<IAdapter> makeAdapter(const Config& cfg) {
    if (cfg.adapter == "hotkey")
        return std::make_unique<HotkeyAdapter>(cfg.hotkeys);
    if (cfg.adapter == "browser")
        return std::make_unique<BrowserAdapter>(cfg.browser);
    if (cfg.adapter == "embedded")
        return std::make_unique<EmbeddedAdapter>(cfg.browser,
                                                 cfg.embedded);
    return std::make_unique<LoggingAdapter>();
}

int runPreview(const std::string& path, const std::string& stateName,
               Language language = Language::English,
               TalkMode talkMode = TalkMode::Hold,
               bool avatarDemo = false,
               ChatLogFontSize chatFontSize = ChatLogFontSize::Small,
               ChatLogPopupSize chatPopupSize =
                   ChatLogPopupSize::Medium) {
    App app;
    app.cfg = defaultConfig();
    app.cfg.language = language;
    app.cfg.talkMode = talkMode;
    app.cfg.chatLogFontSize = chatFontSize;  // a43 preview
    app.cfg.chatLogPopupSize = chatPopupSize;  // a44 preview
    if (avatarDemo) {
        // Abstract placeholder (not any character design) so
        // the circular avatar icon can be checked headlessly.
        app.avatarOverride = makePreviewAvatarImage();
        app.museNameOverride = "MyMuse";
    }
    AdapterEvent ignored;
    app.state.setTalkMode(talkMode, ignored);
    // Preview only renders pixels: never open a real connection.
    app.adapter = std::make_unique<LoggingAdapter>();
    if (stateName == "chatlog" || stateName == "chatlog-expanded") {
        // a25 preview: sample popups (generic text, both
        // languages renderable) over a transparent strip.
        app.cfg.chatLogEnabled = true;
        app.cfg.chatLogSeconds = 8;
        ChatPopupView v;
        v.now = 100.0;
        v.seconds = 8;
        v.keepExpanded = true;
        v.language = language;
        v.fontSize = chatFontSize;  // a43
        v.popupSize = chatPopupSize;  // a44
        v.museName = "MyMuse";
        if (language == Language::Japanese) {
            v.entries = {
                {"user",
                 "手首のUIの上にチャットのログを表示できる？",
                 96.0, 96.0},
                {"muse",
                 "できるよ。新しい発言がポップアップで出て、"
                 "設定した秒数が過ぎると消える仕組みだね。"
                 "表示と非表示も切り替えられるよ。"
                 "長い返答は3行まで表示されて、4行目からは"
                 "折りたたまれるよ。下の矢印を押すと全文が"
                 "表示されて、もう一度押すと折りたたまれる。"
                 "全文表示中は消えない設定も用意してあるよ。",
                 99.6, 99.6,
                 stateName == "chatlog-expanded"},
            };
        } else {
            v.entries = {
                {"user", "Can you show the chat log above the "
                         "wrist panel?",
                 96.0, 96.0},
                {"muse", "Yes. New messages pop up above the "
                         "panel and fade out after the seconds "
                         "you set. You can also hide them. "
                         "Long replies collapse to three lines; "
                         "tap the arrow below to read the full "
                         "text, and tap it again to fold it "
                         "back. Expanded entries can be kept "
                         "from expiring in the settings.",
                 99.6, 99.6,
                 stateName == "chatlog-expanded"},
            };
        }
        app.chatPanel.render(v);
        if (!writePng(path, app.chatPanel.data(),
                      app.chatPanel.width(),
                      app.chatPanel.height()))
            return 1;
        logPrintf("[muse-voice] preview written: %s (state=%s)\n",
                    path.c_str(), stateName.c_str());
        return 0;
    }
    // a42: dashboard-<tab> previews each settings tab.
    SettingsTab previewTab = SettingsTab::Call;
    bool dashboardPreview = stateName == "dashboard" ||
                            stateName == "dashboard-thumb";
    if (stateName.rfind("dashboard-", 0) == 0 &&
        stateName != "dashboard-thumb") {
        std::string suffix = stateName.substr(10);
        dashboardPreview = true;
        if (suffix == "display") previewTab = SettingsTab::Display;
        else if (suffix == "input") previewTab = SettingsTab::Input;
        else if (suffix == "browser")
            previewTab = SettingsTab::Browser;
        else if (suffix == "other") previewTab = SettingsTab::Other;
        else if (suffix != "call") dashboardPreview = false;
    }
    if (dashboardPreview) {
        if (stateName == "dashboard-thumb") {
            std::vector<uint8_t> thumb(
                DashboardPanel::kThumbSize * DashboardPanel::kThumbSize * 4);
            DashboardPanel::renderThumbnail(thumb.data(),
                                            app.museAvatar());
            if (!writePng(path, thumb.data(), DashboardPanel::kThumbSize,
                          DashboardPanel::kThumbSize))
                return 1;
        } else {
            app.diag.talkActive = app.diag.toggleActive =
                app.diag.muteActive = true;
            app.diag.globalInputKnown = true;
            app.diag.globalInputOn = false;
            app.diag.dashboardVisible = true;
            app.diag.lastEvent = "PUSH_TO_TALK PRESSED";
            app.diag.rawPressed = "L:- R:-";
            app.diag.inputAvailable = true;
            app.diag.leftDevice = 3;
            app.diag.rightDevice = 4;
            app.diag.scenePid = 1234;
            app.diag.lastEventAgeSec = 12;
            app.cfg.adapter = "embedded";  // a14 preview
            // Generic name in the preview image (a19).
            app.browserStatusOverride = "CONNECTED - READY";
            app.cfg.chatLogEnabled = true;
            app.cfg.chatLogSeconds = 8;
            app.settingsTab = previewTab;  // a42
            app.configPath =
                "C:\\Users\\user\\AppData\\Local\\"
                "SteamVRVoiceInterfaceForMuse\\"
                "steamvr-voice-interface-for-muse.cfg";
            app.cfg.update.repo = "owner/steamvr-voice-interface-for-muse";
            app.updater.init(app.cfg.update, MUSE_VOICE_VERSION_LABEL, ".");
            app.dashboard.render(app.dashboardView());
            if (!writePng(path, app.dashboard.data(),
                          DashboardPanel::kWidth, DashboardPanel::kHeight))
                return 1;
        }
        logPrintf("[muse-voice] preview written: %s (state=%s)\n", path.c_str(),
                    stateName.c_str());
        return 0;
    }
    if (stateName == "listening") app.dispatch(UiEvent::TalkPressed);
    else if (stateName == "speaking") {
        app.dispatch(UiEvent::ToggleConversation);
        app.dispatch(UiEvent::AdapterSpeakingStarted);
    } else if (stateName == "muted") app.dispatch(UiEvent::ToggleMute);
    else if (stateName == "grabbing") {
        app.placement.beginGrab(Transform::identity(),
                                Transform::identity());
        app.hover.update(Panel::grabRect().x + 100,
                         Panel::grabRect().y + 10);
    }
    app.panel.render(app.view());
    if (!writePng(path, app.panel.data(), Panel::kWidth, Panel::kHeight)) {
        logPrintf("[muse-voice] failed to write preview: %s\n", path.c_str());
        return 1;
    }
    logPrintf("[muse-voice] preview written: %s (state=%s)\n", path.c_str(),
                stateName.c_str());
    return 0;
}

// Headless browser-adapter check: connect (launching the dedicated
// browser if configured), print status, run a short event sequence.
// Useful on the PC desktop before putting the headset on, and in CI
// against a mock CDP server.
int runBrowserTest(const Config& cfg) {
    BrowserAdapter adapter(cfg.browser);
    auto waitStatus = [&](int seconds) {
        for (int i = 0; i < seconds * 4; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            if (adapter.status().connected) break;
        }
        BrowserStatus s = adapter.status();
        logPrintf("[muse-voice][browser-test] connected=%d inCall=%d "
                    "muted=%d login=%d status=%s error=%s\n",
                    s.connected ? 1 : 0, s.inCall ? 1 : 0,
                    s.muted ? 1 : 0, s.loginLikely ? 1 : 0,
                    s.summary().c_str(), s.error.c_str());
        std::fflush(stdout);
        return s;
    };
    BrowserStatus s = waitStatus(15);
    if (!s.connected) return 1;
    if (s.loginLikely) {
        logPrintf("[muse-voice][browser-test] login wait: sign in in "
                    "the browser window first; no buttons will be "
                    "clicked on the login page\n");
        return 2;
    }
    const AdapterEvent seq[] = {AdapterEvent::ConversationStarted,
                                AdapterEvent::TalkStarted,
                                AdapterEvent::TalkStopped,
                                AdapterEvent::MuteOff,
                                AdapterEvent::ConversationStopped};
    for (AdapterEvent ev : seq) {
        logPrintf("[muse-voice][browser-test] -> %s\n", toString(ev));
        adapter.onEvent(ev);
        std::this_thread::sleep_for(std::chrono::milliseconds(1200));
        waitStatus(1);
    }
    return 0;
}

int runDemo() {
    App app;
    app.cfg = defaultConfig();
    // Headless demo: record events only, open no connection.
    app.adapter = std::make_unique<LoggingAdapter>();
    logPrintf("[muse-voice] %s %s\n", appName(), MUSE_VOICE_VERSION_LABEL);
    logPrintf("[muse-voice] headless demo: simulated button sequence\n");
    const UiEvent seq[] = {UiEvent::ToggleConversation, UiEvent::TalkPressed,
                           UiEvent::TalkReleased,       UiEvent::ToggleMute,
                           UiEvent::ToggleMute,         UiEvent::TalkPressed,
                           UiEvent::TalkReleased,       UiEvent::ToggleConversation};
    for (UiEvent ev : seq) {
        app.dispatch(ev);
        app.panel.render(app.view());
        logPrintf("[muse-voice] status=%s subtitle=\"%s\"\n",
                    toString(app.state.status()),
                    app.state.subtitle().c_str());
    }
    return 0;
}

#ifdef MUSE_VOICE_HAVE_OPENVR
std::string findAsset(const std::string& exeDir, const std::string& rel) {
    for (const std::string& base : {exeDir, exeDir + "/..", std::string(".")}) {
        fs::path p = fs::path(base) / rel;
        std::error_code ec;
        if (fs::exists(p, ec)) return fs::absolute(p, ec).string();
    }
    return "";
}

vr::HmdMatrix34_t toVr(const Transform& t) {
    Mat34 m = mat34FromTransform(t);
    vr::HmdMatrix34_t out{};
    std::memcpy(out.m, m.m, sizeof(out.m));
    return out;
}
Transform fromVr(const vr::HmdMatrix34_t& in) {
    Mat34 m;
    std::memcpy(m.m, in.m, sizeof(m.m));
    return transformFromMat34(m);
}
// Absolute (standing universe) pose of a tracked device, if valid.
bool devicePose(vr::TrackedDeviceIndex_t idx, Transform& out) {
    if (idx == vr::k_unTrackedDeviceIndexInvalid) return false;
    vr::TrackedDevicePose_t poses[vr::k_unMaxTrackedDeviceCount];
    vr::VRSystem()->GetDeviceToAbsoluteTrackingPose(
        vr::TrackingUniverseStanding, 0.0f, poses,
        vr::k_unMaxTrackedDeviceCount);
    if (!poses[idx].bDeviceIsConnected || !poses[idx].bPoseIsValid)
        return false;
    out = fromVr(poses[idx].mDeviceToAbsoluteTracking);
    return true;
}

#ifdef MUSE_VOICE_HAVE_D3D11
// Persistent D3D11 texture updated in place and handed to SteamVR as a
// DXGI shared handle (v0.2.2).
//
// Why not SetOverlayRaw: it takes dimensions on every call and SteamVR
// treats each write as a brand-new texture (allocate + upload), so the
// panel visibly blinks out for a frame whenever its contents change.
// A persistent GPU texture written in place via UpdateSubresource and
// re-submitted with SetOverlayTexture has no reallocation, so content
// changes are seamless. Submitting the DXGI shared handle (instead of
// the ID3D11Texture2D pointer) also avoids the intermittent brief
// disappearance reported with TextureType_DirectX resubmission.
struct D3DPanelTexture {
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* context = nullptr;
    ID3D11Texture2D* texture = nullptr;
    HANDLE sharedHandle = nullptr;

    ~D3DPanelTexture() {
        if (texture) texture->Release();
        if (context) context->Release();
        if (device) device->Release();
    }
    bool init(uint32_t width, uint32_t height) {
        const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0,
                                            D3D_FEATURE_LEVEL_10_0};
        HRESULT hr = D3D11CreateDevice(
            nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, levels,
            ARRAYSIZE(levels), D3D11_SDK_VERSION, &device, nullptr,
            &context);
        if (FAILED(hr)) {
            logPrintf("[muse-voice] D3D11CreateDevice failed: 0x%08lx\n",
                        (unsigned long)hr);
            return false;
        }
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = width;
        desc.Height = height;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
        hr = device->CreateTexture2D(&desc, nullptr, &texture);
        if (FAILED(hr)) {
            logPrintf("[muse-voice] CreateTexture2D failed: 0x%08lx\n",
                        (unsigned long)hr);
            return false;
        }
        IDXGIResource* resource = nullptr;
        hr = texture->QueryInterface(__uuidof(IDXGIResource),
                                     (void**)&resource);
        if (SUCCEEDED(hr)) {
            hr = resource->GetSharedHandle(&sharedHandle);
            resource->Release();
        }
        if (FAILED(hr) || !sharedHandle) {
            logPrintf("[muse-voice] GetSharedHandle failed: 0x%08lx\n",
                        (unsigned long)hr);
            return false;
        }
        return true;
    }
    uint32_t width = 0, height = 0;
    // a45: the chat-log texture changes size with the popup
    // size setting; recreate just the texture (keeping the
    // device) when that happens. Only on a settings change,
    // never per frame.
    bool resize(uint32_t w, uint32_t h) {
        if (!device || !context) return false;
        if (texture && w == width && h == height) return true;
        if (texture) {
            texture->Release();
            texture = nullptr;
            sharedHandle = nullptr;
        }
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = w;
        desc.Height = h;
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
        HRESULT hr = device->CreateTexture2D(&desc, nullptr, &texture);
        if (FAILED(hr)) {
            logPrintf("[muse-voice] CreateTexture2D resize "
                      "failed: 0x%08lx\n",
                      (unsigned long)hr);
            return false;
        }
        IDXGIResource* resource = nullptr;
        hr = texture->QueryInterface(__uuidof(IDXGIResource),
                                     (void**)&resource);
        if (SUCCEEDED(hr)) {
            hr = resource->GetSharedHandle(&sharedHandle);
            resource->Release();
        }
        if (FAILED(hr) || !sharedHandle) {
            logPrintf("[muse-voice] GetSharedHandle resize "
                      "failed: 0x%08lx\n",
                      (unsigned long)hr);
            return false;
        }
        width = w;
        height = h;
        return true;
    }
    // Overwrite the texture contents in place (same allocation, so the
    // compositor never sees the texture go away).
    void upload(const uint8_t* rgba, uint32_t width) {
        context->UpdateSubresource(texture, 0, nullptr, rgba, width * 4,
                                   0);
        context->Flush();
    }
};
#endif  // MUSE_VOICE_HAVE_D3D11

int runOverlay(const std::string& exeDir, const std::string& configPath,
               App& app) {
    app.configPath = configPath;  // a42: Other tab
    vr::EVRInitError err = vr::VRInitError_None;
    vr::VR_Init(&err, vr::VRApplication_Overlay);
    if (err != vr::VRInitError_None) {
        logPrintf("[muse-voice] VR_Init failed: %s\n",
                    vr::VR_GetVRInitErrorAsEnglishDescription(err));
        logPrintf("[muse-voice] Is SteamVR running? (headless: use --demo / "
                    "--preview)\n");
        return 1;
    }
    logPrintf("[muse-voice] %s %s\n", appName(), MUSE_VOICE_VERSION_LABEL);
    logPrintf("[muse-voice] OpenVR overlay app started (adapter=%s)\n",
                app.adapter->name().c_str());

    // a15 self-update: only when update_repo is configured (public
    // GitHub repo; no account/token on the app side). The startup
    // check runs on a worker thread and only updates the settings
    // UI line; downloading/applying stay explicit button presses
    // unless update_auto_download is on.
    {
        std::error_code ec;
        std::string installDir = fs::absolute(exeDir, ec).string();
        if (installDir.empty()) installDir = exeDir;
        // Relaunch target after applying an update.
        app.exePath = installDir + "/" + exeFileName();
        app.updater.init(app.cfg.update, MUSE_VOICE_VERSION_LABEL, installDir);
        if (app.updater.enabled() && app.cfg.update.checkOnStart)
            app.updater.checkAsync();
    }

    // Input mode first: it decides which app manifest to register.
    // a6: the vrmanifest's action_manifest_path tells SteamVR this is
    // a SteamVR-Input app even before SetActionManifestPath is called
    // (Valve wiki, "Action manifest"), and legacy state is not sent
    // to action-manifest apps. a5 registered the manifest WITH
    // action_manifest_path in legacy mode too, so SteamVR kept
    // treating the app as an input app and the legacy lane stayed
    // focus-gated. Legacy mode therefore registers the -legacy
    // manifest (same app key, no action_manifest_path), which
    // also overwrites the a1-a5 registration.
    const bool legacyMode = (app.cfg.inputMode == "legacy");
    app.runningInputMode = legacyMode ? "legacy" : "actionset";
    app.diag.legacyMode = legacyMode;
    logPrintf("[muse-voice] button input mode: %s\n",
                app.runningInputMode.c_str());

    // Register app manifest (lets SteamVR show bindings when app
    // is off). a20 changed the app_key, so bindings/auto-launch
    // from a19 and earlier do not carry over (one-time reset).
    std::string vrmanifest =
        findAsset(exeDir, manifestRelPath(legacyMode));
    if (!vrmanifest.empty() && vr::VRApplications()) {
        auto e = vr::VRApplications()->AddApplicationManifest(
            vrmanifest.c_str(), false);
        logPrintf("[muse-voice] AddApplicationManifest(%s) -> %d\n",
                  vrmanifest.c_str(), (int)e);
        // a40: tie this process to the app_key so SteamVR's
        // binding UI and diagnostics attribute the running app
        // correctly, and verify the registration took: the app
        // was missing from the controller-binding list because
        // the vrmanifest carried no action_manifest_path (and
        // binary_path pointed inside assets/). Both are fixed in
        // the shipped manifest; log what SteamVR stored so a
        // stale registration is visible in muse-voice.log.
        uint32_t pid =
#ifdef _WIN32
            (uint32_t)GetCurrentProcessId();
#else
            (uint32_t)getpid();
#endif
        auto ie = vr::VRApplications()->IdentifyApplication(
            pid, steamVrAppKey());
        bool installed = vr::VRApplications()->IsApplicationInstalled(
            steamVrAppKey());
        char prop[512] = "";
        vr::EVRApplicationError perr = vr::VRApplicationError_None;
        vr::VRApplications()->GetApplicationPropertyString(
            steamVrAppKey(),
            vr::VRApplicationProperty_ActionManifestURL_String, prop,
            sizeof(prop), &perr);
        logPrintf("[muse-voice] application %s installed=%d "
                    "identify=%d actionManifest=%s (err=%d)\n",
                    steamVrAppKey(), installed ? 1 : 0, (int)ie,
                    prop[0] ? prop : "(none)", (int)perr);
    } else {
        logPrintf("[muse-voice] WARNING: vrmanifest not found; "
                    "SteamVR binding UI will not list this app\n");
    }

    // SteamVR Input actions (push-to-talk etc.). Absolute path required.
    //
    // Two action sets (a2): conversation actions live in /actions/muse_voice
    // and are activated at overlay-global priority, so the buttons work
    // even when the laser pointer is NOT on the panel. At priority 0 an
    // overlay app only receives SteamVR Input while it has input focus
    // (laser intersecting the panel), which was the a1 bug: controller
    // buttons did nothing unless pointing at the panel.
    // Panel actions (grab/reset/distance) stay at normal priority in
    // /actions/muse_voice_panel so e.g. the right trigger is not taken away
    // from the scene app when it is not being used to drag the panel.
    vr::VRActionSetHandle_t actionSet = vr::k_ulInvalidActionSetHandle;
    vr::VRActionSetHandle_t panelActionSet = vr::k_ulInvalidActionSetHandle;
    vr::VRActionHandle_t actTalk = vr::k_ulInvalidActionHandle;
    vr::VRActionHandle_t actToggle = vr::k_ulInvalidActionHandle;
    vr::VRActionHandle_t actMute = vr::k_ulInvalidActionHandle;
    vr::VRActionHandle_t actGrab = vr::k_ulInvalidActionHandle;
    vr::VRActionHandle_t actReset = vr::k_ulInvalidActionHandle;
    vr::VRActionHandle_t actDistance = vr::k_ulInvalidActionHandle;
    // a40: own-laser click inputs (right trigger / grip).
    vr::VRActionHandle_t actPointerClick = vr::k_ulInvalidActionHandle;
    vr::VRActionHandle_t actPointerGrip = vr::k_ulInvalidActionHandle;
    // a6: ACTION SET at normal priority (0) is the default again.
    // Same-priority action sets in different apps both execute, so
    // the game keeps its buttons without the overlay-global band
    // (which needed the developer setting and stole bound buttons).
    // What actually gated input on the laser in a1-a5 was the wrist
    // panel's MakeOverlaysInteractiveIfVisible flag (see below), not
    // the priority. Legacy polling remains available, but note the
    // legacy lane only carries the controller profile's
    // legacy_binding mapping, which for frame_controller may not
    // include bumper/dpad at all.
    std::string actions = findAsset(exeDir, "assets/input/actions.json");
    if (legacyMode) {
        logPrintf("[muse-voice] legacy polling: action manifest not set, "
                    "buttons are read without consuming them (game "
                    "keeps its buttons).\n");
    } else if (!actions.empty() && vr::VRInput()) {
        auto e = vr::VRInput()->SetActionManifestPath(actions.c_str());
        logPrintf("[muse-voice] SetActionManifestPath(%s) -> %d\n",
                    actions.c_str(), (int)e);
        vr::VRInput()->GetActionSetHandle("/actions/muse_voice", &actionSet);
        vr::VRInput()->GetActionSetHandle("/actions/muse_voice_panel",
                                          &panelActionSet);
        vr::VRInput()->GetActionHandle("/actions/muse_voice/in/push_to_talk",
                                       &actTalk);
        vr::VRInput()->GetActionHandle("/actions/muse_voice/in/toggle_conversation",
                                       &actToggle);
        vr::VRInput()->GetActionHandle("/actions/muse_voice/in/toggle_mute",
                                       &actMute);
        vr::VRInput()->GetActionHandle("/actions/muse_voice_panel/in/grab_panel",
                                       &actGrab);
        vr::VRInput()->GetActionHandle("/actions/muse_voice_panel/in/reset_placement",
                                       &actReset);
        vr::VRInput()->GetActionHandle("/actions/muse_voice_panel/in/grab_distance",
                                       &actDistance);
        vr::VRInput()->GetActionHandle(
            "/actions/muse_voice_panel/in/pointer_click",
            &actPointerClick);
        vr::VRInput()->GetActionHandle(
            "/actions/muse_voice_panel/in/pointer_grip",
            &actPointerGrip);
    } else {
        logPrintf("[muse-voice] WARNING: actions.json not found; controller "
                    "buttons disabled, panel clicks still work.\n");
    }
    // Overlay-global priority is gated by a SteamVR developer setting
    // ("Enable global input from overlays (Experimental)" /
    // globalActionSetPriority). openvr.h is explicit: "This system
    // must be enabled by the ... setting in the developer section of
    // SteamVR settings." With it OFF, SteamVR ignores the global
    // priority band entirely and an overlay app only receives
    // SteamVR Input while it has input focus (laser intersecting the
    // panel) -- exactly the a2/a3 report that buttons only work
    // while pointing at the panel, despite the global priority.
    // There is no app-side way around that gate; the setting itself
    // must be ON. a4 therefore (1) re-reads it periodically so the
    // dashboard diagnostics always show the live state, and (2)
    // offers an explicit "ENABLE GLOBAL INPUT" button in the
    // dashboard that writes the setting via IVRSettings::SetBool.
    // Nothing is changed unless the user taps that button.
    auto refreshGlobalInput = [&](bool logAlways) {
        if (!vr::VRSettings()) return;
        vr::EVRSettingsError serr = vr::VRSettingsError_None;
        bool on = vr::VRSettings()->GetBool(
            vr::k_pch_SteamVR_Section,
            vr::k_pch_SteamVR_AllowGlobalActionSetPriority, &serr);
        bool known = (serr == vr::VRSettingsError_None);
        if (logAlways || known != app.diag.globalInputKnown ||
            on != app.diag.globalInputOn) {
            logPrintf("[muse-voice] SteamVR global overlay input "
                        "(globalActionSetPriority): %s (err=%d)\n",
                        on ? "ON" : "OFF", (int)serr);
            app.dashDirty = true;
        }
        app.diag.globalInputKnown = known;
        app.diag.globalInputOn = on;
    };
    refreshGlobalInput(true);
    if (app.diag.globalInputOn)
        logPrintf(
            "[muse-voice] NOTE: SteamVR global overlay input is ON. a6 "
            "does not need it (normal-priority actions); leaving it "
            "ON can take bound buttons away from the game in apps "
            "that use the overlay-global priority band. You can "
            "turn it OFF from the Muse dashboard tab.\n");

    vr::VROverlayHandle_t overlay = vr::k_ulOverlayHandleInvalid;
    auto oerr = vr::VROverlay()->CreateOverlay(
        "com.namekotuki.steamvr-voice-interface-for-muse.panel", appName(), &overlay);
    if (oerr != vr::VROverlayError_None) {
        logPrintf("[muse-voice] CreateOverlay failed: %d\n", (int)oerr);
        vr::VR_Shutdown();
        return 1;
    }
    vr::VROverlay()->SetOverlayWidthInMeters(overlay,
                                             app.cfg.panelWidthMeters);
    vr::VROverlay()->SetOverlayAlpha(overlay, 0.97f);
    vr::HmdVector2_t mouseScale{(float)Panel::kWidth, (float)Panel::kHeight};
    vr::VROverlay()->SetOverlayMouseScale(overlay, &mouseScale);
    // a6 ROOT CAUSE: MakeOverlaysInteractiveIfVisible puts SteamVR
    // into laser-mouse mode whenever the overlay is visible
    // (OpenVR 1.1.3 notes: "This will prevent the scene application
    // from receiving any input"). With it permanently on, SteamVR
    // treated the wrist panel as the input-focus surface and only
    // delivered controller buttons (action sets AND legacy state)
    // while the laser intersected the panel -- the a1-a5 report.
    // It is now requested only while the pointer ray actually aims
    // at the panel (see the main loop), so buttons and the game are
    // untouched the rest of the time.
    vr::VROverlay()->SetOverlayFlag(
        overlay, vr::VROverlayFlags_MakeOverlaysInteractiveIfVisible,
        false);
    vr::VROverlay()->SetOverlayInputMethod(
        overlay, vr::VROverlayInputMethod_None);

    // Texture presentation (v0.2.2): persistent D3D11 textures updated
    // in place on Windows; SetOverlayRaw only as a fallback (other
    // platforms, or if D3D11/shared-handle setup fails). The fallback
    // path blinks briefly on content change, which is exactly the bug
    // this avoids, so log clearly which path is active. The wrist
    // panel and the dashboard panel each get their own texture.
#ifdef MUSE_VOICE_HAVE_D3D11
    D3DPanelTexture gpuTexture;
    bool useGpuTexture = gpuTexture.init(Panel::kWidth, Panel::kHeight);
    D3DPanelTexture dashGpuTexture;
    bool useDashGpuTexture =
        dashGpuTexture.init(DashboardPanel::kWidth, DashboardPanel::kHeight);
    if (!useGpuTexture || !useDashGpuTexture)
        logPrintf("[muse-voice] WARNING: D3D11 texture unavailable; falling "
                    "back to SetOverlayRaw (panel may blink on content "
                    "change).\n");
#else
    bool useGpuTexture = false;
    bool useDashGpuTexture = false;
#endif
    auto present = [&](vr::VROverlayHandle_t handle,
                       const uint8_t* data, int w, int h,
                       bool& useGpu
#ifdef MUSE_VOICE_HAVE_D3D11
                       ,
                       D3DPanelTexture& gpu
#endif
                       ) {
#ifdef MUSE_VOICE_HAVE_D3D11
        if (useGpu) {
            gpu.upload(data, (uint32_t)w);
            vr::Texture_t tex{};
            tex.handle = gpu.sharedHandle;
            tex.eType = vr::TextureType_DXGISharedHandle;
            tex.eColorSpace = vr::ColorSpace_Auto;
            auto e = vr::VROverlay()->SetOverlayTexture(handle, &tex);
            if (e == vr::VROverlayError_None) return;
            logPrintf("[muse-voice] WARNING: SetOverlayTexture failed (%d); "
                        "falling back to SetOverlayRaw.\n",
                        (int)e);
            useGpu = false;
        }
#else
        (void)useGpu;
#endif
        vr::VROverlay()->SetOverlayRaw(handle, (void*)data, w, h, 4);
    };
    auto presentPanel = [&]() {
        present(overlay, app.panel.data(), Panel::kWidth, Panel::kHeight,
                useGpuTexture
#ifdef MUSE_VOICE_HAVE_D3D11
                ,
                gpuTexture
#endif
        );
    };
    // Upload the first frame before showing, so the panel never
    // appears blank.
    app.panel.render(app.view());
    presentPanel();
    app.dirty = false;
    logPrintf("[muse-voice] panel texture path: %s\n",
                useGpuTexture ? "D3D11 shared handle (in-place updates)"
                              : "SetOverlayRaw (fallback)");
    app.chatPopups.setEnabled(app.cfg.chatLogEnabled);
    app.chatPopups.setSeconds(app.cfg.chatLogSeconds);
    app.chatPopups.setKeepExpanded(app.cfg.chatLogKeepExpanded);
    logPrintf("[muse-voice] chat log popup: %s, %d sec/entry, "
                "keep-expanded %s, font %s, popup %s\n",
                app.cfg.chatLogEnabled ? "ON" : "OFF",
                app.cfg.chatLogSeconds,
                app.cfg.chatLogKeepExpanded ? "ON" : "OFF",
                chatLogFontSizeCode(app.cfg.chatLogFontSize),
                chatLogPopupSizeCode(app.cfg.chatLogPopupSize));
    app.wristVisible = app.cfg.startVisible;
    if (app.wristVisible) vr::VROverlay()->ShowOverlay(overlay);

    // a25: chat-log popup strip, its own overlay above the
    // wrist panel (same width, panel-local +Y). a26: the
    // expand/collapse arrow is clickable, but the strip is
    // still passive by default: mouse input + interactive
    // flag are requested ONLY while the laser aims at an
    // actual bubble (same a6 gating as the wrist panel), so
    // it cannot steal laser focus or controller buttons the
    // rest of the time. Shown only while popups are live and
    // the panel is up.
    vr::VROverlayHandle_t chatOverlay = vr::k_ulOverlayHandleInvalid;
    {
        auto cerr = vr::VROverlay()->CreateOverlay(
            "com.namekotuki.steamvr-voice-interface-for-muse.chatlog",
            appName(), &chatOverlay);
        if (cerr != vr::VROverlayError_None) {
            logPrintf("[muse-voice] WARNING: chat-log overlay "
                        "creation failed (%d); popups disabled.\n",
                        (int)cerr);
            chatOverlay = vr::k_ulOverlayHandleInvalid;
        } else {
            vr::VROverlay()->SetOverlayWidthInMeters(
                chatOverlay,
                chatLogPopupWidthMeters(app.cfg.panelWidthMeters,
                                        app.cfg.chatLogPopupSize));
            vr::VROverlay()->SetOverlayAlpha(chatOverlay, 0.97f);
            vr::VROverlay()->SetOverlayInputMethod(
                chatOverlay, vr::VROverlayInputMethod_None);
            // a45: texture size follows the popup size.
            vr::HmdVector2_t chatScale{
                (float)chatPopupTextureWidth(
                    app.cfg.chatLogPopupSize),
                (float)chatPopupTextureHeight(
                    app.cfg.chatLogPopupSize)};
            vr::VROverlay()->SetOverlayMouseScale(chatOverlay,
                                                  &chatScale);
            // a31: explicit passive start, same as the wrist
            // panel; the strip must never request laser-mouse
            // mode before the aiming gate below asks for it.
            vr::VROverlay()->SetOverlayFlag(
                chatOverlay,
                vr::VROverlayFlags_MakeOverlaysInteractiveIfVisible,
                false);
            vr::VROverlay()->HideOverlay(chatOverlay);
        }
    }
#ifdef MUSE_VOICE_HAVE_D3D11
    D3DPanelTexture chatGpuTexture;
    bool useChatGpuTexture = chatGpuTexture.init(
        chatPopupTextureWidth(app.cfg.chatLogPopupSize),
        chatPopupTextureHeight(app.cfg.chatLogPopupSize));
#else
    bool useChatGpuTexture = false;
#endif
    auto presentChat = [&]() {
        if (chatOverlay == vr::k_ulOverlayHandleInvalid) return;
        int cw = app.chatPanel.width();
        int ch = app.chatPanel.height();
#ifdef MUSE_VOICE_HAVE_D3D11
        // a45: popup-size change resized the texture; follow
        // it in the GPU texture and the mouse scale.
        if (useChatGpuTexture &&
            (chatGpuTexture.width != (uint32_t)cw ||
             chatGpuTexture.height != (uint32_t)ch)) {
            useChatGpuTexture = chatGpuTexture.resize(cw, ch);
            vr::HmdVector2_t chatScale{(float)cw, (float)ch};
            vr::VROverlay()->SetOverlayMouseScale(chatOverlay,
                                                  &chatScale);
            logPrintf("[muse-voice] chat log texture: %dx%d "
                      "(popup %s)\n",
                      cw, ch,
                      chatLogPopupSizeCode(
                          app.cfg.chatLogPopupSize));
        }
#endif
        present(chatOverlay, app.chatPanel.data(), cw, ch,
                useChatGpuTexture
#ifdef MUSE_VOICE_HAVE_D3D11
                ,
                chatGpuTexture
#endif
        );
    };
    // Popup centre offset in panel-local space: half the panel
    // height + half the popup height + a small gap, along +Y.
    // a44: popup width in meters (panel width x popup-size
    // scale; Medium = panel width, the pre-a44 size).
    auto chatWidthMeters = [&]() {
        return chatLogPopupWidthMeters(app.cfg.panelWidthMeters,
                                       app.cfg.chatLogPopupSize);
    };
    auto chatLocalOffset = [&]() {
        Transform t;
        float pw = app.cfg.panelWidthMeters;
        float cw = chatWidthMeters();
        // Half the panel height + half the popup height + gap.
        t.position = {0.0f,
                      pw * (float)Panel::kHeight /
                              (2.0f * (float)Panel::kWidth) +
                          cw * (float)ChatPopupPanel::kHeight /
                              (2.0f * (float)ChatPopupPanel::kWidth) +
                          0.012f,
                      0.0f};
        return t;
    };
    bool chatShown = false;

    // a40: the app's own laser pointer. Two passive overlays: a
    // thin beam quad stretched along the pointer controller's -Z
    // and a small cursor dot at the hit point. Neither ever
    // requests SteamVR laser-mouse mode, so the conversation
    // action set stays ACTIVE while aiming (the a39 log showed
    // push_to_talk/toggle/mute going inactive the moment the
    // SteamVR laser became interactive, which is why controller
    // unmute stopped working while panel clicks still worked).
    vr::VROverlayHandle_t laserOverlay = vr::k_ulOverlayHandleInvalid;
    vr::VROverlayHandle_t cursorOverlay = vr::k_ulOverlayHandleInvalid;
    {
        auto makePassive = [&](const char* key,
                               vr::VROverlayHandle_t& handle) {
            auto e = vr::VROverlay()->CreateOverlay(key, appName(),
                                                    &handle);
            if (e != vr::VROverlayError_None) {
                logPrintf("[muse-voice] WARNING: CreateOverlay(%s) "
                            "failed (%d); own laser degraded\n",
                            key, (int)e);
                handle = vr::k_ulOverlayHandleInvalid;
                return;
            }
            vr::VROverlay()->SetOverlayInputMethod(
                handle, vr::VROverlayInputMethod_None);
            vr::VROverlay()->SetOverlayFlag(
                handle,
                vr::VROverlayFlags_MakeOverlaysInteractiveIfVisible,
                false);
            vr::VROverlay()->HideOverlay(handle);
        };
        makePassive(
            "com.namekotuki.steamvr-voice-interface-for-muse.laser",
            laserOverlay);
        makePassive(
            "com.namekotuki.steamvr-voice-interface-for-muse.cursor",
            cursorOverlay);
        if (laserOverlay != vr::k_ulOverlayHandleInvalid) {
            // Beam texture: 4x1024, teal core fading toward the
            // far end (texture top = far end after the -90 deg X
            // rotation applied per frame). Overlay height follows
            // the aspect ratio, so width = length/256.
            constexpr int kBeamW = 4, kBeamH = 1024;
            std::vector<uint8_t> beam(kBeamW * kBeamH * 4);
            for (int y = 0; y < kBeamH; ++y) {
                float t = (float)y / (float)(kBeamH - 1);  // 0=top
                uint8_t a = (uint8_t)(70 + 170 * t);
                for (int x = 0; x < kBeamW; ++x) {
                    uint8_t* px = &beam[(y * kBeamW + x) * 4];
                    bool core = (x == 1 || x == 2);
                    px[0] = core ? 190 : 45;
                    px[1] = core ? 255 : 212;
                    px[2] = core ? 240 : 191;
                    px[3] = core ? a : (uint8_t)(a / 3);
                }
            }
            vr::VROverlay()->SetOverlayRaw(laserOverlay, beam.data(),
                                           kBeamW, kBeamH, 4);
            vr::VROverlay()->SetOverlayAlpha(laserOverlay, 0.9f);
        }
        if (cursorOverlay != vr::k_ulOverlayHandleInvalid) {
            constexpr int kDot = 64;
            std::vector<uint8_t> dot(kDot * kDot * 4, 0);
            for (int y = 0; y < kDot; ++y)
                for (int x = 0; x < kDot; ++x) {
                    float dx = x - kDot / 2 + 0.5f;
                    float dy = y - kDot / 2 + 0.5f;
                    float r = std::sqrt(dx * dx + dy * dy);
                    uint8_t* px = &dot[(y * kDot + x) * 4];
                    if (r < 7.0f) {  // filled centre
                        px[0] = 255; px[1] = 209; px[2] = 102;
                        px[3] = 255;
                    } else if (r < 15.0f && r > 11.0f) {  // ring
                        px[0] = 45; px[1] = 212; px[2] = 191;
                        px[3] = 230;
                    }
                }
            vr::VROverlay()->SetOverlayRaw(cursorOverlay, dot.data(),
                                           kDot, kDot, 4);
            vr::VROverlay()->SetOverlayWidthInMeters(cursorOverlay,
                                                     0.016f);
        }
        logPrintf("[muse-voice] own laser pointer: %s "
                    "(own_laser in config / settings footer) "
                    "angle pitch=%+.0f yaw=%+.0f\n",
                    app.cfg.ownLaser ? "ON" : "OFF (SteamVR laser)",
                    (double)app.cfg.laserPitchDegrees,
                    (double)app.cfg.laserYawDegrees);
    }
    auto lastChatUpload = std::chrono::steady_clock::now() -
                          std::chrono::seconds(1);

    // SteamVR dashboard settings panel (a3): CreateDashboardOverlay
    // puts a Muse tab (thumbnail) in the SteamVR dashboard; selecting
    // it shows this settings UI with full laser input focus, so every
    // setting can be changed from inside VR even while controller
    // buttons outside the dashboard are not reaching the app. The
    // wrist panel stays visible alongside it (toggleable in the UI).
    vr::VROverlayHandle_t dashOverlay = vr::k_ulOverlayHandleInvalid;
    vr::VROverlayHandle_t dashThumb = vr::k_ulOverlayHandleInvalid;
    auto presentDashboard = [&]() {
        if (dashOverlay == vr::k_ulOverlayHandleInvalid) return;
        present(dashOverlay, app.dashboard.data(), DashboardPanel::kWidth,
                DashboardPanel::kHeight, useDashGpuTexture
#ifdef MUSE_VOICE_HAVE_D3D11
                ,
                dashGpuTexture
#endif
        );
    };
    {
        auto derr = vr::VROverlay()->CreateDashboardOverlay(
            "com.namekotuki.steamvr-voice-interface-for-muse.dashboard", appName(), &dashOverlay,
            &dashThumb);
        if (derr != vr::VROverlayError_None) {
            logPrintf("[muse-voice] WARNING: CreateDashboardOverlay failed "
                        "(%d); dashboard settings unavailable, wrist "
                        "panel only.\n",
                        (int)derr);
            dashOverlay = vr::k_ulOverlayHandleInvalid;
            dashThumb = vr::k_ulOverlayHandleInvalid;
        } else {
            vr::VROverlay()->SetOverlayWidthInMeters(dashOverlay, 2.0f);
            vr::VROverlay()->SetOverlayInputMethod(
                dashOverlay, vr::VROverlayInputMethod_Mouse);
            vr::HmdVector2_t dashScale{(float)DashboardPanel::kWidth,
                                       (float)DashboardPanel::kHeight};
            vr::VROverlay()->SetOverlayMouseScale(dashOverlay, &dashScale);
            // Tab icon: generic mark until the avatar is
            // fetched, then re-uploaded with it (a24, see the
            // adapter-status watch in the main loop).
            std::vector<uint8_t> thumb(DashboardPanel::kThumbSize *
                                       DashboardPanel::kThumbSize * 4);
            DashboardPanel::renderThumbnail(thumb.data(),
                                            app.museAvatar());
            vr::VROverlay()->SetOverlayRaw(
                dashThumb, thumb.data(), DashboardPanel::kThumbSize,
                DashboardPanel::kThumbSize, 4);
            app.dashboard.render(app.dashboardView());
            presentDashboard();
            app.dashDirty = false;
            logPrintf("[muse-voice] dashboard overlay created: open the "
                        "SteamVR dashboard (system button) and pick "
                        "the Muse tab.\n");
        }
    }
    // Auto-launch state (dashboard toggle); stored by SteamVR
    // against the app_key, not in the config file.
    if (vr::VRApplications())
        app.autoLaunch =
            vr::VRApplications()->GetApplicationAutoLaunch(steamVrAppKey());

    // Mutable: the dashboard can switch the wrist hand live.
    vr::ETrackedControllerRole role =
        (app.cfg.hand == "right") ? vr::TrackedControllerRole_RightHand
                                  : vr::TrackedControllerRole_LeftHand;
    vr::ETrackedControllerRole pointerRole =
        (app.cfg.hand == "right") ? vr::TrackedControllerRole_LeftHand
                                  : vr::TrackedControllerRole_RightHand;
    vr::TrackedDeviceIndex_t device = vr::k_unTrackedDeviceIndexInvalid;
    vr::TrackedDeviceIndex_t pointerDevice =
        vr::k_unTrackedDeviceIndexInvalid;
    bool prevTalk = false;
    bool prevLegacyToggle = false, prevLegacyMute = false;
    bool prevLegacyReset = false, prevLegacyGrab = false;
    auto appStart = std::chrono::steady_clock::now();
    auto lastInputEventAt = appStart;
    bool haveInputEvent = false;
    auto lastDeviceCheck = std::chrono::steady_clock::now() -
                           std::chrono::seconds(2);  // check immediately
    auto lastFrame = std::chrono::steady_clock::now();
    // Texture uploads are rate-limited as a second line of defence
    // against flicker: even a genuine rapid toggle (laser jittering
    // on a button edge) can re-upload at most ~30x/s, and the final
    // state is always uploaded once the interval elapses.
    auto lastUpload = lastFrame - std::chrono::seconds(1);
    auto lastDashUpload = lastUpload;
    constexpr auto kMinUploadInterval = std::chrono::milliseconds(33);

    // Panel always follows the wrist; grabbing adjusts its offset
    // relative to the controller. Start from the saved offset if any.
    app.placement = PanelPlacement(defaultWristOffset(app.cfg));
    if (app.cfg.hasSavedOffset) {
        app.placement.setOffset(app.cfg.savedOffset);
        logPrintf("[muse-voice] restored saved wrist offset\n");
    }
    app.dirty = true;  // view may differ now placement is known
    Transform lastWristPose;  // for endGrab if the pose drops out
    bool haveWristPose = false;
    bool placementDirty = true;  // (re)apply transform to the overlay
    bool laserInteractive = false;  // laser-mouse mode requested (a6)
    bool chatLaserInteractive = false;  // a26: same gating, chat strip
    // a31: temporal latches + SteamVR's own laser-inside
    // report (mouse events). The computed ray alone flickered
    // the laser off while the user was still aiming (panel
    // moves with the wrist; SteamVR's laser direction is not
    // exactly controller -Z). See LaserLatch in placement.hpp.
    LaserLatch laserLatch(2.0);
    LaserLatch chatLaserLatch(1.2);
    bool panelMouseInside = false;
    bool chatMouseInside = false;
    bool aimingAtChat = false;  // for the 10 s diag dump
    bool chatForceRedraw = false;       // a26: arrow hover/toggle
    // a40 own-laser state, recomputed every frame in the loop.
    bool ownAimingPanel = false;  // ray hits the wrist panel
    bool ownAimingChat = false;   // ray hits a chat bubble
    bool ownNearPanel = false;    // ray near panel/chat: beam shown
    RayPanelHit ownPanelHit, ownChatHit;
    int ownChatHitX = 0, ownChatHitY = 0;  // strip pixels
    PointerClickGate pointerGate;
    bool pointerDown = false;     // trigger/grip held (own laser)
    bool laserShown = false, cursorShown = false;
    enum class GrabSource { None, Mouse, Action };
    GrabSource grabSource = GrabSource::None;
    vr::TrackedDeviceIndex_t grabDevice = vr::k_unTrackedDeviceIndexInvalid;

    auto saveOffset = [&]() {
        if (saveOffsetToConfig(configPath, app.placement.offset()))
            logPrintf("[muse-voice] wrist offset saved to %s\n",
                        configPath.c_str());
        else
            logPrintf("[muse-voice] WARNING: could not save wrist offset "
                        "to %s\n",
                        configPath.c_str());
    };
    auto saveSettings = [&]() {
        app.cfg.startVisible = app.wristVisible;
        if (saveSettingsToConfig(configPath, app.cfg))
            logPrintf("[muse-voice] settings saved to %s\n",
                        configPath.c_str());
        else
            logPrintf("[muse-voice] WARNING: could not save settings "
                        "to %s\n",
                        configPath.c_str());
    };
    // Panel's current absolute transform (wrist pose x offset).
    auto currentPanelTransform = [&]() {
        if (app.placement.grabbing())
            return app.placement.grabTransform();
        Transform pose;
        if (devicePose(device, pose)) {
            lastWristPose = pose;
            haveWristPose = true;
            return pose * app.placement.offset();
        }
        Transform fallback;  // fixed debug spot, matches fallback below
        fallback.position = {0.0f, 1.35f, -0.8f};
        return fallback;
    };
    auto beginGrab = [&](vr::TrackedDeviceIndex_t pointerIdx,
                         GrabSource source) {
        if (app.placement.grabbing()) return;
        Transform pointer;
        if (!devicePose(pointerIdx, pointer)) {
            logPrintf("[muse-voice] grab: pointer pose unavailable\n");
            return;
        }
        app.placement.beginGrab(pointer, currentPanelTransform());
        grabSource = source;
        grabDevice = pointerIdx;
        app.dirty = true;
        logPrintf("[muse-voice] grab started (drag the panel; on release "
                    "that spot becomes its new wrist offset)\n");
    };
    auto endGrab = [&](GrabSource source) {
        if (!app.placement.grabbing() || grabSource != source) return;
        // Convert the dropped spot into wrist-controller space; the
        // panel keeps following the wrist with that new offset.
        Transform wrist;
        if (devicePose(device, wrist)) {
            lastWristPose = wrist;
            haveWristPose = true;
        } else if (haveWristPose) {
            wrist = lastWristPose;
        } else {
            logPrintf("[muse-voice] grab cancelled: no wrist pose\n");
            app.placement.cancelGrab();
            grabSource = GrabSource::None;
            placementDirty = true;
            app.dirty = true;
            return;
        }
        Transform off = app.placement.endGrab(wrist);
        grabSource = GrabSource::None;
        grabDevice = vr::k_unTrackedDeviceIndexInvalid;
        placementDirty = true;
        app.dirty = true;
        app.dashDirty = true;
        saveOffset();
        logPrintf("[muse-voice] grab ended: new wrist offset "
                    "(%.2f, %.2f, %.2f) m\n",
                    off.position.x, off.position.y, off.position.z);
    };
    auto resetPlacement = [&]() {
        app.placement.resetToDefault();
        grabSource = GrabSource::None;
        placementDirty = true;
        app.dirty = true;
        app.dashDirty = true;
        saveOffset();
        // a43: placement reset also returns the wrist panel
        // to the default width (0.20 m).
        if (app.cfg.panelWidthMeters != kPanelWidthDefault) {
            app.cfg.panelWidthMeters = kPanelWidthDefault;
            vr::VROverlay()->SetOverlayWidthInMeters(
                overlay, app.cfg.panelWidthMeters);
            if (chatOverlay != vr::k_ulOverlayHandleInvalid)
                vr::VROverlay()->SetOverlayWidthInMeters(
                    chatOverlay, chatWidthMeters());
            placementDirty = true;  // popup offset scales too
            saveSettings();
        }
        logPrintf("[muse-voice] wrist offset reset to default "
                    "(panel width %.2f m)\n",
                    (double)app.cfg.panelWidthMeters);
    };

    // a40: panel/chat click handling shared by the SteamVR laser
    // mouse events and the own laser, so both paths behave the
    // same (grab bar drag, talk hold, chat expand arrow).
    auto panelPointerDown = [&](int x, int y,
                                vr::TrackedDeviceIndex_t idx) {
        switch (Panel::hitTest(x, y)) {
            case PanelButton::GrabBar:
                if (idx == vr::k_unTrackedDeviceIndexInvalid)
                    idx = pointerDevice;
                beginGrab(idx, GrabSource::Mouse);
                break;
            case PanelButton::ResetPlacement:
                resetPlacement();
                break;
            case PanelButton::Talk:
                if (app.cfg.talkMode != TalkMode::Toggle)
                    app.panelTalkHeld = true;
                app.dispatch(UiEvent::TalkPressed);
                break;
            case PanelButton::ToggleConversation:
                app.dispatch(UiEvent::ToggleConversation);
                break;
            case PanelButton::None: break;
        }
    };
    auto panelPointerUp = [&]() {
        endGrab(GrabSource::Mouse);
        if (app.panelTalkHeld) {
            app.panelTalkHeld = false;
            app.dispatch(UiEvent::TalkReleased);
        }
    };
    auto chatPointerDown = [&](int x, int y, double nowSec) {
        int hit = ChatPopupPanel::hitTestArrow(app.chatView(nowSec),
                                               x, y);
        if (hit >= 0 &&
            app.chatPopups.toggleExpanded((size_t)hit, nowSec)) {
            bool expanded = app.chatPopups.entries()[hit].expanded;
            logPrintf("[muse-voice] chat log entry %s "
                        "(keep-expanded %s)\n",
                        expanded ? "expanded to full text"
                                 : "collapsed to 3 lines",
                        app.cfg.chatLogKeepExpanded ? "ON" : "OFF");
            chatForceRedraw = true;
        }
    };

    // Shared settings-button handler: SteamVR dashboard laser clicks
    // and the Windows desktop settings window (a8) both call this,
    // so the two surfaces can never drift apart.
#ifdef _WIN32
    std::unique_ptr<DesktopSettingsWindow> desktopWindow;
#endif
    auto handleDashboardButton = [&](DashboardButton btn) {
        switch (btn) {
            case DashboardButton::ToggleConversation:
                app.dispatch(UiEvent::ToggleConversation);
                break;
            case DashboardButton::ToggleMute:
                app.dispatch(UiEvent::ToggleMute);
                break;
            // a19: config-file-only connections; no UI button
            // reaches these cases (kept for completeness).
            case DashboardButton::AdapterLogging:
                app.setAdapter("logging");
                saveSettings();
                break;
            case DashboardButton::AdapterHotkey:
                app.setAdapter("hotkey");
                saveSettings();
                break;
            case DashboardButton::AdapterBrowser:
                app.setAdapter("browser");
                saveSettings();
                break;
            case DashboardButton::AdapterEmbedded:
                app.setAdapter("embedded");
                saveSettings();
                break;
            case DashboardButton::BrowserAuto:
            case DashboardButton::BrowserChromium:
            case DashboardButton::BrowserChrome:
            case DashboardButton::BrowserEdge: {
                std::string kind =
                    btn == DashboardButton::BrowserAuto
                        ? "auto"
                        : btn == DashboardButton::BrowserChromium
                              ? "chromium"
                              : btn == DashboardButton::BrowserChrome
                                    ? "chrome"
                                    : "edge";
                app.setBrowserKind(kind);
                saveSettings();
                break;
            }
            case DashboardButton::RelaunchBrowser:
                // a11 manual recovery / a14 show embedded window.
                // Also switches to the browser connection when no
                // web connection is selected. a42: in tab mode
                // the embedded page lives in the desktop
                // settings window's Browser tab, so surface it.
                if (app.cfg.adapter != "browser" &&
                    app.cfg.adapter != "embedded") {
                    app.setAdapter("browser");
                    saveSettings();
                }
                if (app.cfg.adapter == "embedded" &&
                    !app.browserSeparateWindow) {
                    app.settingsTab = SettingsTab::Browser;
                    app.dashHover.clear();
#ifdef _WIN32
                    if (desktopWindow) desktopWindow->show();
#endif
                }
                if (app.adapter) app.adapter->relaunchBrowser();
                break;
            case DashboardButton::HandLeft:
            case DashboardButton::HandRight: {
                std::string hand =
                    btn ==
                            DashboardButton::HandLeft
                        ? "left"
                        : "right";
                if (hand != app.cfg.hand) {
                    app.cfg.hand = hand;
                    role = hand == "right"
                               ? vr::TrackedControllerRole_RightHand
                               : vr::TrackedControllerRole_LeftHand;
                    pointerRole =
                        hand == "right"
                            ? vr::TrackedControllerRole_LeftHand
                            : vr::TrackedControllerRole_RightHand;
                    device = vr::k_unTrackedDeviceIndexInvalid;
                    pointerDevice =
                        vr::k_unTrackedDeviceIndexInvalid;
                    lastDeviceCheck =
                        std::chrono::steady_clock::now() -
                                            std::chrono::seconds(2);
                    placementDirty = true;
                    logPrintf(
                        "[muse-voice] wrist panel hand: %s\n",
                        hand.c_str());
                    saveSettings();
                }
                break;
            }
            case DashboardButton::PanelSizeDown:
            case DashboardButton::PanelSizeUp: {
                float delta =
                    btn ==
                            DashboardButton::PanelSizeUp
                        ? kPanelWidthStep
                        : -kPanelWidthStep;
                app.cfg.panelWidthMeters = clampPanelWidth(
                    app.cfg.panelWidthMeters + delta);
                vr::VROverlay()->SetOverlayWidthInMeters(
                    overlay, app.cfg.panelWidthMeters);
                if (chatOverlay != vr::k_ulOverlayHandleInvalid)
                    vr::VROverlay()->SetOverlayWidthInMeters(
                        chatOverlay, chatWidthMeters());
                placementDirty = true;  // popup gap scales too
                logPrintf("[muse-voice] panel width: %.2f m\n",
                            (double)app.cfg.panelWidthMeters);
                saveSettings();
                break;
            }
            case DashboardButton::ResetPlacement:
                resetPlacement();
                break;
            case DashboardButton::ToggleWristPanel:
                app.wristVisible = !app.wristVisible;
                if (app.wristVisible)
                    vr::VROverlay()->ShowOverlay(overlay);
                else
                    vr::VROverlay()->HideOverlay(overlay);
                logPrintf("[muse-voice] wrist panel %s\n",
                            app.wristVisible ? "shown"
                                             : "hidden");
                saveSettings();
                break;
            case DashboardButton::ToggleAutoLaunch:
                if (vr::VRApplications()) {
                    auto e = vr::VRApplications()
                                 ->SetApplicationAutoLaunch(
                                     steamVrAppKey(),
                                     !app.autoLaunch);
                    app.autoLaunch =
                        vr::VRApplications()
                            ->GetApplicationAutoLaunch(
                                steamVrAppKey());
                    logPrintf(
                        "[muse-voice] auto-launch with SteamVR: "
                        "%s (err=%d)\n",
                        app.autoLaunch ? "ON" : "OFF",
                        (int)e);
                }
                break;
            case DashboardButton::InputLegacy:
            case DashboardButton::InputActionSet: {
                std::string mode =
                    btn ==
                            DashboardButton::InputLegacy
                        ? "legacy"
                        : "actionset";
                if (mode != app.cfg.inputMode) {
                    app.cfg.inputMode = mode;
                    saveSettings();
                    logPrintf(
                        "[muse-voice] button input mode set "
                        "to %s (restart the app to "
                        "apply)\n",
                        mode.c_str());
                }
                break;
            }
            case DashboardButton::ToggleGlobalInput: {
                // Explicit user opt-in only: write
                // SteamVR's globalActionSetPriority
                // developer setting, then read it back
                // so the UI shows what SteamVR stored.
                if (vr::VRSettings()) {
                    bool target = !app.diag.globalInputOn;
                    vr::EVRSettingsError serr =
                        vr::VRSettingsError_None;
                    vr::VRSettings()->SetBool(
                        vr::k_pch_SteamVR_Section,
                        vr::k_pch_SteamVR_AllowGlobalActionSetPriority,
                        target, &serr);
                    logPrintf(
                        "[muse-voice] global overlay input "
                        "set to %s via dashboard "
                        "(err=%d)\n",
                        target ? "ON" : "OFF",
                        (int)serr);
                    app.diag.globalInputJustChanged =
                        (serr == vr::VRSettingsError_None);
                    refreshGlobalInput(true);
                    if (target &&
                        app.diag.globalInputOn)
                        logPrintf(
                            "[muse-voice] if buttons are "
                            "still inactive with the "
                            "laser off the panel, "
                            "restart this app (SteamVR "
                            "may apply the setting at "
                            "input-session start).\n");
                }
                break;
            }
            case DashboardButton::ToggleDesktopWindow:
    #ifdef _WIN32
                if (desktopWindow) {
                    if (desktopWindow->visible())
                        desktopWindow->hide();
                    else
                        desktopWindow->show();
                    app.cfg.desktopSettingsWindow =
                        desktopWindow->visible();
                    saveSettings();
                }
    #endif
                break;
            case DashboardButton::UpdateAction: {
                // a15: CHECK -> DOWNLOAD -> APPLY + RESTART,
                // following the updater state. pressButton returns
                // true only after the staged release has been
                // copied over the install directory.
                std::string error;
                if (app.updater.pressButton(error)) {
                    std::string relaunchError;
                    if (relaunchExecutable(app.exePath, relaunchError))
                        logPrintf("[muse-voice][update] new version "
                                    "launched; exiting this one\n");
                    else
                        logPrintf("[muse-voice][update] applied, but "
                                    "relaunch failed: %s (restart "
                                    "the app manually)\n",
                                    relaunchError.c_str());
                    app.restartForUpdate = true;
                }
                break;
            }
            case DashboardButton::LanguageEnglish:
            case DashboardButton::LanguageJapanese: {
                Language lang =
                    btn == DashboardButton::LanguageJapanese
                        ? Language::Japanese
                        : Language::English;
                if (lang != app.cfg.language) {
                    app.cfg.language = lang;
                    app.dirty = true;
                    logPrintf("[muse-voice] UI language: %s\n",
                                languageCode(lang));
                    saveSettings();
                }
                break;
            }
            case DashboardButton::TalkHold:
            case DashboardButton::TalkToggle: {
                TalkMode mode =
                    btn == DashboardButton::TalkToggle
                        ? TalkMode::Toggle
                        : TalkMode::Hold;
                if (mode != app.cfg.talkMode) {
                    app.setTalkMode(mode);
                    saveSettings();
                }
                break;
            }
            case DashboardButton::ToggleChatLog:
                app.cfg.chatLogEnabled = !app.cfg.chatLogEnabled;
                logPrintf("[muse-voice] chat log popup: %s\n",
                            app.cfg.chatLogEnabled ? "ON" : "OFF");
                saveSettings();
                break;
            case DashboardButton::ToggleChatKeepExpanded:
                app.cfg.chatLogKeepExpanded =
                    !app.cfg.chatLogKeepExpanded;
                logPrintf("[muse-voice] chat log keep-expanded: "
                            "%s\n",
                            app.cfg.chatLogKeepExpanded ? "ON"
                                                        : "OFF");
                saveSettings();
                break;
            case DashboardButton::ChatLogSecondsDown:
            case DashboardButton::ChatLogSecondsUp: {
                int dir =
                    btn == DashboardButton::ChatLogSecondsUp ? 1 : -1;
                app.cfg.chatLogSeconds = chatLogSecondsStep(
                    app.cfg.chatLogSeconds, dir);
                logPrintf("[muse-voice] chat log seconds: %d\n",
                            app.cfg.chatLogSeconds);
                saveSettings();
                break;
            }
            case DashboardButton::ChatFontSmall:
            case DashboardButton::ChatFontMedium:
            case DashboardButton::ChatFontLarge: {
                ChatLogFontSize size =
                    btn == DashboardButton::ChatFontLarge
                        ? ChatLogFontSize::Large
                        : btn == DashboardButton::ChatFontMedium
                              ? ChatLogFontSize::Medium
                              : ChatLogFontSize::Small;
                if (size != app.cfg.chatLogFontSize) {
                    app.cfg.chatLogFontSize = size;
                    chatForceRedraw = true;
                    logPrintf("[muse-voice] chat log font size: "
                                "%s\n",
                                chatLogFontSizeCode(size));
                    saveSettings();
                }
                break;
            }
            case DashboardButton::ChatPopupSmall:
            case DashboardButton::ChatPopupMedium:
            case DashboardButton::ChatPopupLarge: {
                ChatLogPopupSize size =
                    btn == DashboardButton::ChatPopupLarge
                        ? ChatLogPopupSize::Large
                        : btn == DashboardButton::ChatPopupMedium
                              ? ChatLogPopupSize::Medium
                              : ChatLogPopupSize::Small;
                if (size != app.cfg.chatLogPopupSize) {
                    app.cfg.chatLogPopupSize = size;
                    if (chatOverlay !=
                        vr::k_ulOverlayHandleInvalid)
                        vr::VROverlay()->SetOverlayWidthInMeters(
                            chatOverlay, chatWidthMeters());
                    placementDirty = true;  // offset scales too
                    chatForceRedraw = true;
                    logPrintf("[muse-voice] chat log popup size: "
                                "%s\n",
                                chatLogPopupSizeCode(size));
                    saveSettings();
                }
                break;
            }
            case DashboardButton::OpenBindingUi: {
                // a40: jump straight to this app's page in
                // SteamVR's controller-binding UI. From the
                // desktop settings window show it on the desktop;
                // from the dashboard show it in VR.
                if (vr::VRInput()) {
                    bool onDesktop = !app.diag.dashboardVisible;
                    auto e = vr::VRInput()->OpenBindingUI(
                        steamVrAppKey(), actionSet,
                        vr::k_ulInvalidInputValueHandle, onDesktop);
                    logPrintf("[muse-voice] OpenBindingUI(%s, "
                                "desktop=%d) -> %d\n",
                                steamVrAppKey(), onDesktop ? 1 : 0,
                                (int)e);
                }
                break;
            }
            case DashboardButton::ToggleOwnLaser:
                app.cfg.ownLaser = !app.cfg.ownLaser;
                pointerGate.reset();
                logPrintf("[muse-voice] own laser pointer: %s\n",
                            app.cfg.ownLaser
                                ? "ON"
                                : "OFF (SteamVR laser)");
                saveSettings();
                break;
            // a41: laser ray angle adjustment (bottom row).
            case DashboardButton::LaserPitchDown:
            case DashboardButton::LaserPitchUp:
            case DashboardButton::LaserYawDown:
            case DashboardButton::LaserYawUp:
            case DashboardButton::LaserAngleReset: {
                if (btn == DashboardButton::LaserAngleReset) {
                    app.cfg.laserPitchDegrees =
                        kLaserPitchDefaultDegrees;
                    app.cfg.laserYawDegrees =
                        kLaserYawDefaultDegrees;
                } else if (btn == DashboardButton::LaserPitchDown ||
                           btn == DashboardButton::LaserPitchUp) {
                    float d = btn == DashboardButton::LaserPitchUp
                                  ? kLaserAngleStepDegrees
                                  : -kLaserAngleStepDegrees;
                    app.cfg.laserPitchDegrees = clampLaserPitch(
                        app.cfg.laserPitchDegrees + d);
                } else {
                    float d = btn == DashboardButton::LaserYawUp
                                  ? kLaserAngleStepDegrees
                                  : -kLaserAngleStepDegrees;
                    app.cfg.laserYawDegrees =
                        clampLaserYaw(app.cfg.laserYawDegrees + d);
                }
                logPrintf("[muse-voice] laser angle: pitch=%+.0f "
                            "yaw=%+.0f (degrees)\n",
                            (double)app.cfg.laserPitchDegrees,
                            (double)app.cfg.laserYawDegrees);
                saveSettings();
                break;
            }
            // a42: tab bar + tab-specific actions. Tab state
            // is shared, so switching here switches both the
            // dashboard and the desktop settings window.
            case DashboardButton::TabCall:
            case DashboardButton::TabDisplay:
            case DashboardButton::TabInput:
            case DashboardButton::TabBrowser:
            case DashboardButton::TabOther: {
                SettingsTab tab =
                    btn == DashboardButton::TabDisplay
                        ? SettingsTab::Display
                        : btn == DashboardButton::TabInput
                              ? SettingsTab::Input
                              : btn == DashboardButton::TabBrowser
                                    ? SettingsTab::Browser
                                    : btn == DashboardButton::TabOther
                                          ? SettingsTab::Other
                                          : SettingsTab::Call;
                if (tab != app.settingsTab) {
                    app.settingsTab = tab;
                    app.dashHover.clear();
                    logPrintf("[muse-voice] settings tab: %d\n",
                                (int)tab);
                }
                break;
            }
            case DashboardButton::OpenBrowserTab:
                app.settingsTab = SettingsTab::Browser;
                app.dashHover.clear();
                break;
            case DashboardButton::BrowserReload:
                if (auto* embedded = dynamic_cast<EmbeddedAdapter*>(
                        app.adapter.get())) {
                    embedded->reloadBrowser();
                } else if (app.adapter) {
                    // External browser: no in-page reload from
                    // here; show/recover its window instead.
                    logPrintf("[muse-voice] browser reload: "
                                "external browser, showing its "
                                "window instead\n");
                    app.adapter->relaunchBrowser();
                }
                break;
            case DashboardButton::BrowserSeparateWindow:
                app.browserSeparateWindow =
                    !app.browserSeparateWindow;
                logPrintf("[muse-voice] embedded browser: %s\n",
                            app.browserSeparateWindow
                                ? "separate window"
                                : "Browser tab");
                if (app.cfg.adapter == "embedded") {
                    if (app.browserSeparateWindow) {
                        if (app.adapter)
                            app.adapter->relaunchBrowser();
                    } else {
                        app.settingsTab = SettingsTab::Browser;
                        app.dashHover.clear();
#ifdef _WIN32
                        if (desktopWindow) desktopWindow->show();
#endif
                    }
                }
                break;
            case DashboardButton::OpenDesktopSettings:
                app.settingsTab = SettingsTab::Browser;
                app.dashHover.clear();
#ifdef _WIN32
                if (desktopWindow) {
                    desktopWindow->show();
                    app.cfg.desktopSettingsWindow = true;
                    saveSettings();
                }
#endif
                break;
            case DashboardButton::OpenConfigFolder:
#ifdef _WIN32
                if (!app.configPath.empty()) {
                    std::wstring params =
                        L"/select,\"" +
                        widenUtf8Settings(app.configPath) + L"\"";
                    HINSTANCE r = ShellExecuteW(
                        nullptr, L"open", L"explorer.exe",
                        params.c_str(), nullptr, SW_SHOWNORMAL);
                    logPrintf("[muse-voice] open config folder: "
                                "%s (result=%lld)\n",
                                app.configPath.c_str(),
                                (long long)(intptr_t)r);
                }
#else
                logPrintf("[muse-voice] config file: %s\n",
                            app.configPath.c_str());
#endif
                break;
            case DashboardButton::None:
                break;
        }
        app.dashDirty = true;
    };
#ifdef _WIN32
    // Desktop settings window (a8, Windows PC only; omitted in a
    // future Steam Frame standalone build).
    desktopWindow = std::make_unique<DesktopSettingsWindow>(
        [&]() {
            DashboardView v = app.dashboardView();
            v.desktopWindowVisible =
                desktopWindow && desktopWindow->visible();
            return v;
        },
        [&](DashboardButton btn) { handleDashboardButton(btn); },
        MUSE_VOICE_VERSION_LABEL);
    if (desktopWindow->create()) {
        if (app.cfg.desktopSettingsWindow) {
            desktopWindow->show();
        } else if (app.cfg.adapter == "embedded" &&
                   app.cfg.embedded.showWindow &&
                   !app.browserSeparateWindow) {
            // a42: first sign-in used to pop the separate
            // embedded window; now it surfaces in the desktop
            // settings window's Browser tab instead.
            app.settingsTab = SettingsTab::Browser;
            desktopWindow->show();
            logPrintf("[muse-voice] embedded browser: showing "
                        "Browser tab for sign-in\n");
        }
    }
#endif
    // a42: keep the embedded page hosted in the desktop
    // settings window's Browser tab (or in its separate
    // window). Called every frame; the adapter dedupes
    // identical requests, so this also follows window
    // resizes, tab switches and adapter switches. When the
    // tab is not showing the page is parked offscreen at the
    // same size -- call/audio keep running (see
    // EmbeddedAdapter::setHostWindow).
    auto syncEmbeddedHost = [&]() {
#ifdef _WIN32
        auto* embedded =
            dynamic_cast<EmbeddedAdapter*>(app.adapter.get());
        if (!embedded) return;
        if (app.browserSeparateWindow || !desktopWindow ||
            !desktopWindow->handle()) {
            embedded->setHostWindow(0, 0, 0, 0, 0,
                                    app.browserSeparateWindow);
            return;
        }
        int x = 0, y = 0, w = 0, h = 0;
        desktopWindow->panelRectToClient(
            DashboardPanel::browserRect(), x, y, w, h);
        bool visible = desktopWindow->visible() &&
                       app.settingsTab == SettingsTab::Browser &&
                       w > 0 && h > 0;  // minimized: park it
        embedded->setHostWindow(desktopWindow->handle(), x, y, w,
                                h, visible);
#endif
    };
    syncEmbeddedHost();

    logPrintf("[muse-voice] panel on %s controller. Ctrl+C to quit.\n",
                app.cfg.hand.c_str());
    logPrintf("[muse-voice] drag: point at the grip bar, hold trigger/grip, "
                "move, release.\n");
    while (true) {
        if (app.restartForUpdate) {
            vr::VR_Shutdown();
            return 0;
        }
        // a15: refresh the dashboard when the updater line changes
        // (check/download progress happens on its worker thread).
        {
            std::string line = app.updater.statusLine();
            if (line != app.lastUpdateLine) {
                app.lastUpdateLine = line;
                app.dashDirty = true;
            }
        }
        auto now = std::chrono::steady_clock::now();
        float dt = std::chrono::duration<float>(now - lastFrame).count();
        lastFrame = now;
        if (dt > 0.1f) dt = 0.1f;

        // Track controller indices (wrist hand + pointer hand).
        if (now - lastDeviceCheck > std::chrono::seconds(1)) {
            lastDeviceCheck = now;
            auto idx =
                vr::VRSystem()->GetTrackedDeviceIndexForControllerRole(role);
            if (idx != device) {
                device = idx;
                placementDirty = true;
                logPrintf("[muse-voice] wrist controller: %u\n", device);
            }
            pointerDevice =
                vr::VRSystem()->GetTrackedDeviceIndexForControllerRole(
                    pointerRole);
            // Keep diagnostics live: the global-input setting may be
            // flipped in SteamVR settings while we run, and the
            // last-event age should tick while the dashboard is open.
            refreshGlobalInput(false);
            {
                InputDiagnostics before = app.diag;
                auto li = vr::VRSystem()
                              ->GetTrackedDeviceIndexForControllerRole(
                                  vr::TrackedControllerRole_LeftHand);
                auto ri = vr::VRSystem()
                              ->GetTrackedDeviceIndexForControllerRole(
                                  vr::TrackedControllerRole_RightHand);
                app.diag.leftDevice =
                    li == vr::k_unTrackedDeviceIndexInvalid ? -1 : (int)li;
                app.diag.rightDevice =
                    ri == vr::k_unTrackedDeviceIndexInvalid ? -1 : (int)ri;
                app.diag.inputAvailable =
                    vr::VRSystem()->IsInputAvailable();
                app.diag.scenePid =
                    vr::VRApplications()
                        ? (int)vr::VRApplications()
                              ->GetCurrentSceneProcessId()
                        : 0;
                if (app.diag != before) app.dashDirty = true;
            }
            if (haveInputEvent && app.diag.dashboardVisible) {
                int age = (int)std::chrono::duration_cast<
                              std::chrono::seconds>(
                              now - lastInputEventAt)
                              .count();
                if (age != app.diag.lastEventAgeSec) {
                    app.diag.lastEventAgeSec = age;
                    app.dashDirty = true;
                }
            }
        }

        // Apply the wrist offset when it changes (grabbing applies
        // an absolute transform every frame further below). Without
        // a controller, fall back to a fixed debug spot.
        if (placementDirty && !app.placement.grabbing()) {
            placementDirty = false;
            if (device != vr::k_unTrackedDeviceIndexInvalid) {
                auto m = toVr(app.placement.offset());
                vr::VROverlay()->SetOverlayTransformTrackedDeviceRelative(
                    overlay, device, &m);
                if (chatOverlay != vr::k_ulOverlayHandleInvalid) {
                    auto cm = toVr(app.placement.offset() *
                                   chatLocalOffset());
                    vr::VROverlay()
                        ->SetOverlayTransformTrackedDeviceRelative(
                            chatOverlay, device, &cm);
                }
            } else {
                vr::HmdMatrix34_t m{};
                m.m[0][0] = 1; m.m[1][1] = 1; m.m[2][2] = 1;
                m.m[1][3] = 1.35f; m.m[2][3] = -0.8f;
                vr::VROverlay()->SetOverlayTransformAbsolute(
                    overlay, vr::TrackingUniverseStanding, &m);
                if (chatOverlay != vr::k_ulOverlayHandleInvalid) {
                    Transform fallback;
                    fallback.position = {0.0f, 1.35f, -0.8f};
                    auto cm = toVr(fallback * chatLocalOffset());
                    vr::VROverlay()->SetOverlayTransformAbsolute(
                        chatOverlay, vr::TrackingUniverseStanding,
                        &cm);
                }
                logPrintf("[muse-voice] no controller; panel at fixed "
                            "fallback position\n");
            }
        }

        // a40: own laser pointer (default). The ray, beam, cursor,
        // hover and click are all computed here; SteamVR
        // laser-mouse mode is never requested for the wrist panel
        // or chat strip, so the conversation action set stays
        // ACTIVE while aiming. (a39 log: every "laser interactive:
        // ON" was followed by push_to_talk/toggle/mute going
        // inactive -- that, not the mute detection, is why
        // controller unmute stopped working while direct panel
        // clicks still worked. It also explains the laser only
        // appearing after a grip press: SteamVR decides when its
        // laser shows; the own beam shows whenever the ray is
        // near the panel.)
        // With own_laser=false the pre-a40 SteamVR laser path
        // below runs unchanged (a6 gating + a31 latch).
        {
            Transform pointerPose;
            bool havePointer = devicePose(pointerDevice, pointerPose);
            // a41: aim with the laser ray, not the raw
            // controller -Z. SteamVR's own laser is pitched
            // down from the controller axis (default -40
            // degrees here), so this also matches where
            // SteamVR reports its laser in legacy mode.
            Transform laserPose = laserPointerPose(
                pointerPose, app.cfg.laserPitchDegrees,
                app.cfg.laserYawDegrees);
            float pw = app.cfg.panelWidthMeters;
            float ph = pw * (float)Panel::kHeight / (float)Panel::kWidth;
            Transform panelT = currentPanelTransform();
            bool own = app.cfg.ownLaser;
            ownAimingPanel = false;
            ownAimingChat = false;
            ownNearPanel = false;
            bool aiming = false;
            if (havePointer && app.wristVisible &&
                !app.diag.dashboardVisible) {
                aiming = rayIntersectsPanel(
                    laserPose, panelT, pw, ph,
                    laserInteractive ? 1.7f : 1.35f);
                if (own) {
                    ownAimingPanel = rayHitPanel(
                        laserPose, panelT, pw, ph, 1.0f, ownPanelHit);
                    ownNearPanel = rayIntersectsPanel(
                        laserPose, panelT, pw, ph, 2.1f);
                }
            }
            if (aiming != app.diag.aimingAtPanel) {
                app.diag.aimingAtPanel = aiming;
                app.dashDirty = true;
            }
            double nowSecLaser =
                std::chrono::duration<double>(now - appStart).count();
            if (!app.wristVisible) {
                panelMouseInside = false;
                laserLatch.reset();
            }
            bool latched = laserLatch.update(
                nowSecLaser, aiming,
                panelMouseInside && app.wristVisible);
            bool wantInteractive =
                !own && app.wristVisible &&
                (latched || app.placement.grabbing() ||
                 app.diag.dashboardVisible);
            if (wantInteractive != laserInteractive) {
                laserInteractive = wantInteractive;
                vr::VROverlay()->SetOverlayFlag(
                    overlay,
                    vr::VROverlayFlags_MakeOverlaysInteractiveIfVisible,
                    laserInteractive);
                vr::VROverlay()->SetOverlayInputMethod(
                    overlay, laserInteractive
                                 ? vr::VROverlayInputMethod_Mouse
                                 : vr::VROverlayInputMethod_None);
                app.diag.laserInteractive = laserInteractive;
                app.dashDirty = true;
                if (!laserInteractive && !own && app.hover.clear())
                    app.dirty = true;
                logPrintf("[muse-voice] laser interactive: %s "
                            "(aiming=%d mouseInside=%d grabbing=%d "
                            "dashboard=%d)\n",
                            laserInteractive ? "ON" : "OFF",
                            aiming ? 1 : 0,
                            panelMouseInside ? 1 : 0,
                            app.placement.grabbing() ? 1 : 0,
                            app.diag.dashboardVisible ? 1 : 0);
            }
            // Chat strip aiming (a26): only an actual bubble
            // counts; the transparent area above must not capture
            // the pointer. Wrist panel wins when both are hit.
            bool aimingChat = false;
            int chatHitX = 0, chatHitY = 0;
            Transform chatContentT;
            float chatContentH = 0;
            bool haveChatContent = false;
            if (havePointer && chatShown && app.wristVisible &&
                !app.placement.grabbing() &&
                !app.diag.dashboardVisible &&
                chatOverlay != vr::k_ulOverlayHandleInvalid) {
                auto layout = chatPopupLayout(app.chatView(nowSecLaser));
                if (!layout.empty()) {
                    // a45: texture dims follow the popup size.
                    int texW = chatPopupTextureWidth(
                        app.cfg.chatLogPopupSize);
                    int texH = chatPopupTextureHeight(
                        app.cfg.chatLogPopupSize);
                    int top = texH;
                    for (const auto& b : layout)
                        top = std::min(top, b.y);
                    int bottomPx = texH - 8;
                    float cw = chatWidthMeters();  // a44
                    chatContentH =
                        cw * (float)(bottomPx - top) / (float)texW;
                    float centreDy =
                        cw * ((float)texH / 2.0f -
                              (float)(top + bottomPx) / 2.0f) /
                        (float)texW;
                    Transform chatT = panelT * chatLocalOffset();
                    chatContentT = chatT;
                    chatContentT.position = chatT.position +
                        chatT.rotation.rotate({0.0f, centreDy, 0.0f});
                    haveChatContent = true;
                    aimingChat = rayIntersectsPanel(
                        laserPose, chatContentT, cw, chatContentH,
                        chatLaserInteractive ? 1.7f : 1.35f);
                    if (own && !ownAimingPanel) {
                        ownAimingChat = rayHitPanel(
                            laserPose, chatContentT, cw,
                            chatContentH, 1.0f, ownChatHit);
                        if (ownAimingChat) {
                            chatHitX =
                                (int)(ownChatHit.u * texW);
                            chatHitY = top + (int)(ownChatHit.v *
                                                   (bottomPx - top));
                            ownChatHitX = chatHitX;
                            ownChatHitY = chatHitY;
                        }
                        if (!ownNearPanel)
                            ownNearPanel = rayIntersectsPanel(
                                laserPose, chatContentT, cw,
                                chatContentH, 2.1f);
                    }
                }
            }
            aimingAtChat = aimingChat;
            if (!chatShown) {
                chatMouseInside = false;
                chatLaserLatch.reset();
            }
            bool chatLatched =
                !own && !aiming && !panelMouseInside &&
                chatLaserLatch.update(nowSecLaser, aimingChat,
                                      chatMouseInside && chatShown);
            if (aiming || panelMouseInside) chatLaserLatch.reset();
            if (chatLatched != chatLaserInteractive) {
                chatLaserInteractive = chatLatched;
                if (chatOverlay != vr::k_ulOverlayHandleInvalid) {
                    vr::VROverlay()->SetOverlayFlag(
                        chatOverlay,
                        vr::VROverlayFlags_MakeOverlaysInteractiveIfVisible,
                        chatLaserInteractive);
                    vr::VROverlay()->SetOverlayInputMethod(
                        chatOverlay,
                        chatLaserInteractive
                            ? vr::VROverlayInputMethod_Mouse
                            : vr::VROverlayInputMethod_None);
                }
                if (!chatLaserInteractive && !own &&
                    app.chatHoverEntry != -1) {
                    app.chatHoverEntry = -1;
                    chatForceRedraw = true;
                }
                logPrintf("[muse-voice] chat laser interactive: "
                            "%s (aimingChat=%d mouseInside=%d "
                            "panelAiming=%d)\n",
                            chatLaserInteractive ? "ON" : "OFF",
                            aimingAtChat ? 1 : 0,
                            chatMouseInside ? 1 : 0,
                            aiming ? 1 : 0);
            }
            if (own) {
                // Hover from the own ray (panel first, then chat).
                if (ownAimingPanel) {
                    int x = (int)(ownPanelHit.u * Panel::kWidth);
                    int y = (int)(ownPanelHit.v * Panel::kHeight);
                    if (app.hover.update(x, y)) app.dirty = true;
                } else if (!app.placement.grabbing() &&
                           app.hover.clear()) {
                    app.dirty = true;
                }
                int chatHover = -1;
                if (ownAimingChat)
                    chatHover = ChatPopupPanel::hitTestArrow(
                        app.chatView(nowSecLaser), chatHitX, chatHitY);
                if (chatHover != app.chatHoverEntry) {
                    app.chatHoverEntry = chatHover;
                    chatForceRedraw = true;
                }
                // Beam + cursor. Beam length ends at the hit point
                // (panel/chat) or 0.6 m when only near. Shown only
                // while near the panel, not while grabbing (the
                // panel is in the hand then) or in the dashboard
                // (SteamVR's own laser rules there).
                bool showBeam = havePointer && app.wristVisible &&
                                ownNearPanel &&
                                !app.placement.grabbing() &&
                                !app.diag.dashboardVisible &&
                                laserOverlay !=
                                    vr::k_ulOverlayHandleInvalid;
                if (showBeam) {
                    float len = ownAimingPanel
                                    ? ownPanelHit.distance
                                    : ownAimingChat
                                          ? ownChatHit.distance
                                          : 0.6f;
                    len = std::clamp(len, 0.08f, 2.0f);
                    // Width from aspect (4x1024): height = len.
                    vr::VROverlay()->SetOverlayWidthInMeters(
                        laserOverlay, len / 256.0f);
                    // Beam quad in controller space, tilted by
                    // the laser angle (a41) so the drawn beam
                    // and the hit ray always agree.
                    Quat laserQ = laserLocalRotation(
                        app.cfg.laserPitchDegrees,
                        app.cfg.laserYawDegrees);
                    Transform beam;
                    beam.position =
                        laserQ.rotate({0.0f, 0.0f, -len * 0.5f});
                    // -90 deg about X: texture top points away
                    // along -Z, plane normal up.
                    float h = -3.14159265f / 4.0f;
                    beam.rotation =
                        (laserQ * Quat{std::sin(h), 0, 0, std::cos(h)})
                            .normalized();
                    auto m = toVr(beam);
                    vr::VROverlay()
                        ->SetOverlayTransformTrackedDeviceRelative(
                            laserOverlay, pointerDevice, &m);
                    if (!laserShown) {
                        vr::VROverlay()->ShowOverlay(laserOverlay);
                        laserShown = true;
                    }
                } else if (laserShown) {
                    vr::VROverlay()->HideOverlay(laserOverlay);
                    laserShown = false;
                }
                bool showCursor =
                    showBeam && (ownAimingPanel || ownAimingChat) &&
                    cursorOverlay != vr::k_ulOverlayHandleInvalid;
                if (showCursor) {
                    Transform cur = ownAimingPanel ? panelT
                                                   : chatContentT;
                    Vec3 local = ownAimingPanel ? ownPanelHit.local
                                                : ownChatHit.local;
                    // Sit a hair in front of the surface.
                    local.z += 0.002f;
                    cur.position = cur.apply(local);
                    auto m = toVr(cur);
                    vr::VROverlay()->SetOverlayTransformAbsolute(
                        cursorOverlay, vr::TrackingUniverseStanding,
                        &m);
                    if (!cursorShown) {
                        vr::VROverlay()->ShowOverlay(cursorOverlay);
                        cursorShown = true;
                    }
                } else if (cursorShown) {
                    vr::VROverlay()->HideOverlay(cursorOverlay);
                    cursorShown = false;
                }
                (void)haveChatContent;
                (void)chatContentH;
            } else {
                if (laserShown) {
                    vr::VROverlay()->HideOverlay(laserOverlay);
                    laserShown = false;
                }
                if (cursorShown) {
                    vr::VROverlay()->HideOverlay(cursorOverlay);
                    cursorShown = false;
                }
            }
        }

        // System button events (diagnostics): VREvent_ButtonPress /
        // Unpress via IVRSystem::PollNextEvent. Whether these arrive
        // with the laser off the panel is a direct focus probe.
        {
            vr::VREvent_t sev{};
            while (vr::VRSystem()->PollNextEvent(&sev, sizeof(sev))) {
                if (sev.eventType == vr::VREvent_Quit) {
                    vr::VROverlay()->DestroyOverlay(overlay);
                    vr::VR_Shutdown();
                    return 0;
                }
                if (sev.eventType == vr::VREvent_ButtonPress ||
                    sev.eventType == vr::VREvent_ButtonUnpress) {
                    const char* name =
                        legacyButtonName((int)sev.data.controller.button);
                    logPrintf(
                        "[muse-voice] system event: device=%u button=%s %s "
                        "(laser %s)\n",
                        sev.trackedDeviceIndex,
                        name ? name : "?", 
                        sev.eventType == vr::VREvent_ButtonPress
                            ? "pressed"
                            : "released",
                        laserInteractive ? "interactive" : "off panel");
                }
            }
        }

        // Legacy button polling (optional mode): read raw state of
        // both controllers without consuming it. Works with the
        // laser anywhere and with global overlay input OFF, and the
        // game still sees every button.
        if (legacyMode) {
            auto readLegacy = [&](vr::TrackedDeviceIndex_t idx) {
                LegacyControllerState st;
                if (idx == vr::k_unTrackedDeviceIndexInvalid) return st;
                vr::VRControllerState_t raw{};
                st.ok = vr::VRSystem()->GetControllerState(
                    idx, &raw, sizeof(raw));
                if (!st.ok) return st;
                st.connected = true;
                st.packetNum = raw.unPacketNum;
                st.pressed = raw.ulButtonPressed;
                st.touched = raw.ulButtonTouched;
                for (int i = 0; i < 5; ++i) {
                    st.axisX[i] = raw.rAxis[i].x;
                    st.axisY[i] = raw.rAxis[i].y;
                }
                return st;
            };
            // Left/right for the raw diagnostics display.
            auto leftIdx = vr::VRSystem()
                               ->GetTrackedDeviceIndexForControllerRole(
                                   vr::TrackedControllerRole_LeftHand);
            auto rightIdx = vr::VRSystem()
                                ->GetTrackedDeviceIndexForControllerRole(
                                    vr::TrackedControllerRole_RightHand);
            LegacyControllerState wrist = readLegacy(device);
            LegacyControllerState pointer = readLegacy(pointerDevice);
            LegacyActions la = mapLegacyActions(wrist, pointer);
            InputDiagnostics diagBefore = app.diag;
            app.diag.talkActive = wrist.connected;
            app.diag.toggleActive = wrist.connected;
            app.diag.muteActive = wrist.connected;
            app.diag.talkPressed = la.talk;
            app.diag.togglePressed = la.toggle;
            app.diag.mutePressed = la.mute;
            app.diag.rawPressed = describeLegacyPressed(
                readLegacy(leftIdx), readLegacy(rightIdx));
            auto noteEvent = [&](const char* name, bool pressed) {
                logPrintf("[muse-voice] legacy %s: %s (raw %s)\n", name,
                            pressed ? "pressed" : "released",
                            app.diag.rawPressed.c_str());
                app.diag.lastEvent = std::string(name) +
                                     (pressed ? " PRESSED" : " RELEASED");
                lastInputEventAt = std::chrono::steady_clock::now();
                haveInputEvent = true;
                app.diag.lastEventAgeSec = 0;
            };
            if (la.talk && !prevTalk) {
                noteEvent("PUSH_TO_TALK", true);
                app.dispatch(UiEvent::TalkPressed);
            }
            if (!la.talk && prevTalk) {
                noteEvent("PUSH_TO_TALK", false);
                app.dispatch(UiEvent::TalkReleased);
            }
            prevTalk = la.talk;
            if (la.toggle && !prevLegacyToggle) {
                noteEvent("TOGGLE_CONVERSATION", true);
                app.dispatch(UiEvent::ToggleConversation);
            }
            prevLegacyToggle = la.toggle;
            if (la.mute && !prevLegacyMute) {
                noteEvent("TOGGLE_MUTE", true);
                app.dispatch(UiEvent::ToggleMute);
            }
            prevLegacyMute = la.mute;
            if (la.reset && !prevLegacyReset) resetPlacement();
            prevLegacyReset = la.reset;
            if (app.cfg.ownLaser) {
                // a40: trigger/grip is the own-laser click.
                pointerDown = la.grab;
                auto edges = pointerGate.update(
                    ownAimingPanel || ownAimingChat, pointerDown);
                double nowSec = std::chrono::duration<double>(
                                    now - appStart)
                                    .count();
                if (edges.pressed && ownAimingPanel)
                    panelPointerDown(
                        (int)(ownPanelHit.u * Panel::kWidth),
                        (int)(ownPanelHit.v * Panel::kHeight),
                        pointerDevice);
                else if (edges.pressed && ownAimingChat)
                    chatPointerDown(ownChatHitX, ownChatHitY, nowSec);
                if (edges.released) panelPointerUp();
            } else {
                if (la.grab && !prevLegacyGrab &&
                    app.hover.button() == PanelButton::GrabBar)
                    beginGrab(pointerDevice, GrabSource::Action);
                if (!la.grab && prevLegacyGrab)
                    endGrab(GrabSource::Action);
            }
            prevLegacyGrab = la.grab;
            if (app.placement.grabbing() &&
                std::fabs(la.grabDistanceAxis) > 0.15f)
                app.placement.adjustDistance(la.grabDistanceAxis * dt *
                                             0.6f);
            if (app.diag != diagBefore) app.dashDirty = true;
        }

        // SteamVR Input actions. Conversation set at overlay-global
        // priority (works without laser focus); panel set at normal
        // priority (see action-set comment at startup).
        if (actionSet != vr::k_ulInvalidActionSetHandle) {
            vr::VRActiveActionSet_t active[2]{};
            active[0].ulActionSet = actionSet;
            // a7: priority 100 for the conversation set, following
            // Desktop+ (which activates its main set at 100, below
            // the overlay-global band, so no developer setting is
            // needed). At priority 0 this set stayed inactive
            // whenever the laser was off the panel (a1/a6 report),
            // while OVR Advanced Settings at priority 0 is a
            // dashboard-only overlay with no interactive wrist
            // panel. The global band (0x01000000+) is still NOT
            // used: that is the band that takes bound buttons away
            // from the scene app, and it needs the experimental
            // developer setting. Panel set stays at 0 so the right
            // trigger is never taken from the game.
            active[0].nPriority = 100;
            int setCount = 1;
            if (panelActionSet != vr::k_ulInvalidActionSetHandle) {
                active[1].ulActionSet = panelActionSet;
                // a40: panel set (pointer click/grip, grab,
                // distance) rises to 100 only while the own ray
                // aims at the panel/chat or while grabbing, so
                // the trigger is taken from the game only when
                // the user is actually pointing at this app.
                // The rest of the time it stays at 0.
                active[1].nPriority =
                    (app.cfg.ownLaser &&
                     (ownAimingPanel || ownAimingChat ||
                      app.placement.grabbing()))
                        ? 100
                        : 0;
                setCount = 2;
            }
            auto uerr = vr::VRInput()->UpdateActionState(
                active, sizeof(active[0]), setCount);
            static bool loggedUpdateError = false;
            if (uerr != vr::VRInputError_None && !loggedUpdateError) {
                loggedUpdateError = true;
                logPrintf("[muse-voice] WARNING: UpdateActionState -> %d\n",
                            (int)uerr);
            }
            // Returns bActive too, and logs active/inactive transitions
            // plus press/release edges for the conversation buttons so
            // it is visible in the console whether input arrives while
            // the laser is off the panel (a2 diagnosis).
            auto readDigital = [&](vr::VRActionHandle_t h, bool& state,
                                  bool& changed, bool* activeOut = nullptr,
                                  const char* logName = nullptr) {
                vr::InputDigitalActionData_t d{};
                auto e = vr::VRInput()->GetDigitalActionData(
                    h, &d, sizeof(d), vr::k_ulInvalidInputValueHandle);
                bool isActive =
                    (e == vr::VRInputError_None && d.bActive);
                state = (isActive && d.bState);
                changed = (isActive && d.bChanged);
                if (activeOut) *activeOut = isActive;
                if (logName) {
                    // Per-action last-seen state, keyed by handle via
                    // a tiny static table (3 conversation actions).
                    static vr::VRActionHandle_t seen[8]{};
                    static int lastActive[8];
                    static bool init = false;
                    if (!init) {
                        for (int i = 0; i < 8; ++i) lastActive[i] = -1;
                        init = true;
                    }
                    int slot = 0;
                    while (slot < 8 && seen[slot] &&
                           seen[slot] != h)
                        ++slot;
                    if (slot < 8) {
                        seen[slot] = h;
                        if (lastActive[slot] != (isActive ? 1 : 0)) {
                            lastActive[slot] = isActive ? 1 : 0;
                            logPrintf("[muse-voice] input %s: %s\n", logName,
                                        isActive ? "ACTIVE (buttons "
                                                   "reach the app)"
                                                 : "inactive");
                        }
                    }
                    if (changed) {
                        logPrintf("[muse-voice] input %s: %s\n", logName,
                                    state ? "pressed" : "released");
                        app.diag.lastEvent =
                            std::string(logName) +
                            (state ? " PRESSED" : " RELEASED");
                        lastInputEventAt =
                            std::chrono::steady_clock::now();
                        haveInputEvent = true;
                        app.diag.lastEventAgeSec = 0;
                    }
                }
            };
            bool talk = false, talkChanged = false, s = false, ch = false;
            bool act = false;
            InputDiagnostics diagBefore = app.diag;
            readDigital(actTalk, talk, talkChanged, &act, "push_to_talk");
            app.diag.talkActive = act;
            app.diag.talkPressed = talk;
            if (talk && !prevTalk) app.dispatch(UiEvent::TalkPressed);
            if (!talk && prevTalk) app.dispatch(UiEvent::TalkReleased);
            prevTalk = talk;
            readDigital(actToggle, s, ch, &act, "toggle_conversation");
            app.diag.toggleActive = act;
            app.diag.togglePressed = s;
            if (s && ch) app.dispatch(UiEvent::ToggleConversation);
            readDigital(actMute, s, ch, &act, "toggle_mute");
            app.diag.muteActive = act;
            app.diag.mutePressed = s;
            if (s && ch) app.dispatch(UiEvent::ToggleMute);
            if (app.diag != diagBefore) app.dashDirty = true;
            // a7 diagnostics: every 10 s, dump enough state that a
            // pasted console log identifies why buttons do or do
            // not arrive (binding origins, controller type, focus
            // state, priorities, global-input setting).
            {
                static auto lastDiagLog =
                    std::chrono::steady_clock::now() -
                    std::chrono::seconds(8);  // first dump ~2 s in
                if (now - lastDiagLog > std::chrono::seconds(10)) {
                    lastDiagLog = now;
                    auto dumpAction = [&](const char* name,
                                          vr::VRActionHandle_t h,
                                          bool activeFlag) {
                        vr::VRInputValueHandle_t origins[4]{};
                        auto oe = vr::VRInput()->GetActionOrigins(
                            actionSet, h, origins, 4);
                        int originCount = 0;
                        for (auto o : origins)
                            if (o != vr::k_ulInvalidInputValueHandle)
                                ++originCount;
                        vr::InputBindingInfo_t info[4]{};
                        uint32_t returned = 0;
                        auto be = vr::VRInput()->GetActionBindingInfo(
                            h, info, sizeof(info[0]), 4, &returned);
                        logPrintf(
                            "[muse-voice][diag] %s active=%d origins=%d "
                            "(err=%d) bindings=%u (err=%d)",
                            name, activeFlag ? 1 : 0, originCount,
                            (int)oe, returned, (int)be);
                        for (uint32_t i = 0; i < returned && i < 4;
                             ++i)
                            logPrintf(" [%s -> %s]",
                                        info[i].rchDevicePathName,
                                        info[i].rchInputPathName);
                        logPrintf("\n");
                    };
                    char typeBuf[128] = "";
                    vr::ETrackedPropertyError perr =
                        vr::TrackedProp_Success;
                    if (device != vr::k_unTrackedDeviceIndexInvalid)
                        vr::VRSystem()->GetStringTrackedDeviceProperty(
                            device, vr::Prop_ControllerType_String,
                            typeBuf, sizeof(typeBuf), &perr);
                    logPrintf(
                        "[muse-voice][diag] mode=%s ownLaser=%d "
                        "priority=100/%d "
                        "laserInteractive=%d chatInteractive=%d "
                        "aimingPanel=%d aimingChat=%d "
                        "mouseInside=%d/%d dashboard=%d "
                        "globalInput=%s legacyInput=%d "
                        "scenePid=%d wristDevice=%u type=%s\n",
                        app.runningInputMode.c_str(),
                        app.cfg.ownLaser ? 1 : 0,
                        (app.cfg.ownLaser &&
                         (ownAimingPanel || ownAimingChat ||
                          app.placement.grabbing()))
                            ? 100
                            : 0,
                        laserInteractive ? 1 : 0,
                        chatLaserInteractive ? 1 : 0,
                        app.diag.aimingAtPanel ? 1 : 0,
                        aimingAtChat ? 1 : 0,
                        panelMouseInside ? 1 : 0,
                        chatMouseInside ? 1 : 0,
                        app.diag.dashboardVisible ? 1 : 0,
                        app.diag.globalInputOn ? "ON" : "OFF",
                        vr::VRInput()->IsUsingLegacyInput() ? 1 : 0,
                        app.diag.scenePid, device,
                        typeBuf[0] ? typeBuf : "?");
                    dumpAction("push_to_talk", actTalk,
                               app.diag.talkActive);
                    dumpAction("toggle_conversation", actToggle,
                               app.diag.toggleActive);
                    dumpAction("toggle_mute", actMute,
                               app.diag.muteActive);
                }
            }
            // Grab: hold while pointing at the grip bar.
            readDigital(actGrab, s, ch);
            if (app.cfg.ownLaser) {
                // a40: pointer click = trigger OR grip OR the
                // (rebindable) grab action, edge-gated so a press
                // that started in the game never clicks the panel.
                bool click = false, grip = false, dummy = false;
                readDigital(actPointerClick, click, dummy);
                readDigital(actPointerGrip, grip, dummy);
                pointerDown = click || grip || s;
                auto edges = pointerGate.update(
                    ownAimingPanel || ownAimingChat, pointerDown);
                double nowSec = std::chrono::duration<double>(
                                    now - appStart)
                                    .count();
                if (edges.pressed && ownAimingPanel)
                    panelPointerDown(
                        (int)(ownPanelHit.u * Panel::kWidth),
                        (int)(ownPanelHit.v * Panel::kHeight),
                        pointerDevice);
                else if (edges.pressed && ownAimingChat)
                    chatPointerDown(ownChatHitX, ownChatHitY, nowSec);
                if (edges.released) panelPointerUp();
            } else {
                if (s && ch &&
                    app.hover.button() == PanelButton::GrabBar)
                    beginGrab(pointerDevice, GrabSource::Action);
                if (!s && ch) endGrab(GrabSource::Action);
            }
            readDigital(actReset, s, ch);
            if (s && ch) resetPlacement();
            // Stick push/pull adjusts grab distance.
            if (app.placement.grabbing() &&
                actDistance != vr::k_ulInvalidActionHandle) {
                vr::InputAnalogActionData_t a{};
                auto e = vr::VRInput()->GetAnalogActionData(
                    actDistance, &a, sizeof(a),
                    vr::k_ulInvalidInputValueHandle);
                if (e == vr::VRInputError_None && a.bActive &&
                    std::fabs(a.y) > 0.15f)
                    app.placement.adjustDistance(a.y * dt * 0.6f);
            }
        }

        // While grabbing, the panel rigidly follows the pointer hand.
        if (app.placement.grabbing()) {
            Transform wrist;
            if (devicePose(device, wrist)) {
                lastWristPose = wrist;
                haveWristPose = true;
            }
            Transform pointer;
            if (devicePose(grabDevice, pointer)) {
                Transform panelT = app.placement.updateGrab(pointer);
                auto m = toVr(panelT);
                vr::VROverlay()->SetOverlayTransformAbsolute(
                    overlay, vr::TrackingUniverseStanding, &m);
                if (chatOverlay != vr::k_ulOverlayHandleInvalid) {
                    auto cm = toVr(panelT * chatLocalOffset());
                    vr::VROverlay()->SetOverlayTransformAbsolute(
                        chatOverlay, vr::TrackingUniverseStanding,
                        &cm);
                }
            } else {
                logPrintf("[muse-voice] grab cancelled: pointer lost\n");
                app.placement.cancelGrab();
                grabSource = GrabSource::None;
                placementDirty = true;
                app.dirty = true;
            }
        }

        // Dashboard open/closed state for the diagnostics display.
        // The wrist panel coexists with the dashboard (it can be
        // hidden from the dashboard UI) so size/hand changes are
        // visible immediately while adjusting them.
        {
            bool dashVisible = vr::VROverlay()->IsDashboardVisible();
            if (dashVisible != app.diag.dashboardVisible) {
                app.diag.dashboardVisible = dashVisible;
                app.dashDirty = true;
                logPrintf("[muse-voice] dashboard %s\n",
                            dashVisible ? "opened" : "closed");
            }
        }

        // Overlay mouse events (laser pointer clicks on the panel).
        // NOTE: OpenVR mouse Y origin is bottom-left, panel pixels are
        // top-left, hence the flip. Verify on device; see README.
        vr::VREvent_t event{};
        while (vr::VROverlay()->PollNextOverlayEvent(overlay, &event,
                                                     sizeof(event))) {
            if (event.eventType == vr::VREvent_Quit) {
                vr::VROverlay()->DestroyOverlay(overlay);
                vr::VR_Shutdown();
                return 0;
            }
            int x = (int)event.data.mouse.x;
            int y = Panel::kHeight - 1 - (int)event.data.mouse.y;
            if (event.eventType == vr::VREvent_MouseMove) {
                panelMouseInside = true;  // a31: SteamVR says so
                // Only a hovered-BUTTON change is a visual change.
                // MouseMove fires constantly from hand tremor;
                // treating every pixel as dirty re-uploaded the
                // overlay texture ~90x/s and flickered (v0.2 bug).
                if (app.hover.update(x, y)) app.dirty = true;
            } else if (event.eventType == vr::VREvent_MouseLeave) {
                panelMouseInside = false;
                if (!app.placement.grabbing() && app.hover.clear())
                    app.dirty = true;
            } else if (event.eventType == vr::VREvent_MouseButtonDown) {
                panelMouseInside = true;
                panelPointerDown(x, y, event.trackedDeviceIndex);
            } else if (event.eventType == vr::VREvent_MouseButtonUp) {
                panelPointerUp();
            }
        }

        // a26: chat-strip mouse events (laser clicks on the
        // expand/collapse arrow). Only delivered while the
        // strip is interactive, i.e. while aiming at a bubble;
        // a click anywhere else on the bubble does nothing.
        if (chatOverlay != vr::k_ulOverlayHandleInvalid) {
            vr::VREvent_t cevent{};
            while (vr::VROverlay()->PollNextOverlayEvent(
                chatOverlay, &cevent, sizeof(cevent))) {
                if (cevent.eventType == vr::VREvent_Quit) {
                    vr::VROverlay()->DestroyOverlay(chatOverlay);
                    vr::VROverlay()->DestroyOverlay(overlay);
                    vr::VR_Shutdown();
                    return 0;
                }
                int x = (int)cevent.data.mouse.x;
                int y = chatPopupTextureHeight(
                            app.cfg.chatLogPopupSize) -
                        1 - (int)cevent.data.mouse.y;
                double nowSec = std::chrono::duration<double>(
                                    now - appStart)
                                    .count();
                if (cevent.eventType == vr::VREvent_MouseMove) {
                    chatMouseInside = true;
                    int hit = ChatPopupPanel::hitTestArrow(
                        app.chatView(nowSec), x, y);
                    if (hit != app.chatHoverEntry) {
                        app.chatHoverEntry = hit;
                        chatForceRedraw = true;
                    }
                } else if (cevent.eventType ==
                           vr::VREvent_MouseLeave) {
                    chatMouseInside = false;
                    if (app.chatHoverEntry != -1) {
                        app.chatHoverEntry = -1;
                        chatForceRedraw = true;
                    }
                } else if (cevent.eventType ==
                           vr::VREvent_MouseButtonDown) {
                    chatMouseInside = true;
                    chatPointerDown(x, y, nowSec);
                }
            }
        }

        // Dashboard mouse events (laser clicks in the SteamVR
        // dashboard). Settings apply immediately and save to
        // the config file; this path always has input focus, unlike
        // controller buttons outside the dashboard.
        if (dashOverlay != vr::k_ulOverlayHandleInvalid) {
            vr::VREvent_t devent{};
            while (vr::VROverlay()->PollNextOverlayEvent(
                dashOverlay, &devent, sizeof(devent))) {
                if (devent.eventType == vr::VREvent_Quit) {
                    vr::VROverlay()->DestroyOverlay(dashOverlay);
                    vr::VROverlay()->DestroyOverlay(overlay);
                    vr::VR_Shutdown();
                    return 0;
                }
                int x = (int)devent.data.mouse.x;
                int y = DashboardPanel::kHeight - 1 -
                        (int)devent.data.mouse.y;
                if (devent.eventType == vr::VREvent_MouseMove) {
                    if (app.dashHover.update(x, y, app.settingsTab))
                        app.dashDirty = true;
                } else if (devent.eventType == vr::VREvent_MouseLeave) {
                    if (app.dashHover.clear()) app.dashDirty = true;
                } else if (devent.eventType ==
                           vr::VREvent_MouseButtonDown) {
                    handleDashboardButton(DashboardPanel::hitTest(
                        x, y, app.settingsTab));
                }
            }
        }

#ifdef _WIN32
        if (desktopWindow) {
            desktopWindow->pump();
            bool vis = desktopWindow->visible();
            if (vis != app.desktopWindowVisible) {
                app.desktopWindowVisible = vis;
                app.dashDirty = true;
            }
        }
#endif
        syncEmbeddedHost();  // a42
        // Adapter feedback (a8 browser: caption/speaking + status
        // changes observed on the web page).
        {
            std::vector<UiEvent> feedback;
            app.adapter->pollFeedback(feedback);
            for (UiEvent ev : feedback) app.dispatch(ev);
            app.syncCallStateFromAdapter();  // a44
            static std::string lastAdapterStatus;
            std::string status = app.adapter->statusLine() + "|" +
                                 app.adapter->subtitleOverride() +
                                 "|" + app.adapter->museName() + "|" +
                                 app.adapter->avatarDiag();
            if (status != lastAdapterStatus) {
                lastAdapterStatus = status;
                app.dirty = true;
                app.dashDirty = true;
            }
            // a24: avatar arrived/changed -> redraw panel and
            // dashboard (dirty above via avatarDiag) and
            // re-upload the dashboard tab thumbnail with it.
            static AvatarImagePtr lastThumbAvatar;
            AvatarImagePtr avatar = app.museAvatar();
            if (avatar != lastThumbAvatar) {
                lastThumbAvatar = avatar;
                app.dirty = true;
                app.dashDirty = true;
                if (dashThumb != vr::k_ulOverlayHandleInvalid) {
                    std::vector<uint8_t> thumb(
                        DashboardPanel::kThumbSize *
                        DashboardPanel::kThumbSize * 4);
                    DashboardPanel::renderThumbnail(thumb.data(),
                                                    avatar);
                    vr::VROverlay()->SetOverlayRaw(
                        dashThumb, thumb.data(),
                        DashboardPanel::kThumbSize,
                        DashboardPanel::kThumbSize, 4);
                    logPrintf("[muse-voice] dashboard tab icon: "
                                "%s\n",
                                avatar ? "connected Muse avatar"
                                       : "generic mark");
                    std::fflush(stdout);
                }
            }
        }

        // a25: chat-log popups. Feed the transcript/caption,
        // expire old entries, show/hide the strip, and refresh
        // it at ~10 Hz while visible (fade + remaining bar).
        {
            double nowSec =
                std::chrono::duration<double>(now - appStart).count();
            bool chatChanged = app.updateChatPopups(nowSec);
            if (app.chatHoverEntry >=
                (int)app.chatPopups.entries().size())
                app.chatHoverEntry = -1;
            bool wantChat = app.wristVisible &&
                            app.chatPopups.visible() &&
                            chatOverlay !=
                                vr::k_ulOverlayHandleInvalid;
            if (wantChat != chatShown) {
                chatShown = wantChat;
                if (chatShown)
                    vr::VROverlay()->ShowOverlay(chatOverlay);
                else {
                    vr::VROverlay()->HideOverlay(chatOverlay);
                    chatMouseInside = false;
                    chatLaserLatch.reset();
                }
                chatChanged = true;
            }
            if (chatShown &&
                (chatChanged || chatForceRedraw ||
                 now - lastChatUpload >=
                     std::chrono::milliseconds(100))) {
                chatForceRedraw = false;
                if (app.chatPanel.render(app.chatView(nowSec))) {
                    presentChat();
                    lastChatUpload = now;
                }
            }
        }

        if (app.dirty && now - lastUpload >= kMinUploadInterval) {
            // render() reports whether the pixels actually changed;
            // presenting an identical texture is skipped.
            // (Re-uploading the same 640x400 texture every loop
            // iteration was the v0.2 laser-hover flicker; presenting
            // via SetOverlayRaw was the v0.2.1 blink-on-change.)
            if (app.panel.render(app.view())) {
                presentPanel();
                lastUpload = now;
            }
            app.dirty = false;
        }
        if (app.dashDirty &&
            dashOverlay != vr::k_ulOverlayHandleInvalid &&
            now - lastDashUpload >= kMinUploadInterval) {
            if (app.dashboard.render(app.dashboardView())) {
                presentDashboard();
                lastDashUpload = now;
            }
            app.dashDirty = false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(11));
    }
}
#endif  // MUSE_VOICE_HAVE_OPENVR

}  // namespace

namespace {

// Absolute path of the running executable ("" when unknown).
std::string currentExePath(const char* argv0) {
#ifdef _WIN32
    wchar_t buf[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        int m = WideCharToMultiByte(CP_UTF8, 0, buf, (int)n, nullptr, 0,
                                    nullptr, nullptr);
        if (m > 0) {
            std::string out((size_t)m, '\0');
            WideCharToMultiByte(CP_UTF8, 0, buf, (int)n, out.data(), m,
                                nullptr, nullptr);
            return out;
        }
    }
#else
    char buf[4096];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n > 0) return std::string(buf, (size_t)n);
#endif
    std::error_code ec;
    fs::path p = fs::absolute(argv0 ? argv0 : "", ec);
    return ec ? std::string() : p.string();
}

#ifdef _WIN32
std::wstring widenUtf8(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(),
                                nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}
// Quote one argument for a Windows command line.
std::wstring quoteArg(const std::string& arg) {
    std::wstring w = widenUtf8(arg);
    if (!w.empty() && w.find_first_of(L" \t\"") == std::wstring::npos)
        return w;
    std::wstring out = L"\"";
    size_t backslashes = 0;
    for (wchar_t c : w) {
        if (c == L'\\') {
            ++backslashes;
            continue;
        }
        if (c == L'"') out.append(backslashes * 2 + 1, L'\\');
        else
            out.append(backslashes, L'\\');
        backslashes = 0;
        out += c;
    }
    out.append(backslashes * 2, L'\\');
    out += L'"';
    return out;
}
#endif

}  // namespace

int main(int argc, char** argv) {
    std::string configPath;  // empty = default (see below)
    bool explicitConfig = false;
    std::string previewPath, previewState = "idle";
    Language previewLanguage = Language::English;
    TalkMode previewTalkMode = TalkMode::Hold;
    ChatLogFontSize previewChatFontSize = ChatLogFontSize::Small;
    ChatLogPopupSize previewChatPopupSize = ChatLogPopupSize::Medium;
    bool previewAvatar = false;
    bool demo = false;
    bool browserTest = false;
    bool checkUpdate = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--demo") demo = true;
        else if (a == "--browser-test") browserTest = true;
        else if (a == "--check-update") checkUpdate = true;
        else if (a == "--update-restart-wait")
            // a15: relaunched by the updater; give the old
            // process time to exit before registering overlays.
            std::this_thread::sleep_for(std::chrono::milliseconds(2000));
        else if (a == "--version" || a == "-V") {
            logPrintf("%s %s (%s)\n", appName(), MUSE_VOICE_VERSION_LABEL,
                        appBaseName());
            return 0;
        }
        else if (a == "--config" && i + 1 < argc) {
            configPath = argv[++i];
            explicitConfig = true;
        }
        else if (a == "--preview" && i + 1 < argc) previewPath = argv[++i];
        else if (a == "--state" && i + 1 < argc) previewState = argv[++i];
        else if (a == "--lang" && i + 1 < argc)
            previewLanguage = parseLanguage(argv[++i]);
        else if (a == "--talk-mode" && i + 1 < argc)
            previewTalkMode = parseTalkMode(argv[++i]);
        else if (a == "--chat-font-size" && i + 1 < argc)
            previewChatFontSize = parseChatLogFontSize(argv[++i]);
        else if (a == "--chat-popup-size" && i + 1 < argc)
            previewChatPopupSize =
                parseChatLogPopupSize(argv[++i]);
        else if (a == "--preview-avatar") previewAvatar = true;
        else if (a == "--help" || a == "-h") {
            logPrintf(
                "%s %s\n"
                "steamvr-voice-interface-for-muse [--config FILE] "
                "[--demo] [--version]\n"
                "  default config: steamvr-voice-interface-for-muse.cfg "
                "in the per-user data folder\n"
                "                 (%LOCALAPPDATA%\\"
                "SteamVRVoiceInterfaceForMuse\\ on Windows; a legacy\n"
                "                 config next to the exe is migrated "
                "there on first start)\n"
                "                 [--browser-test]  (headless CDP check)\n"
                "                 [--check-update]  (GitHub release check;\n"
                "                                    needs update_repo)\n"
                "                 [--preview out.png [--state "
                "idle|listening|speaking|muted|grabbing|chatlog|"
                "chatlog-expanded|dashboard|dashboard-call|"
                "dashboard-display|dashboard-input|"
                "dashboard-browser|dashboard-other|"
                "dashboard-thumb] [--lang en|ja] "
                "[--talk-mode hold|toggle] "
                "[--chat-font-size small|medium|large] "
                "[--chat-popup-size small|medium|large] "
                "[--preview-avatar]]\n",
                appName(), MUSE_VOICE_VERSION_LABEL);
            return 0;
        }
    }
    if (!previewPath.empty())
        return runPreview(previewPath, previewState, previewLanguage,
                          previewTalkMode, previewAvatar,
                          previewChatFontSize, previewChatPopupSize);
    if (demo) return runDemo();

    App app;
    std::string error;
    std::string exePath = currentExePath(argv[0]);
    std::string exeDir = fs::path(exePath).parent_path().string();
    if (exeDir.empty()) exeDir = ".";
    // a34: log to muse-voice.log next to the exe (UTF-8) as
    // well as the console, so on-device reports can attach
    // the file instead of copy-pasting a mojibake console.
    // The previous run is kept as muse-voice.prev.log.
    if (initLogFile(exeDir))
        logPrintf("[muse-voice] %s %s\n[muse-voice] log file: %s "
                  "(previous run: muse-voice.prev.log)\n",
                  appName(), MUSE_VOICE_VERSION_LABEL,
                  logFilePath().c_str());
    else
        logPrintf("[muse-voice] WARNING: could not open a log "
                  "file; console only\n");
    // Default config (a35): the project-name file in the
    // per-user data folder (%LOCALAPPDATA%\
    // SteamVRVoiceInterfaceForMuse\ on Windows, next to the
    // browser/embedded profiles), so settings survive
    // updates and per-version extract folders and the install
    // folder need not be writable. A legacy config next to
    // the exe (or in the CWD) is copied there on first start.
    // An explicit --config is used as given, with no
    // migration. Pre-a20 config files are not migrated.
    std::string cfgToLoad;
    if (explicitConfig) {
        cfgToLoad = configPath;
    } else {
        ResolvedConfigPath resolved =
            resolveConfigPath(exeDir, ".", appDataBaseDir());
        cfgToLoad = resolved.path;
        if (!resolved.migratedFrom.empty())
            logPrintf("[muse-voice] config migrated: %s -> %s "
                      "(original kept, no longer used)\n",
                      resolved.migratedFrom.c_str(),
                      cfgToLoad.c_str());
        if (!resolved.migrationError.empty())
            logPrintf("[muse-voice] WARNING: config migration "
                      "failed (%s); using the legacy file for "
                      "now\n",
                      resolved.migrationError.c_str());
    }
    logPrintf("[muse-voice] config file: %s\n", cfgToLoad.c_str());
    if (!loadConfig(cfgToLoad, app.cfg, error)) {
        logPrintf("[muse-voice] config error: %s\n", error.c_str());
        return 1;
    }
    {
        // a23: apply the configured talk mode before any input.
        AdapterEvent ignored;
        app.state.setTalkMode(app.cfg.talkMode, ignored);
        logPrintf("[muse-voice] talk mode: %s\n",
                    talkModeCode(app.cfg.talkMode));
    }
    if (browserTest) return runBrowserTest(app.cfg);
    if (checkUpdate) {
        // Headless a15 check: same code path as the dashboard
        // CHECK UPDATE button, without SteamVR.
        std::error_code ec;
        std::string installDir = fs::absolute(exeDir, ec).string();
        UpdateManager updater;
        updater.init(app.cfg.update, MUSE_VOICE_VERSION_LABEL,
                     installDir.empty() ? exeDir : installDir);
        if (!updater.enabled()) {
            logPrintf("[muse-voice][update] disabled: set "
                        "update_repo = owner/repo in %s "
                        "(public GitHub repo; no account needed "
                        "on the app side)\n",
                        configFileName());
            return 1;
        }
        UpdateStatus st = updater.checkSync();
        logPrintf("[muse-voice][update] %s\n", st.message.c_str());
        return st.state == UpdateState::Error ? 1 : 0;
    }
    app.adapter = makeAdapter(app.cfg);

#ifdef MUSE_VOICE_HAVE_OPENVR
    return runOverlay(exeDir, cfgToLoad, app);
#else
    logPrintf("[muse-voice] built WITHOUT OpenVR (MUSE_VOICE_WITH_OPENVR=OFF or SDK "
                "unavailable).\n[muse-voice] running headless demo instead.\n");
    return runDemo();
#endif
}
