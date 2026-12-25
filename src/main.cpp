// SteamVR Voice Interface for Muse — SteamVR wrist panel.
// (a20: all names follow the project name; see
// include/muse_voice/naming.hpp.)
//
// OpenVR overlay app (Windows PC and Steam Frame standalone /
// SteamOS ARM64): wrist panel following a controller or the HMD,
// SteamVR Input actions for talk / start-end / full-text, clickable
// panel via the app's own laser pointer, events forwarded to a
// connection driving Muse web (embedded WebView2 on Windows, or
// an external Chromium-family browser over CDP). The core library
// (state/panel/adapter/config) is platform-independent C++17; this
// file is the OpenVR shell around it.
#include <algorithm>
#include <cctype>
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
#include "muse_voice/browser_launch.hpp"
#include "muse_voice/chat_log.hpp"
#include "muse_voice/color_space.hpp"
#include "muse_voice/embedded_adapter.hpp"
#include "muse_voice/config.hpp"
#include "muse_voice/dashboard.hpp"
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
#include <fcntl.h>
#include <sys/file.h>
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
#if !defined(_WIN32) && defined(MUSE_VOICE_HAVE_OPENVR)
// Linux / SteamOS: persistent OpenGL textures via a surfaceless
// EGL context (see GlPanelTexture below), the counterpart of the
// Windows D3D11 path. libEGL/libGLESv2 are dlopen'ed at runtime,
// so the binary gains no link-time dependency and simply falls
// back to SetOverlayRaw where they are unavailable.
#define MUSE_VOICE_HAVE_EGL_GL 1
#include <dlfcn.h>
#endif
#if defined(MUSE_VOICE_HAVE_D3D11) || defined(MUSE_VOICE_HAVE_EGL_GL)
#define MUSE_VOICE_HAVE_GPU_TEXTURE 1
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
    // a49: position-adjustment preview. While the chat-log
    // position is being adjusted (settings +/- rows, reset,
    // docked/separated or follow-target switch, grab-bar
    // drag) the real strip shows the settings preview's test
    // sentences (chatLogPreviewEntries) instead of the live
    // entries, for kChatPositionPreviewSeconds after the
    // last adjustment input and for the whole grab drag.
    // b1: the preview also stays up for as long as the Chat
    // Log settings tab is showing, and live entries do not
    // replace it meanwhile. b4: that only counts in the
    // SteamVR dashboard (VR); the desktop settings window
    // showing the Chat Log tab never replaces the in-VR
    // log, and position adjustments made from the desktop
    // do not raise the preview either (grab-bar drags and
    // dashboard adjustments still do). Closing the
    // dashboard or leaving the tab returns to live. The
    // long preview entry can be folded/unfolded with its
    // arrow or the expand button (chatPreviewExpanded).
    // Epoch stamps the preview entries so they stay faded in
    // and still instead of re-sliding every frame.
    double chatPreviewEpoch = -1;
    double chatPreviewUntil = -1;
    bool chatPreviewExpanded = false;
    void showChatPositionPreview(double now) {
        if (now >= chatPreviewUntil &&
            !chatPlacement.grabbing()) {
            chatPreviewEpoch = now;
            chatPreviewExpanded = false;
        }
        chatPreviewUntil = now + kChatPositionPreviewSeconds;
    }
    bool chatTabPreviewActive() const {
        return chatTabPreviewShown(settingsTab,
                                   diag.dashboardVisible,
                                   diag.dashboardTabVisible);
    }
    bool chatPreviewActive(double now) const {
        return chatPlacement.grabbing() ||
               now < chatPreviewUntil ||
               chatTabPreviewActive();
    }
    PanelPlacement placement;
    // a48: separated chat-log placement (own offset/grab).
    PanelPlacement chatPlacement;
    HoverTracker hover;  // button under the laser (not raw pixels)
    DashboardHoverTracker dashHover;
    InputDiagnostics diag;
    bool panelTalkHeld = false;
    bool wristVisible = true;  // master show/hide setting
    // b4: whether the panel overlay is actually shown
    // right now (master setting + hide-when-not-looking
    // gate). Docked chat / laser aiming follow this.
    bool panelOverlayShown = true;
    PanelLookGate panelLookGate;
    // b5: eased alpha for hide-when-not-looking; the
    // overlay stays shown (and the docked chat with it)
    // until the fade-out completes.
    PanelFade panelFade;
    bool panelWantShown = true;
    // b4: manual avatar re-fetch button state (label +
    // live-frame recovery re-arm on press).
    bool avatarRefetchPending = false;
    bool avatarRefetchSawFetching = false;
    double avatarRefetchSince = -1;
    bool liveIconRecoveryRearm = false;
    bool quitRequested = false;  // a47: tray Exit
    bool autoLaunch = false;
    std::string browserStatusOverride;  // preview rendering only
    std::string museNameOverride;       // preview rendering only
    AvatarImagePtr avatarOverride;      // preview rendering only
    bool previewWindowsKinds = false;   // preview rendering only
    // Connected controller family (binding explanation);
    // refreshed with the device indices once a second.
    ControllerKind controllerKind = ControllerKind::Unknown;
    ControllerKind controllerKindOverride =
        ControllerKind::Unknown;  // preview rendering only
    bool controllerKindOverrideSet = false;
    bool previewUpdateNotice = false;  // preview rendering only
    // a49: avatar saved from a previous successful fetch
    // (avatarCachePath under the per-user data folder),
    // shown from startup until a fresh fetch replaces it.
    AvatarImagePtr cachedAvatar;
    std::string avatarCacheFile;
    // a24: connected Muse's avatar (fetched by the adapter from
    // the web page); null = generic mark in the top-left icon.
    // a49: a fresh fetch wins, then the saved cache.
    AvatarImagePtr museAvatar() const {
        if (avatarOverride) return avatarOverride;
        if (adapter && adapter->museAvatar()) {
            // b1: a provisional (pre-name, possibly default)
            // fetch must not replace a previously cached
            // named-stage avatar on screen.
            if (adapter->museAvatarProvisional() &&
                cachedAvatar && cfg.browser.detectAvatar)
                return cachedAvatar;
            // b3: a suspected-default fetch must not
            // replace a different cached avatar on screen
            // (the cache may hold the real one; a default
            // already in the cache is overwritten once a
            // non-suspect fetch lands).
            if (adapter->museAvatarSuspectDefault() &&
                cachedAvatar && cfg.browser.detectAvatar &&
                avatarFingerprint(*cachedAvatar) !=
                    avatarFingerprint(*adapter->museAvatar()))
                return cachedAvatar;
            return adapter->museAvatar();
        }
        if (cfg.browser.detectAvatar) return cachedAvatar;
        return nullptr;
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
    // a48: name as shown. Japanese UI keeps the detected
    // name verbatim (the embedded font covers it); before
    // a48 every non-ASCII byte was dropped, so a Japanese
    // Muse name silently became "MUSE" even when detected.
    // English UI keeps the ASCII form for its bitmap font.
    std::string museNameDisplay() const {
        return cfg.language == Language::Japanese
                   ? museName()
                   : museNameAscii();
    }
    bool museThinking() const {
        return adapter && adapter->museThinking();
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
    void setAdapter(const std::string& requested) {
        // b7: embedded cannot be selected off Windows.
#ifdef _WIN32
        const std::string name =
            normalizeAdapterForPlatform(requested, true);
#else
        const std::string name =
            normalizeAdapterForPlatform(requested, false);
#endif
        if (cfg.adapter == name && adapter) return;
        if (adapter) {
            if (state.talkHeld()) adapter->onEvent(AdapterEvent::TalkStopped);
            if (state.conversationActive())
                adapter->onEvent(AdapterEvent::ConversationStopped);
        }
        cfg.adapter = name;
        adapter = makeAdapter(cfg);
        chatPopups.reset();  // a25: fresh baseline, no backlog
        if (state.conversationActive())
            adapter->onEvent(AdapterEvent::ConversationStarted);
        // Hand the mic gate over as-is: an open talk gate
        // (held or toggled on) reopens on the new connection;
        // otherwise it stays muted.
        if (state.talkHeld())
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
            if (state.conversationActive())
                adapter->onEvent(AdapterEvent::ConversationStopped);
            adapter = makeAdapter(cfg);
            if (state.conversationActive())
                adapter->onEvent(AdapterEvent::ConversationStarted);
            // Hand the mic gate over as-is (see setAdapter).
            if (state.talkHeld())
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
        v.language = cfg.language;
        v.talkMode = cfg.talkMode;
        v.museName = museNameDisplay();
        v.avatar = museAvatar();
        v.followHmd = cfg.followTarget == "hmd";  // a48
        v.subtitle = subtitleText(cfg.language, state.status(),
                                  state.conversationActive(),
                                  v.museName, cfg.talkMode,
                                  museThinking());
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
        v.callVolumePercent = cfg.callVolumePercent;  // b2
        v.chatLogEnabled = cfg.chatLogEnabled;
        v.chatLogSeconds = cfg.chatLogSeconds;
        v.chatLogKeepExpanded = cfg.chatLogKeepExpanded;
        v.chatLogMaxVisible = cfg.chatLogMaxVisible;  // b3
        v.chatLogFontSize = cfg.chatLogFontSize;  // a43
        v.chatLogPopupSize = cfg.chatLogPopupSize;  // a44
        v.chatLogDocked = cfg.chatLogDocked;  // a48
        v.chatLogFollowTarget = cfg.chatLogFollowTarget;
        v.chatLogShowAvatar = cfg.chatLogShowAvatar;
        v.chatLogLagFollow = cfg.chatLogLagFollow;  // b5
        v.chatLogLagSpeed = cfg.chatLogLagSpeed;
        v.chatOffset = chatPlacement.offset();
        v.chatOffsetCustomized = chatPlacement.isCustomized();
        v.laserPitchDegrees = cfg.laserPitchDegrees;  // a41
        v.laserYawDegrees = cfg.laserYawDegrees;
    v.controllerKind = controllerKindOverrideSet
                           ? controllerKindOverride
                           : controllerKind;
        v.museName = museNameDisplay();
        v.avatar = museAvatar();
        v.version = MUSE_VOICE_VERSION_LABEL;
        v.status = state.status();
        v.conversationActive = state.conversationActive();
        v.talkHeld = state.talkHeld();
        v.adapter = cfg.adapter;
        if (adapter) v.browserStatus = adapter->statusLine();
        if (!browserStatusOverride.empty())
            v.browserStatus = browserStatusOverride;
        v.browserLoginWait =
            v.browserStatus.find("LOGIN WAIT") != std::string::npos;
        v.browserKind = cfg.browser.kind;
        if (previewWindowsKinds) {
            v.windowsBrowserKinds = true;
            v.embeddedAvailable = true;  // preview as Windows
        }
        if (adapter) v.browserDetail = adapter->detailLine();
        // b7: avatar-fetch diagnostics ("AVATAR: ...") are
        // log-only now; the connection status no longer
        // shows them. The adapters still log every change.
        if (auto* browser =
                dynamic_cast<BrowserAdapter*>(adapter.get())) {
            v.browserRunning = browser->status().browserName;
        }
        if (!browserStatusOverride.empty() &&
            v.browserRunning.empty())
            v.browserRunning =
                cfg.browser.kind == "chrome"    ? "CHROME"
                : cfg.browser.kind == "chromium" ? "CHROMIUM"
                                                 : "EDGE";
        v.followTarget = cfg.followTarget;  // a47
        v.panelHideWhenNotLooking =
            cfg.panelHideWhenNotLooking;  // b4
        v.panelLookSensitivity = cfg.panelLookSensitivity;
        v.avatarRefetching = avatarRefetchPending;  // b4
        v.panelOffset = placement.offset();  // a47
        v.panelWidthMeters = cfg.panelWidthMeters;
        v.wristPanelVisible = wristVisible;
        v.autoLaunch = autoLaunch;
        v.desktopWindowVisible = desktopWindowVisible;
        v.offsetCustomized = placement.isCustomized();
        v.updateStatus = updater.statusLine();
        if (v.updateStatus.empty())
            v.updateStatus = "UPDATE: OFF (SET update_repo)";
        v.updateButtonLabel = updater.buttonLabel();
        UpdateStatus ust = updater.status();
        v.updateAttention =
            ust.state == UpdateState::UpdateAvailable ||
            ust.state == UpdateState::ReadyToApply;
        // Footer notice left of the version: the startup
        // check (async, checkOnStart) feeds this, so a
        // newer release is visible from every tab without
        // opening the Other tab. No notice while checking,
        // up to date, disabled, or after a failed check.
        v.updateNotice = updateNoticeVisible(ust.state);
        v.updateLatestVersion = ust.latestVersion;
        if (previewUpdateNotice) {
            // Preview only: simulate the startup check
            // having found the next release.
            v.updateNotice = true;
            v.updateLatestVersion = "b6";
            v.updateAttention = true;
            v.updateStatus = "UPDATE: b6 AVAILABLE (NOW " +
                             std::string(MUSE_VOICE_VERSION_LABEL) +
                             ")";
            v.updateButtonLabel = "DOWNLOAD";
        }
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
        chatPopups.setMaxVisible(cfg.chatLogMaxVisible);  // b3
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
        // a49/b1: preview replaces the live entries (same
        // test bubbles as the settings preview) while
        // adjusting the position or while the Chat Log tab
        // is showing; live updates do not replace it.
        bool preview = chatPreviewActive(now);
        v.entries = preview
                        ? chatLogPreviewEntries(
                              cfg.language,
                              chatPreviewEpoch < 0 ? now
                                                   : chatPreviewEpoch,
                              cfg.chatLogMaxVisible)
                        : chatPopups.entries();
        if (preview && chatPreviewExpanded &&
            !v.entries.empty())
            v.entries.back().expanded = true;  // long test entry
        v.now = now;
        v.preview = preview;  // b4: never consumes display time
        v.seconds = cfg.chatLogSeconds;
        v.language = cfg.language;
        v.museName = museNameDisplay();
        v.keepExpanded = cfg.chatLogKeepExpanded;
        v.fontSize = cfg.chatLogFontSize;  // a43
        v.popupSize = cfg.chatLogPopupSize;  // a44
        v.maxVisible = cfg.chatLogMaxVisible;  // b3
        v.hoverEntry = chatHoverEntry;
        // a48: separated-log extras.
        v.showGrabBar = !cfg.chatLogDocked &&
                        cfg.chatLogFollowTarget != "hmd";
        v.grabbing = chatPlacement.grabbing();
        v.showAvatar = !cfg.chatLogDocked && cfg.chatLogShowAvatar;
        // b2: during a call the chat-log column shows the
        // call screen's moving avatar when capture works;
        // still avatar otherwise. Panel/settings icons are
        // unaffected (they use museAvatar() directly).
        v.avatar = museAvatar();
        if (adapter && adapter->liveAvatar()) {
            v.avatar = adapter->liveAvatar();
            // b3: live frame -> tall rectangle, nearly
            // full body. No live frame (capture failed /
            // not in a call) keeps the round still avatar.
            v.avatarLive = true;
        }
        return v;
    }
};

std::unique_ptr<IAdapter> makeAdapter(const Config& cfg) {
    if (cfg.adapter == "hotkey")
        return std::make_unique<HotkeyAdapter>(cfg.hotkeys);
    // b2: the Call-tab volume rides in BrowserConfig so a
    // recreated adapter (connection/kind switch) starts at
    // the saved volume; live changes go via setCallVolume.
    BrowserConfig browser = cfg.browser;
    browser.volumePercent = cfg.callVolumePercent;
    // External-browser UI language follows the app UI
    // language (--lang at browser launch; see
    // browserLaunchArgs). The embedded WebView2
    // connection ignores this: it has no browser chrome
    // of its own to localize, and its environment
    // language is left to WebView2/the OS.
    browser.uiLanguage = languageCode(cfg.language);
#ifdef _WIN32
    const std::string adapterName =
        normalizeAdapterForPlatform(cfg.adapter, true);
#else
    const std::string adapterName =
        normalizeAdapterForPlatform(cfg.adapter, false);
    // b7: off Windows the external browser is the only
    // connection, so it always auto-launches and connects
    // to the Muse page at app startup (adapter creation
    // starts its worker) and again when a call starts
    // (see BrowserAdapter), whatever the config says.
    browser.autoLaunch = true;
#endif
    if (adapterName == "browser")
        return std::make_unique<BrowserAdapter>(browser);
    if (adapterName == "embedded")
        return std::make_unique<EmbeddedAdapter>(browser,
                                                 cfg.embedded);
    return std::make_unique<LoggingAdapter>();
}

int runPreview(const std::string& path, const std::string& stateName,
               Language language = Language::English,
               TalkMode talkMode = TalkMode::Hold,
               bool avatarDemo = false,
               ChatLogFontSize chatFontSize = ChatLogFontSize::Small,
               ChatLogPopupSize chatPopupSize =
                   ChatLogPopupSize::Medium,
               int chatMaxVisible = 3) {
    App app;
    app.cfg = defaultConfig();
    app.cfg.language = language;
    app.cfg.talkMode = talkMode;
    app.cfg.chatLogFontSize = chatFontSize;  // a43 preview
    app.cfg.chatLogPopupSize = chatPopupSize;  // a44 preview
    app.cfg.chatLogMaxVisible = chatMaxVisible;  // b3 preview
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
    if (stateName == "chatlog" || stateName == "chatlog-expanded" ||
        stateName == "chatlog-separated" ||
        stateName == "chatlog-live") {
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
        v.maxVisible = chatMaxVisible;  // b3
        v.museName = "MyMuse";
        if (stateName == "chatlog-separated" ||
            stateName == "chatlog-live") {
            // a48: separated strip with grab bar + avatar.
            // b3 chatlog-live: tall rectangle live avatar.
            v.showGrabBar = true;
            v.showAvatar = true;
            v.avatar = makePreviewAvatarImage();
            v.avatarLive = stateName == "chatlog-live";
            v.preview = true;  // b4: preview never ages out
            v.seconds = 60;
            v.entries = chatLogPreviewEntries(language, 100.0,
                                              chatMaxVisible);
            app.chatPanel.render(v);
            if (!writePng(path, app.chatPanel.data(),
                          app.chatPanel.width(),
                          app.chatPanel.height()))
                return 1;
            logPrintf("[muse-voice] preview written: %s "
                        "(state=%s)\n",
                      path.c_str(), stateName.c_str());
            return 0;
        }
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
    // dashboard-<tab> previews each settings tab.
    // Extra variants: dashboard-call-browser (external
    // browser kind row, Windows kinds) and
    // dashboard-display-input-hmd (HMD follow + note).
    SettingsTab previewTab = SettingsTab::Call;
    bool previewBrowserKind = false;
    bool previewStandalone = false;
    bool previewHmd = false;
    bool previewChatLogOff = false;
    bool dashboardPreview = stateName == "dashboard" ||
                            stateName == "dashboard-thumb";
    if (stateName.rfind("dashboard-", 0) == 0 &&
        stateName != "dashboard-thumb") {
        std::string suffix = stateName.substr(10);
        dashboardPreview = true;
        if (suffix == "display-input" || suffix == "display" ||
            suffix == "input") {
            previewTab = SettingsTab::DisplayInput;
            app.controllerKindOverride = ControllerKind::SteamFrame;
            app.controllerKindOverrideSet = true;
        } else if (suffix == "display-input-oculus") {
            previewTab = SettingsTab::DisplayInput;
            app.controllerKindOverride = ControllerKind::OculusTouch;
            app.controllerKindOverrideSet = true;
        } else if (suffix == "display-input-index") {
            previewTab = SettingsTab::DisplayInput;
            app.controllerKindOverride = ControllerKind::Knuckles;
            app.controllerKindOverrideSet = true;
        } else if (suffix == "display-input-hmd") {
            previewTab = SettingsTab::DisplayInput;
            previewHmd = true;
        } else if (suffix == "chatlog")
            previewTab = SettingsTab::ChatLog;
        else if (suffix == "chatlog-off") {
            previewTab = SettingsTab::ChatLog;
            previewChatLogOff = true;
        }
        else if (suffix == "chatlog-separated") {
            previewTab = SettingsTab::ChatLog;
            app.cfg.chatLogDocked = false;
            app.cfg.chatLogShowAvatar = true;
            if (!app.avatarOverride)
                app.avatarOverride = makePreviewAvatarImage();
        }
        else if (suffix == "browser")
            previewTab = SettingsTab::Browser;
        else if (suffix == "other") previewTab = SettingsTab::Other;
        else if (suffix == "update") {
            previewTab = SettingsTab::Other;
            app.previewUpdateNotice = true;
        }
        else if (suffix == "call-browser") {
            previewTab = SettingsTab::Call;
            previewBrowserKind = true;
        } else if (suffix == "call-standalone") {
            // Standalone (non-Windows) Call tab: system
            // Chromium only, no connection/kind selectors.
            previewTab = SettingsTab::Call;
            previewStandalone = true;
        } else if (suffix != "call") dashboardPreview = false;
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
                app.diag.expandActive = true;
            app.diag.globalInputKnown = true;
            app.diag.globalInputOn = false;
            app.diag.dashboardVisible = true;
            app.diag.lastEvent = "PUSH_TO_TALK PRESSED";
            app.diag.inputAvailable = true;
            app.diag.leftDevice = 3;
            app.diag.rightDevice = 4;
            app.diag.scenePid = 1234;
            app.diag.lastEventAgeSec = 12;
            app.cfg.adapter =
                (previewBrowserKind || previewStandalone)
                    ? "browser"
                    : "embedded";
            // Preview the Windows connection choices (the
            // embedded option exists there) on any host,
            // except the standalone variant.
            app.previewWindowsKinds = !previewStandalone;
            if (previewStandalone) {
                app.cfg.browser.kind = "chromium";
                app.browserStatusOverride = "CONNECTED - READY";
            }
            if (previewBrowserKind) {
                app.cfg.browser.kind = "chrome";
                app.browserStatusOverride = "CONNECTED - READY";
            }
            if (previewHmd) app.cfg.followTarget = "hmd";
            // b4: show the hide-when-not-looking rows on.
            app.cfg.panelHideWhenNotLooking = true;
            app.cfg.panelLookSensitivity = 50;
            app.placement = PanelPlacement(
                defaultFollowOffset(app.cfg, app.cfg.followTarget));
            app.chatPlacement = PanelPlacement(
                defaultChatFollowOffset(app.cfg,
                                        app.cfg.chatLogFollowTarget));
            // Generic name in the preview image (a19).
            if (app.browserStatusOverride.empty())
                app.browserStatusOverride = "CONNECTED - READY";
            app.cfg.chatLogEnabled = !previewChatLogOff;
            app.cfg.chatLogSeconds = 8;
            app.settingsTab = previewTab;  // a42
            app.configPath = previewStandalone
                ? "/home/steamos/.local/share/"
                  "steamvr-voice-interface-for-muse/"
                  "steamvr-voice-interface-for-muse.cfg"
                : "C:\\Users\\user\\AppData\\Local\\"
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
    // a48 panel variants: hmd (standby/muted), hmd-call
    // (in call/muted), hmd-input (in call/mic input).
    if (stateName.rfind("hmd", 0) == 0) {
        app.cfg.followTarget = "hmd";
        if (stateName != "hmd")
            app.dispatch(UiEvent::ToggleConversation);
        if (stateName == "hmd-input")
            app.dispatch(UiEvent::TalkPressed);
    }
    else if (stateName == "listening") app.dispatch(UiEvent::TalkPressed);
    else if (stateName == "speaking") {
        app.dispatch(UiEvent::ToggleConversation);
        app.dispatch(UiEvent::AdapterSpeakingStarted);
    } else if (stateName == "in-call" || stateName == "muted") {
        // b1: no mute operation; the muted look is simply
        // in-call with the talk gate closed.
        app.dispatch(UiEvent::ToggleConversation);
    }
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
    BrowserConfig browser = cfg.browser;
    browser.uiLanguage = languageCode(cfg.language);
    BrowserAdapter adapter(browser);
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
                           UiEvent::TalkReleased,       UiEvent::TalkPressed,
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
// predictedSecondsFromNow > 0 asks SteamVR for the pose as it
// will be that far in the future (used by delayed follow, whose
// absolute transform is only composited on the next frame).
bool devicePose(vr::TrackedDeviceIndex_t idx, Transform& out,
                float predictedSecondsFromNow = 0.0f) {
    if (idx == vr::k_unTrackedDeviceIndexInvalid) return false;
    vr::TrackedDevicePose_t poses[vr::k_unMaxTrackedDeviceCount];
    vr::VRSystem()->GetDeviceToAbsoluteTrackingPose(
        vr::TrackingUniverseStanding, predictedSecondsFromNow,
        poses, vr::k_unMaxTrackedDeviceCount);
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
    bool upload(const uint8_t* rgba, uint32_t width) {
        context->UpdateSubresource(texture, 0, nullptr, rgba, width * 4,
                                   0);
        context->Flush();
        return true;
    }
    vr::Texture_t vrTexture() const {
        vr::Texture_t tex{};
        tex.handle = sharedHandle;
        tex.eType = vr::TextureType_DXGISharedHandle;
        tex.eColorSpace = vr::ColorSpace_Auto;
        return tex;
    }
};
using GpuPanelTexture = D3DPanelTexture;
#endif  // MUSE_VOICE_HAVE_D3D11

#ifdef MUSE_VOICE_HAVE_EGL_GL
// Persistent OpenGL texture updated in place and handed to SteamVR
// as TextureType_OpenGL: the Linux/SteamOS counterpart of
// D3DPanelTexture above.
//
// Why this exists (b8 device report): the v0.2.2 in-place-texture
// fix only ever landed on Windows. On the Steam Frame standalone
// every surface fell back to SetOverlayRaw, which SteamVR treats
// as a brand-new texture (allocate + upload) on every call, so
// the dashboard settings screen blinked out for a frame every
// time the laser touched a button and the hover highlight
// changed the pixels -- the same blink the panel had in v0.2.1,
// just on the platform that never got the GPU path.
//
// A surfaceless EGL context (Mesa EGL_PLATFORM_SURFACELESS_MESA,
// with a 1x1 pbuffer fallback) owns one texture per surface;
// uploads overwrite it in place via glTexSubImage2D and the same
// texture name is re-submitted, so the compositor never sees the
// texture go away. libEGL/libGLESv2 are dlopen'ed: no link-time
// dependency, and any failure (library missing, no surfaceless
// context, texture creation error) leaves the caller on the
// SetOverlayRaw fallback, where hover highlights are suppressed
// instead (see hoverHighlightEnabled in panel.hpp).
struct GlContext {
    using EglGetDisplayFn = void* (*)(void*);
    using EglGetPlatformDisplayFn = void* (*)(unsigned int, void*,
                                              const int32_t*);
    using EglInitializeFn = unsigned int (*)(void*, int32_t*, int32_t*);
    using EglBindApiFn = unsigned int (*)(unsigned int);
    using EglChooseConfigFn = unsigned int (*)(void*, const int32_t*,
                                               void**, int32_t, int32_t*);
    using EglCreateContextFn = void* (*)(void*, void*, void*,
                                         const int32_t*);
    using EglCreatePbufferSurfaceFn = void* (*)(void*, void*,
                                                const int32_t*);
    using EglMakeCurrentFn = unsigned int (*)(void*, void*, void*, void*);
    using EglGetErrorFn = int32_t (*)();
    using EglGetProcAddressFn = void* (*)(const char*);
    using GlGenTexturesFn = void (*)(int32_t, uint32_t*);
    using GlDeleteTexturesFn = void (*)(int32_t, const uint32_t*);
    using GlBindTextureFn = void (*)(unsigned int, uint32_t);
    using GlTexParameteriFn = void (*)(unsigned int, unsigned int, int32_t);
    using GlTexImage2DFn = void (*)(unsigned int, int32_t, int32_t, int32_t,
                                    int32_t, int32_t, unsigned int,
                                    unsigned int, const void*);
    using GlTexSubImage2DFn = void (*)(unsigned int, int32_t, int32_t,
                                       int32_t, int32_t, int32_t,
                                       unsigned int, unsigned int,
                                       const void*);
    using GlFinishFn = void (*)();
    using GlGetErrorFn = unsigned int (*)();
    using GlGetStringFn = const unsigned char* (*)(unsigned int);

    bool tried = false;
    bool ok = false;
    void* display = nullptr;
    void* context = nullptr;
    GlGenTexturesFn genTextures = nullptr;
    GlDeleteTexturesFn deleteTextures = nullptr;
    GlBindTextureFn bindTexture = nullptr;
    GlTexParameteriFn texParameteri = nullptr;
    GlTexImage2DFn texImage2D = nullptr;
    GlTexSubImage2DFn texSubImage2D = nullptr;
    GlFinishFn finish = nullptr;
    GlGetErrorFn getError = nullptr;

    static GlContext& instance() {
        static GlContext ctx;  // leaked on purpose: process-lifetime
        return ctx;
    }
    bool init() {
        if (tried) return ok;
        tried = true;
        void* egl = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!egl) egl = dlopen("libEGL.so", RTLD_NOW | RTLD_LOCAL);
        if (!egl) {
            logPrintf("[muse-voice] WARNING: libEGL not loadable (%s); "
                      "falling back to SetOverlayRaw.\n",
                      dlerror());
            return false;
        }
        auto sym = [&](const char* name) {
            return dlsym(egl, name);
        };
        auto getDisplay = (EglGetDisplayFn)sym("eglGetDisplay");
        auto initialize = (EglInitializeFn)sym("eglInitialize");
        auto bindApi = (EglBindApiFn)sym("eglBindAPI");
        auto chooseConfig = (EglChooseConfigFn)sym("eglChooseConfig");
        auto createContext = (EglCreateContextFn)sym("eglCreateContext");
        auto createPbuffer =
            (EglCreatePbufferSurfaceFn)sym("eglCreatePbufferSurface");
        auto makeCurrent = (EglMakeCurrentFn)sym("eglMakeCurrent");
        auto eglGetError = (EglGetErrorFn)sym("eglGetError");
        auto getProc = (EglGetProcAddressFn)sym("eglGetProcAddress");
        if (!getDisplay || !initialize || !bindApi || !chooseConfig ||
            !createContext || !makeCurrent || !eglGetError) {
            logPrintf("[muse-voice] WARNING: libEGL is missing entry "
                      "points; falling back to SetOverlayRaw.\n");
            return false;
        }
        // Surfaceless Mesa display first: the app has no window and
        // may run without DISPLAY/WAYLAND_DISPLAY in the VR session.
        constexpr unsigned int kPlatformSurfacelessMesa = 0x31DD;
        auto getPlatformDisplay = (EglGetPlatformDisplayFn)sym(
            "eglGetPlatformDisplay");
        if (!getPlatformDisplay && getProc)
            getPlatformDisplay = (EglGetPlatformDisplayFn)getProc(
                "eglGetPlatformDisplayEXT");
        if (getPlatformDisplay)
            display = getPlatformDisplay(kPlatformSurfacelessMesa,
                                         nullptr, nullptr);
        if (!display) display = getDisplay(nullptr);
        int32_t major = 0, minor = 0;
        if (!display || !initialize(display, &major, &minor)) {
            logPrintf("[muse-voice] WARNING: eglInitialize failed "
                      "(0x%x); falling back to SetOverlayRaw.\n",
                      (unsigned)eglGetError());
            return false;
        }
        constexpr unsigned int kOpenGlEsApi = 0x30A0;
        if (!bindApi(kOpenGlEsApi)) {
            logPrintf("[muse-voice] WARNING: eglBindAPI(ES) failed "
                      "(0x%x); falling back to SetOverlayRaw.\n",
                      (unsigned)eglGetError());
            return false;
        }
        // EGL_SURFACE_TYPE / EGL_RENDERABLE_TYPE / EGL_NONE.
        const int32_t configAttribs[] = {0x3033, 0x0001 /*PBUFFER*/,
                                         0x3040, 0x0004 /*ES2*/,
                                         0x3038};
        void* config = nullptr;
        int32_t numConfigs = 0;
        if (!chooseConfig(display, configAttribs, &config, 1,
                          &numConfigs) ||
            numConfigs < 1) {
            const int32_t anyAttribs[] = {0x3040, 0x0004, 0x3038};
            if (!chooseConfig(display, anyAttribs, &config, 1,
                              &numConfigs) ||
                numConfigs < 1) {
                logPrintf("[muse-voice] WARNING: eglChooseConfig "
                          "failed (0x%x); falling back to "
                          "SetOverlayRaw.\n",
                          (unsigned)eglGetError());
                return false;
            }
        }
        // EGL_CONTEXT_CLIENT_VERSION = 2, EGL_NONE.
        const int32_t contextAttribs[] = {0x3098, 2, 0x3038};
        context = createContext(display, config, nullptr,
                                contextAttribs);
        if (!context) {
            logPrintf("[muse-voice] WARNING: eglCreateContext failed "
                      "(0x%x); falling back to SetOverlayRaw.\n",
                      (unsigned)eglGetError());
            return false;
        }
        if (!makeCurrent(display, nullptr, nullptr, context)) {
            // No EGL_KHR_surfaceless_context: use a 1x1 pbuffer.
            void* surface = nullptr;
            if (createPbuffer) {
                // EGL_WIDTH / EGL_HEIGHT / EGL_NONE.
                const int32_t pbufferAttribs[] = {0x3057, 1, 0x3056, 1,
                                                  0x3038};
                surface = createPbuffer(display, config,
                                        pbufferAttribs);
            }
            if (!surface ||
                !makeCurrent(display, surface, surface, context)) {
                logPrintf("[muse-voice] WARNING: eglMakeCurrent "
                          "failed (0x%x); falling back to "
                          "SetOverlayRaw.\n",
                          (unsigned)eglGetError());
                return false;
            }
        }
        void* gles = dlopen("libGLESv2.so.2", RTLD_NOW | RTLD_LOCAL);
        if (!gles) gles = dlopen("libGLESv2.so", RTLD_NOW | RTLD_LOCAL);
        auto glSym = [&](const char* name) -> void* {
            void* fn = gles ? dlsym(gles, name) : nullptr;
            if (!fn && getProc) fn = getProc(name);
            return fn;
        };
        genTextures = (GlGenTexturesFn)glSym("glGenTextures");
        deleteTextures = (GlDeleteTexturesFn)glSym("glDeleteTextures");
        bindTexture = (GlBindTextureFn)glSym("glBindTexture");
        texParameteri = (GlTexParameteriFn)glSym("glTexParameteri");
        texImage2D = (GlTexImage2DFn)glSym("glTexImage2D");
        texSubImage2D = (GlTexSubImage2DFn)glSym("glTexSubImage2D");
        finish = (GlFinishFn)glSym("glFinish");
        getError = (GlGetErrorFn)glSym("glGetError");
        if (!genTextures || !bindTexture || !texParameteri ||
            !texImage2D || !texSubImage2D || !finish || !getError) {
            logPrintf("[muse-voice] WARNING: GLES2 entry points "
                      "missing; falling back to SetOverlayRaw.\n");
            return false;
        }
        auto getString = (GlGetStringFn)glSym("glGetString");
        const unsigned char* renderer =
            getString ? getString(0x1F01 /*GL_RENDERER*/) : nullptr;
        logPrintf("[muse-voice] EGL/GLES2 surfaceless context ready "
                  "(EGL %d.%d, renderer: %s)\n",
                  major, minor,
                  renderer ? (const char*)renderer : "(unknown)");
        ok = true;
        return true;
    }
};

struct GlPanelTexture {
    uint32_t texture = 0;
    uint32_t width = 0, height = 0;
    // Row-flipped copy of the frame being uploaded (see upload()).
    std::vector<uint8_t> flipScratch;

    ~GlPanelTexture() {
        GlContext& gl = GlContext::instance();
        if (texture && gl.ok && gl.deleteTextures)
            gl.deleteTextures(1, &texture);
    }
    bool allocate(uint32_t w, uint32_t h) {
        GlContext& gl = GlContext::instance();
        constexpr unsigned int kTexture2D = 0x0DE1;
        constexpr unsigned int kRgba = 0x1908;
        constexpr unsigned int kUnsignedByte = 0x1401;
        gl.bindTexture(kTexture2D, texture);
        gl.texParameteri(kTexture2D, 0x2801 /*MIN_FILTER*/,
                         0x2601 /*LINEAR*/);
        gl.texParameteri(kTexture2D, 0x2800 /*MAG_FILTER*/,
                         0x2601 /*LINEAR*/);
        gl.texParameteri(kTexture2D, 0x2802 /*WRAP_S*/,
                         0x812F /*CLAMP_TO_EDGE*/);
        gl.texParameteri(kTexture2D, 0x2803 /*WRAP_T*/,
                         0x812F /*CLAMP_TO_EDGE*/);
        // Storage only; upload() flips the rows (see there for
        // why TextureType_OpenGL differs from SetOverlayRaw and
        // the D3D11 path here).
        gl.texImage2D(kTexture2D, 0, (int32_t)kRgba, (int32_t)w,
                      (int32_t)h, 0, kRgba, kUnsignedByte, nullptr);
        unsigned int err = gl.getError();
        if (err != 0) {
            logPrintf("[muse-voice] WARNING: glTexImage2D %ux%u "
                      "failed (0x%x); falling back to "
                      "SetOverlayRaw.\n",
                      w, h, err);
            return false;
        }
        width = w;
        height = h;
        return true;
    }
    bool init(uint32_t w, uint32_t h) {
        GlContext& gl = GlContext::instance();
        if (!gl.init()) return false;
        gl.genTextures(1, &texture);
        if (!texture) return false;
        if (!allocate(w, h)) {
            if (gl.deleteTextures) gl.deleteTextures(1, &texture);
            texture = 0;
            return false;
        }
        return true;
    }
    // Same texture name, new storage (chat-log popup size change;
    // settings change only, never per frame -- mirrors the D3D11
    // resize).
    bool resize(uint32_t w, uint32_t h) {
        if (!texture) return false;
        if (w == width && h == height) return true;
        return allocate(w, h);
    }
    // Overwrite the texture contents in place (same allocation, so
    // the compositor never sees the texture go away). glFinish
    // makes the upload visible before the name is re-submitted.
    //
    // Rows are flipped on the way in (b9 device report: panel,
    // dashboard and chat log all upside down on the standalone
    // build). The renderers pack rows top-first, which is what
    // SetOverlayRaw and the D3D11 shared-handle path expect, but
    // SteamVR samples a TextureType_OpenGL texture with the
    // OpenGL convention -- v=0 at the bottom, first row in memory
    // is the bottom row -- so a top-first upload displays
    // vertically flipped. Flipping here, rather than via
    // SetOverlayTextureBounds (vMin=1, vMax=0), keeps overlay
    // bounds at their defaults: input is untouched (the own
    // laser raycast is geometric, dashboard mouse events are
    // already y-flipped at the handler), and the SetOverlayRaw
    // fallback needs no bounds reset when the GL path fails
    // mid-run. The copy goes through a reused scratch buffer;
    // presents already copy the whole frame.
    //
    // Channel order is NOT swapped. b10 briefly pre-swapped R
    // and B on the theory that SteamVR's Linux GL import treats
    // the texture as BGRA, but the b10 device report refuted
    // that directly: red and blue were completely exchanged
    // (blue/teal parts looked yellow), which is exactly what
    // an R/B exchange does to this palette, while the flip
    // alone fixed the orientation. So the framebuffer's RGBA
    // byte order (canvas.hpp Color{r,g,b,a}) declared as
    // GL_RGBA was already correct, matching SetOverlayRaw and
    // the D3D11 R8G8B8A8 texture.
    //
    // Colour values are converted sRGB -> linear in the same
    // pass as the row flip, and the texture is declared
    // ColorSpace_Linear (see vrTexture below and
    // muse_voice/color_space.hpp for the full story). Short
    // version: the framebuffer holds display-ready sRGB
    // values, which look correct on Windows (D3D11 UNORM +
    // ColorSpace_Auto), but on this Linux GL import path both
    // Auto (b11) and an explicit Gamma declaration (b12)
    // still rendered much brighter / washed-out than Windows
    // on device -- double gamma, i.e. the declaration is not
    // honoured here and the values are treated as linear
    // regardless. So the pixels are made actually linear;
    // whatever linear -> display conversion SteamVR applies
    // then lands back on the intended palette. The
    // SetOverlayRaw fallback converts the same way (see
    // uploadRawLinear in runOverlay), so both Linux paths
    // present identically; Windows uploads unchanged.
    bool upload(const uint8_t* rgba, uint32_t w) {
        GlContext& gl = GlContext::instance();
        constexpr unsigned int kTexture2D = 0x0DE1;
        constexpr unsigned int kRgba = 0x1908;
        constexpr unsigned int kUnsignedByte = 0x1401;
        const size_t rowBytes = (size_t)w * 4;
        flipScratch.resize(rowBytes * height);
        for (uint32_t row = 0; row < height; ++row) {
            const uint8_t* src = rgba + (size_t)row * rowBytes;
            uint8_t* dst = flipScratch.data() +
                           (size_t)(height - 1 - row) * rowBytes;
            // Row flip + sRGB -> linear in one pass (alpha
            // passes through; see color_space.hpp).
            convertRgbaSrgbToLinear(src, dst, w);
        }
        gl.bindTexture(kTexture2D, texture);
        gl.texSubImage2D(kTexture2D, 0, 0, 0, (int32_t)w,
                         (int32_t)height, kRgba, kUnsignedByte,
                         flipScratch.data());
        gl.finish();
        // A failed upload must not be submitted as if it were the
        // new frame: the caller falls back to SetOverlayRaw for
        // this frame instead of leaving a stale texture up.
        return gl.getError() == 0;
    }
    vr::Texture_t vrTexture() const {
        vr::Texture_t tex{};
        tex.handle = (void*)(uintptr_t)texture;
        tex.eType = vr::TextureType_OpenGL;
        // Pixels were converted to linear in upload(); declare
        // exactly that. See the long comment in upload() above
        // (b11/b12 washed-out reports).
        tex.eColorSpace = vr::ColorSpace_Linear;
        return tex;
    }
};
using GpuPanelTexture = GlPanelTexture;
#endif  // MUSE_VOICE_HAVE_EGL_GL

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

    // Colour-space handling for every overlay surface.
    // The framebuffer palette is display-ready sRGB-encoded
    // values. On Windows they are uploaded unchanged (D3D11
    // R8G8B8A8_UNORM + ColorSpace_Auto already looks correct).
    // On Linux/SteamOS both Auto (b11) and an explicit Gamma
    // declaration (b12) still rendered much brighter /
    // washed-out than Windows on device -- the double-gamma
    // signature of sRGB values being treated as linear, i.e.
    // the declaration is not honoured on the Linux import
    // paths. So Linux uploads convert pixels sRGB -> linear
    // (muse_voice/color_space.hpp) and declare
    // ColorSpace_Linear: the GL path converts in
    // GlPanelTexture::upload, every SetOverlayRaw upload
    // converts through uploadRawLinear below. If this still
    // looks wrong on device (too dark = conversion overshot
    // because SteamVR was in fact honouring Gamma on some
    // path), the tunable is srgbChannelToLinear in
    // color_space.hpp.
    auto declareLinearColorSpace = [](vr::VROverlayHandle_t handle) {
#ifndef _WIN32
        if (handle != vr::k_ulOverlayHandleInvalid)
            vr::VROverlay()->SetOverlayTextureColorSpace(
                handle, vr::ColorSpace_Linear);
#else
        (void)handle;
#endif
    };
    // SetOverlayRaw with the Linux sRGB -> linear conversion
    // applied (scratch buffer reused across calls; presents
    // are frame-gated and the small raw overlays upload once).
    // On Windows this is a plain SetOverlayRaw of the original
    // pixels, byte-for-byte the previous behaviour.
    std::vector<uint8_t> linearScratch;
    auto uploadRawLinear = [&](vr::VROverlayHandle_t handle,
                               const uint8_t* data, int w, int h) {
#ifndef _WIN32
        declareLinearColorSpace(handle);
        linearScratch.resize((size_t)w * (size_t)h * 4);
        convertRgbaSrgbToLinear(data, linearScratch.data(),
                                (size_t)w * (size_t)h);
        return vr::VROverlay()->SetOverlayRaw(
            handle, linearScratch.data(), w, h, 4);
#else
        return vr::VROverlay()->SetOverlayRaw(handle, (void*)data,
                                              w, h, 4);
#endif
    };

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
        // a49: this process starting is the update-success
        // confirmation, so now the previous update's
        // leftovers (downloaded zip, staged tree,
        // .update-old rollback copies) can go. Only known
        // app-created naming patterns are removed; a staged
        // update newer than this version is kept.
        {
            std::vector<std::string> removed;
            int n = cleanupUpdateArtifacts(
                installDir, MUSE_VOICE_VERSION_LABEL, &removed);
            if (n > 0) {
                std::string list;
                for (const std::string& r : removed) {
                    if (!list.empty()) list += ", ";
                    list += r;
                }
                logPrintf("[muse-voice][update] cleaned up "
                          "%d update leftover(s): %s\n",
                          n, list.c_str());
            }
        }
        app.updater.init(app.cfg.update, MUSE_VOICE_VERSION_LABEL, installDir);
        if (app.updater.enabled() && app.cfg.update.checkOnStart)
            app.updater.checkAsync();
    }

    // a47: SteamVR Input actions only (legacy polling was
    // removed, along with its manifest variant).
    logPrintf("[muse-voice] button input: SteamVR Input "
                "actions\n");

    // Register app manifest (lets SteamVR show bindings when app
    // is off). a20 changed the app_key, so bindings/auto-launch
    // from a19 and earlier do not carry over (one-time reset).
    std::string vrmanifest =
        findAsset(exeDir, manifestRelPath());
    if (!vrmanifest.empty()) {
        // Canonical absolute path: findAsset only makes the
        // path absolute, so symlink / ".." components could
        // remain. SteamVR persists this path and compares
        // registrations by it, so hand it the resolved form.
        std::error_code cec;
        fs::path canon = fs::canonical(vrmanifest, cec);
        if (!cec) vrmanifest = canon.string();
    }
    if (!vrmanifest.empty() && vr::VRApplications()) {
        // b7: SteamVR keeps the first manifest registered
        // for an app_key; when a newer copy runs from a
        // different folder (versioned install dirs), plain
        // AddApplicationManifest does not move the stored
        // binary path, so auto-launch kept starting the
        // old version. Read what SteamVR has stored, and
        // when its binary path is not this install, drop
        // the stale registration and re-add ours. The
        // auto-launch flag lives against the app_key, so
        // preserve it across the re-registration.
        auto readProp = [](vr::EVRApplicationProperty which,
                           char* buf, size_t len) {
            vr::EVRApplicationError err =
                vr::VRApplicationError_None;
            buf[0] = '\0';
            vr::VRApplications()->GetApplicationPropertyString(
                steamVrAppKey(), which, buf, (uint32_t)len,
                &err);
            return err;
        };
        char storedBinary[1024] = "";
        char storedWorkDir[1024] = "";
        readProp(vr::VRApplicationProperty_BinaryPath_String,
                 storedBinary, sizeof(storedBinary));
        readProp(vr::VRApplicationProperty_WorkingDirectory_String,
                 storedWorkDir, sizeof(storedWorkDir));
        bool autoLaunchBefore =
            vr::VRApplications()->GetApplicationAutoLaunch(
                steamVrAppKey());
        // This install's binary, as SteamVR would store it:
        // the manifest lives in assets/, binary_path is
        // ../<exe>. Compare case-insensitively on Windows
        // paths by normalising separators and case.
        auto normalise = [](std::string p) {
            for (char& ch : p) {
                if (ch == '\\') ch = '/';
                ch = (char)std::tolower((unsigned char)ch);
            }
            while (p.size() > 1 && p.back() == '/')
                p.pop_back();
            return p;
        };
        std::string manifestDir =
            vrmanifest.substr(0, vrmanifest.find_last_of("/\\"));
        std::string installDirOfManifest =
            manifestDir.substr(0, manifestDir.find_last_of("/\\"));
        std::string expectedBinary = normalise(
            installDirOfManifest + "/" +
#ifdef _WIN32
            "steamvr-voice-interface-for-muse.exe"
#else
            "steamvr-voice-interface-for-muse"
#endif
        );
        std::string stored = normalise(storedBinary);
        bool stale = !stored.empty() &&
                     stored != expectedBinary &&
                     normalise(storedWorkDir) !=
                         normalise(installDirOfManifest);
        if (stale) {
            // RemoveApplicationManifest takes the manifest
            // path SteamVR registered; we only know the
            // stored binary/working dir, so reconstruct the
            // old manifest path from the working directory
            // (install dir) when present, else from the
            // binary's folder.
            std::string oldDir = storedWorkDir[0]
                                     ? std::string(storedWorkDir)
                                     : std::string(storedBinary)
                                           .substr(0, std::string(
                                                          storedBinary)
                                                          .find_last_of(
                                                              "/\\"));
            std::string oldManifest =
                oldDir + "/" + manifestRelPath();
            auto re = vr::VRApplications()
                          ->RemoveApplicationManifest(
                              oldManifest.c_str());
            logPrintf("[muse-voice] stale manifest "
                      "registration: stored binary=%s "
                      "workDir=%s; RemoveApplicationManifest"
                      "(%s) -> %d\n",
                      storedBinary, storedWorkDir,
                      oldManifest.c_str(), (int)re);
        }
        // Register, then verify SteamVR actually knows the
        // app. On the Steam Frame standalone (SteamOS) the
        // permanent add reported success yet the app stayed
        // unknown (installed=0, identify=104): it never
        // appeared in the dashboard launch list and
        // auto-launch could not work. The permanent add only
        // guarantees the manifest path is persisted for
        // future app-list builds ("list to load when
        // building the list of installed applications"); a
        // temporary add loads it into this session. So: add
        // permanently, and if the app is still unknown, add
        // temporarily as well. If it is STILL unknown, retry
        // once with remove + re-add so a half-registered
        // entry cannot wedge it, logging every step.
        auto addManifest = [&](bool temporary) {
            auto e = vr::VRApplications()->AddApplicationManifest(
                vrmanifest.c_str(), temporary);
            logPrintf("[muse-voice] AddApplicationManifest(%s, "
                      "temporary=%d) -> %d\n",
                      vrmanifest.c_str(), temporary ? 1 : 0, (int)e);
            return e;
        };
        auto appKnown = []() {
            return vr::VRApplications()->IsApplicationInstalled(
                steamVrAppKey());
        };
        bool registrationReplaced = stale;
        addManifest(false);
        bool installed = appKnown();
        if (!installed) {
            logPrintf("[muse-voice] application not known after "
                      "permanent manifest add; adding "
                      "temporarily for this session\n");
            addManifest(true);
            installed = appKnown();
        }
        if (!installed) {
            logPrintf("[muse-voice] application still not known; "
                      "retrying once with remove + re-add\n");
            auto re = vr::VRApplications()
                          ->RemoveApplicationManifest(
                              vrmanifest.c_str());
            logPrintf("[muse-voice] RemoveApplicationManifest(%s) "
                      "-> %d\n",
                      vrmanifest.c_str(), (int)re);
            registrationReplaced = true;
            addManifest(false);
            installed = appKnown();
            if (!installed) {
                addManifest(true);
                installed = appKnown();
            }
        }
        if (registrationReplaced && autoLaunchBefore && installed) {
            auto ae = vr::VRApplications()
                          ->SetApplicationAutoLaunch(
                              steamVrAppKey(), true);
            logPrintf("[muse-voice] auto-launch flag restored "
                      "after re-registration (err=%d)\n",
                      (int)ae);
        }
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
        installed = appKnown();
        // Log everything SteamVR stored for the app, so a
        // registration that silently did not take (unknown
        // app, wrong binary, internal/hidden flags) is
        // visible in muse-voice.log from one run.
        char prop[512] = "";
        vr::EVRApplicationError perr = vr::VRApplicationError_None;
        vr::VRApplications()->GetApplicationPropertyString(
            steamVrAppKey(),
            vr::VRApplicationProperty_ActionManifestURL_String, prop,
            sizeof(prop), &perr);
        char nowBinary[1024] = "";
        char nowWorkDir[1024] = "";
        char nowName[256] = "";
        char nowSource[256] = "";
        char nowLaunchType[256] = "";
        char nowImagePath[1024] = "";
        readProp(vr::VRApplicationProperty_BinaryPath_String,
                 nowBinary, sizeof(nowBinary));
        readProp(vr::VRApplicationProperty_WorkingDirectory_String,
                 nowWorkDir, sizeof(nowWorkDir));
        readProp(vr::VRApplicationProperty_Name_String, nowName,
                 sizeof(nowName));
        readProp(vr::VRApplicationProperty_Source_String, nowSource,
                 sizeof(nowSource));
        readProp(vr::VRApplicationProperty_LaunchType_String,
                 nowLaunchType, sizeof(nowLaunchType));
        // Dashboard/library tile artwork: log what SteamVR
        // stored for image_path so a blank tile can be told
        // apart from a dashboard-side rendering problem
        // (e.g. streamed/headset-side dashboards that never
        // fetch external-app artwork).
        readProp(vr::VRApplicationProperty_ImagePath_String,
                 nowImagePath, sizeof(nowImagePath));
        vr::EVRApplicationError berr = vr::VRApplicationError_None;
        bool isDashboard = vr::VRApplications()
                               ->GetApplicationPropertyBool(
                                   steamVrAppKey(),
                                   vr::VRApplicationProperty_IsDashboardOverlay_Bool,
                                   &berr);
        bool isHidden = vr::VRApplications()
                            ->GetApplicationPropertyBool(
                                steamVrAppKey(),
                                vr::VRApplicationProperty_IsHidden_Bool,
                                &berr);
        bool isInternal = vr::VRApplications()
                              ->GetApplicationPropertyBool(
                                  steamVrAppKey(),
                                  vr::VRApplicationProperty_IsInternal_Bool,
                                  &berr);
        logPrintf("[muse-voice] application %s installed=%d "
                    "identify=%d name=%s source=%s launchType=%s "
                    "dashboardOverlay=%d hidden=%d internal=%d "
                    "actionManifest=%s (err=%d) "
                    "binary=%s workDir=%s imagePath=%s "
                    "autoLaunch=%d\n",
                    steamVrAppKey(), installed ? 1 : 0, (int)ie,
                    nowName[0] ? nowName : "(none)",
                    nowSource[0] ? nowSource : "(none)",
                    nowLaunchType[0] ? nowLaunchType : "(none)",
                    isDashboard ? 1 : 0, isHidden ? 1 : 0,
                    isInternal ? 1 : 0,
                    prop[0] ? prop : "(none)", (int)perr,
                    nowBinary[0] ? nowBinary : "(none)",
                    nowWorkDir[0] ? nowWorkDir : "(none)",
                    nowImagePath[0] ? nowImagePath : "(none)",
                    vr::VRApplications()
                            ->GetApplicationAutoLaunch(
                                steamVrAppKey())
                        ? 1
                        : 0);
        if (!installed)
            logPrintf("[muse-voice] WARNING: SteamVR does not "
                      "know this application after manifest "
                      "registration; it will not appear in the "
                      "dashboard launch list and auto-launch "
                      "cannot work. Manifest: %s\n",
                      vrmanifest.c_str());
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
    vr::VRActionHandle_t actGrab = vr::k_ulInvalidActionHandle;
    vr::VRActionHandle_t actReset = vr::k_ulInvalidActionHandle;
    vr::VRActionHandle_t actDistance = vr::k_ulInvalidActionHandle;
    // a40: own-laser click inputs (triggers; pointer_grip is a
    // legacy optional action kept for manual bindings).
    vr::VRActionHandle_t actPointerClick = vr::k_ulInvalidActionHandle;
    vr::VRActionHandle_t actPointerGrip = vr::k_ulInvalidActionHandle;
    // a48: expand all collapsed chat entries (HMD follow).
    vr::VRActionHandle_t actExpandChat = vr::k_ulInvalidActionHandle;
    // a6: ACTION SET at normal priority (0) is the default again.
    // Same-priority action sets in different apps both execute, so
    // the game keeps its buttons without the overlay-global band
    // (which needed the developer setting and stole bound buttons).
    // What actually gated input on the laser in a1-a5 was the wrist
    // panel's MakeOverlaysInteractiveIfVisible flag (see below), not
    // the priority. a47: this is the only button-input mode.
    std::string actions = findAsset(exeDir, "assets/input/actions.json");
    if (!actions.empty() && vr::VRInput()) {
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
        vr::VRInput()->GetActionHandle(
            "/actions/muse_voice/in/expand_chat_log",
            &actExpandChat);
    } else {
        logPrintf("[muse-voice] WARNING: actions.json not found; controller "
                    "buttons disabled, panel clicks still work.\n");
    }
    // a47: global overlay input is fixed off from this
    // app's side: the setting is only read (so an ON state
    // can be noted in the log), never written. The action
    // sets run at normal / priority-100 bands, which do not
    // need the overlay-global developer setting.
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
            "that use the overlay-global priority band. This app "
            "never changes the setting; turn it OFF in SteamVR "
            "settings if you do not need it.\n");

    vr::VROverlayHandle_t overlay = vr::k_ulOverlayHandleInvalid;
    auto oerr = vr::VROverlay()->CreateOverlay(
        "com.namekotuki.steamvr-voice-interface-for-muse.panel", appName(), &overlay);
    if (oerr != vr::VROverlayError_None) {
        logPrintf("[muse-voice] CreateOverlay failed: %d\n", (int)oerr);
        vr::VR_Shutdown();
        return 1;
    }
    declareLinearColorSpace(overlay);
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
    // a47: it is never requested at all -- the app's own
    // laser pointer (always on) handles panel clicks, so
    // buttons and the game are untouched.
    vr::VROverlay()->SetOverlayFlag(
        overlay, vr::VROverlayFlags_MakeOverlaysInteractiveIfVisible,
        false);
    vr::VROverlay()->SetOverlayInputMethod(
        overlay, vr::VROverlayInputMethod_None);

    // Texture presentation (v0.2.2): persistent GPU textures updated
    // in place -- D3D11 shared handles on Windows, OpenGL textures
    // via surfaceless EGL on Linux/SteamOS. SetOverlayRaw only as a
    // fallback (GPU setup failed); it blinks briefly on content
    // change, which is exactly the bug this avoids, so log clearly
    // which path is active. The wrist panel and the dashboard panel
    // each get their own texture. (Until this EGL path existed the
    // standalone build always took the fallback, and the dashboard
    // blinked on every laser hover -- b8 device report.)
#ifdef MUSE_VOICE_HAVE_GPU_TEXTURE
    GpuPanelTexture gpuTexture;
    bool useGpuTexture = gpuTexture.init(Panel::kWidth, Panel::kHeight);
    GpuPanelTexture dashGpuTexture;
    bool useDashGpuTexture =
        dashGpuTexture.init(DashboardPanel::kWidth, DashboardPanel::kHeight);
    if (!useGpuTexture || !useDashGpuTexture)
        logPrintf("[muse-voice] WARNING: GPU texture unavailable; falling "
                    "back to SetOverlayRaw (hover highlights suppressed "
                    "so the surface does not blink on laser touch).\n");
#else
    bool useGpuTexture = false;
    bool useDashGpuTexture = false;
#endif
    // Returns whether SteamVR accepted the frame. Callers feed
    // this into SurfacePresentGate: a rejected/dropped present
    // must be retried, because render() has already made the new
    // pixels the frame gate's baseline -- ignoring the result
    // (the old behaviour) froze the surface on the previous
    // texture while input kept working underneath (b8 report).
    // Failures are logged on the first occurrence and then at
    // most once per 100 consecutive failures, so a persistently
    // failing compositor cannot flood the log at present rate.
    int presentFailStreak = 0;
    auto present = [&](const char* surface,
                       vr::VROverlayHandle_t handle,
                       const uint8_t* data, int w, int h,
                       bool& useGpu
#ifdef MUSE_VOICE_HAVE_GPU_TEXTURE
                       ,
                       GpuPanelTexture& gpu
#endif
                       ) -> bool {
#ifdef MUSE_VOICE_HAVE_GPU_TEXTURE
        if (useGpu) {
            if (gpu.upload(data, (uint32_t)w)) {
                vr::Texture_t tex = gpu.vrTexture();
                auto e =
                    vr::VROverlay()->SetOverlayTexture(handle, &tex);
                if (e == vr::VROverlayError_None) {
                    presentFailStreak = 0;
                    return true;
                }
                logPrintf("[muse-voice] WARNING: SetOverlayTexture "
                            "(%s) failed (%d); falling back to "
                            "SetOverlayRaw.\n",
                            surface, (int)e);
            } else {
                logPrintf("[muse-voice] WARNING: GPU texture upload "
                            "(%s) failed; falling back to "
                            "SetOverlayRaw.\n",
                            surface);
            }
            useGpu = false;
        }
#else
        (void)useGpu;
#endif
        // Fallback presents the same surface the GL path
        // would have, so it converts + declares Linear the
        // same way (uploadRawLinear also re-declares, in case
        // a previous SetOverlayTexture reset the overlay's
        // colour space). No conversion on Windows.
        auto e = uploadRawLinear(handle, data, w, h);
        if (e == vr::VROverlayError_None) {
            presentFailStreak = 0;
            return true;
        }
        if (presentFailStreak % 100 == 0)
            logPrintf("[muse-voice] WARNING: SetOverlayRaw (%s) "
                        "failed (%d); will retry the same frame.\n",
                        surface, (int)e);
        ++presentFailStreak;
        return false;
    };
    SurfacePresentGate panelGate;
    auto presentPanel = [&]() -> bool {
        return present("panel", overlay, app.panel.data(),
                       Panel::kWidth, Panel::kHeight, useGpuTexture
#ifdef MUSE_VOICE_HAVE_GPU_TEXTURE
                       ,
                       gpuTexture
#endif
        );
    };
    // Upload the first frame before showing, so the panel never
    // appears blank.
    {
        PanelView v = app.view();
        if (!hoverHighlightEnabled(useGpuTexture))
            v.hover = PanelButton::None;
        app.panel.render(v);
    }
    panelGate.presented(presentPanel());
    app.dirty = panelGate.forcePresent;
    logPrintf("[muse-voice] panel texture path: %s\n",
                useGpuTexture
#ifdef MUSE_VOICE_HAVE_D3D11
                    ? "D3D11 shared handle (in-place updates)"
#else
                    ? "OpenGL texture via EGL (in-place updates, "
                      "sRGB->linear, ColorSpace_Linear)"
#endif
                    : "SetOverlayRaw (fallback)");
    app.chatPopups.setEnabled(app.cfg.chatLogEnabled);
    app.chatPopups.setSeconds(app.cfg.chatLogSeconds);
    app.chatPopups.setKeepExpanded(app.cfg.chatLogKeepExpanded);
    app.chatPopups.setMaxVisible(app.cfg.chatLogMaxVisible);
    logPrintf("[muse-voice] chat log popup: %s, %d sec/entry, "
                "max %d, keep-expanded %s, font %s, popup %s\n",
                app.cfg.chatLogEnabled ? "ON" : "OFF",
                app.cfg.chatLogSeconds, app.cfg.chatLogMaxVisible,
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
            declareLinearColorSpace(chatOverlay);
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
                    app.cfg.chatLogPopupSize,
                    app.cfg.chatLogMaxVisible)};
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
#ifdef MUSE_VOICE_HAVE_GPU_TEXTURE
    GpuPanelTexture chatGpuTexture;
    bool useChatGpuTexture = chatGpuTexture.init(
        chatPopupTextureWidth(app.cfg.chatLogPopupSize),
        chatPopupTextureHeight(app.cfg.chatLogPopupSize,
                               app.cfg.chatLogMaxVisible));
#else
    bool useChatGpuTexture = false;
#endif
    auto presentChat = [&]() -> bool {
        if (chatOverlay == vr::k_ulOverlayHandleInvalid) return true;
        int cw = app.chatPanel.width();
        int ch = app.chatPanel.height();
#ifdef MUSE_VOICE_HAVE_GPU_TEXTURE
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
        return present("chatlog", chatOverlay, app.chatPanel.data(),
                       cw, ch, useChatGpuTexture
#ifdef MUSE_VOICE_HAVE_GPU_TEXTURE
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
        // b3: popup height follows the max-visible choice,
        // so the strip bottom stays anchored above the panel
        // and grows upward.
        float texH = (float)chatPopupTextureHeight(
            app.cfg.chatLogPopupSize, app.cfg.chatLogMaxVisible);
        float texW = (float)chatPopupTextureWidth(
            app.cfg.chatLogPopupSize);
        t.position = {0.0f,
                      pw * (float)Panel::kHeight /
                              (2.0f * (float)Panel::kWidth) +
                          cw * texH / (2.0f * texW) + 0.012f,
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
            declareLinearColorSpace(handle);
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
            uploadRawLinear(laserOverlay, beam.data(), kBeamW,
                            kBeamH);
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
            uploadRawLinear(cursorOverlay, dot.data(), kDot, kDot);
            vr::VROverlay()->SetOverlayWidthInMeters(cursorOverlay,
                                                     0.016f);
        }
        logPrintf("[muse-voice] own laser pointer: always ON "
                    "(a47) angle pitch=%+.0f yaw=%+.0f\n",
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
    SurfacePresentGate dashGate;
    auto presentDashboard = [&]() -> bool {
        if (dashOverlay == vr::k_ulOverlayHandleInvalid) return true;
        return present("dashboard", dashOverlay, app.dashboard.data(),
                       DashboardPanel::kWidth, DashboardPanel::kHeight,
                       useDashGpuTexture
#ifdef MUSE_VOICE_HAVE_GPU_TEXTURE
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
            declareLinearColorSpace(dashOverlay);
            declareLinearColorSpace(dashThumb);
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
            auto thumbErr = uploadRawLinear(
                dashThumb, thumb.data(),
                DashboardPanel::kThumbSize,
                DashboardPanel::kThumbSize);
            if (thumbErr != vr::VROverlayError_None)
                logPrintf("[muse-voice] WARNING: dashboard "
                          "tab icon upload failed (%d)\n",
                          (int)thumbErr);
            {
                DashboardView v = app.dashboardView();
                if (!hoverHighlightEnabled(useDashGpuTexture))
                    v.hover = DashboardButton::None;
                app.dashboard.render(v);
            }
            dashGate.presented(presentDashboard());
            app.dashDirty = dashGate.forcePresent;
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

    // Mutable: the dashboard can switch the follow target
    // live (a47: left / right controller or HMD). `role` is
    // the followed hand (last hand while following the HMD);
    // the pointer is always the other hand.
    vr::ETrackedControllerRole role =
        (app.cfg.hand == "right") ? vr::TrackedControllerRole_RightHand
                                  : vr::TrackedControllerRole_LeftHand;
    vr::ETrackedControllerRole pointerRole =
        (app.cfg.hand == "right") ? vr::TrackedControllerRole_LeftHand
                                  : vr::TrackedControllerRole_RightHand;
    vr::TrackedDeviceIndex_t device = vr::k_unTrackedDeviceIndexInvalid;
    vr::TrackedDeviceIndex_t pointerDevice =
        vr::k_unTrackedDeviceIndexInvalid;
    // a48: separated chat-log follow device.
    vr::TrackedDeviceIndex_t chatDevice =
        vr::k_unTrackedDeviceIndexInvalid;
    bool prevTalk = false;
    auto appStart = std::chrono::steady_clock::now();
    // a49: seconds since start, the chat-log clock, for the
    // position-adjustment preview triggers below.
    auto nowSecOf = [&]() {
        return std::chrono::duration<double>(
                   std::chrono::steady_clock::now() - appStart)
            .count();
    };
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

    // Panel follows the configured target (hand or HMD);
    // grabbing / position rows adjust its offset relative to
    // that target. Start from the saved offset if any (hand
    // and HMD offsets are stored separately, a47).
    app.placement = PanelPlacement(
        defaultFollowOffset(app.cfg, app.cfg.followTarget));
    if (app.cfg.followTarget == "hmd" && app.cfg.hasSavedHmdOffset) {
        app.placement.setOffset(app.cfg.savedHmdOffset);
        logPrintf("[muse-voice] restored saved HMD offset\n");
    } else if (app.cfg.followTarget != "hmd" &&
               app.cfg.hasSavedOffset) {
        app.placement.setOffset(app.cfg.savedOffset);
        logPrintf("[muse-voice] restored saved wrist offset\n");
    }
    logPrintf("[muse-voice] overlay window follows: %s\n",
                app.cfg.followTarget.c_str());
    // a48: separated chat-log placement (own saved offset).
    app.chatPlacement = PanelPlacement(defaultChatFollowOffset(
        app.cfg, app.cfg.chatLogFollowTarget));
    if (app.cfg.chatLogFollowTarget == "hmd" &&
        app.cfg.hasSavedChatHmdOffset)
        app.chatPlacement.setOffset(app.cfg.savedChatHmdOffset);
    else if (app.cfg.chatLogFollowTarget != "hmd" &&
             app.cfg.hasSavedChatOffset)
        app.chatPlacement.setOffset(app.cfg.savedChatOffset);
    logPrintf("[muse-voice] chat log: %s%s\n",
                app.cfg.chatLogDocked ? "docked to panel"
                                      : "separated, follows ",
                app.cfg.chatLogDocked
                    ? ""
                    : app.cfg.chatLogFollowTarget.c_str());
    app.dirty = true;  // view may differ now placement is known
    Transform lastWristPose;  // for endGrab if the pose drops out
    bool haveWristPose = false;
    bool placementDirty = true;  // (re)apply transform to the overlay
    // a47: SteamVR laser-mouse mode is never requested (own
    // laser only), so the a6/a31 interactive latch is gone.
    bool aimingAtChat = false;  // for the 10 s diag dump
    bool chatForceRedraw = false;       // a26: arrow hover/toggle
    bool chatPresentRetry = false;      // last chat present failed
    // a40 own-laser state, recomputed every frame in the loop.
    bool ownAimingPanel = false;  // ray hits the wrist panel
    bool ownAimingChat = false;   // ray hits a chat bubble
    bool ownNearPanel = false;    // ray near panel/chat: beam shown
    RayPanelHit ownPanelHit, ownChatHit;
    int ownChatHitX = 0, ownChatHitY = 0;  // strip pixels
    PointerActionGate pointerGate;  // click vs grab, kept separate
    bool laserShown = false, cursorShown = false;
    // Mouse = started by a click press on the grab bar;
    // GrabAction = started by the grab-only action (grip).
    // Releases only end the grab they started.
    enum class GrabSource { None, Mouse, GrabAction };
    GrabSource grabSource = GrabSource::None;
    GrabSource chatGrabSource = GrabSource::None;  // a48
    // b5: delayed follow state (separated log) and the
    // hand whose ray currently aims at the chat strip
    // (either hand; see the laser block).
    LaggedTransform chatLag;
    // When the delayed-follow target was last sampled.
    // The spring integrates over the real interval between
    // samples, not the loop-top dt: the work before the
    // sample point varies (device check, placement), and
    // integrating with a dt that does not match the sample
    // spacing makes the per-frame step uneven.
    std::chrono::steady_clock::time_point lastChatLagSample;
    bool haveChatLagSample = false;
    // HMD refresh rate, refreshed in the 1 s device check;
    // paces the loop and the pose prediction while delayed
    // follow is driving the strip (see placement.hpp).
    double displayHz = 0.0;
    vr::TrackedDeviceIndex_t laserDevice =
        vr::k_unTrackedDeviceIndexInvalid;
    vr::TrackedDeviceIndex_t chatLaserDevice =
        vr::k_unTrackedDeviceIndexInvalid;
    vr::TrackedDeviceIndex_t chatGrabDevice =
        vr::k_unTrackedDeviceIndexInvalid;
    Transform lastChatPose;
    bool haveChatPose = false;
    vr::TrackedDeviceIndex_t grabDevice = vr::k_unTrackedDeviceIndexInvalid;

    auto saveOffset = [&]() {
        bool hmd = app.cfg.followTarget == "hmd";
        // Keep the in-memory saved copy in sync so switching
        // follow target back and forth restores each offset.
        if (hmd) {
            app.cfg.savedHmdOffset = app.placement.offset();
            app.cfg.hasSavedHmdOffset = true;
        } else {
            app.cfg.savedOffset = app.placement.offset();
            app.cfg.hasSavedOffset = true;
        }
        if (saveOffsetToConfig(configPath, app.placement.offset(),
                               hmd))
            logPrintf("[muse-voice] %s offset saved to %s\n",
                        hmd ? "HMD" : "wrist", configPath.c_str());
        else
            logPrintf("[muse-voice] WARNING: could not save offset "
                        "to %s\n",
                        configPath.c_str());
    };
    auto saveChatOffset = [&]() {
        bool hmd = app.cfg.chatLogFollowTarget == "hmd";
        if (hmd) {
            app.cfg.savedChatHmdOffset = app.chatPlacement.offset();
            app.cfg.hasSavedChatHmdOffset = true;
        } else {
            app.cfg.savedChatOffset = app.chatPlacement.offset();
            app.cfg.hasSavedChatOffset = true;
        }
        if (saveChatOffsetToConfig(
                configPath, app.chatPlacement.offset(), hmd))
            logPrintf("[muse-voice] chat log %s offset saved\n",
                        hmd ? "HMD" : "wrist");
        else
            logPrintf("[muse-voice] WARNING: could not save "
                        "chat log offset\n");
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
    // b3: one volume path for -/+ buttons and bar drags.
    // Bar values snap to the 5% step (laser-friendly);
    // button steps stay exact. commit=false during a drag
    // applies live without rewriting the config file per
    // mouse move; release commits (log + save).
    auto applyCallVolume = [&](int percent, bool commit,
                               bool snap) {
        int vol = clampCallVolumePercent(percent);
        if (snap)
            vol = clampCallVolumePercent(
                ((vol + kCallVolumeStep / 2) / kCallVolumeStep) *
                kCallVolumeStep);
        if (vol != app.cfg.callVolumePercent) {
            app.cfg.callVolumePercent = vol;
            if (app.adapter) app.adapter->setCallVolume(vol);
            app.dashDirty = true;
        }
        if (commit) {
            logPrintf("[muse-voice] call volume: %d%%\n",
                      app.cfg.callVolumePercent);
            saveSettings();
        }
    };
    bool volumeDragging = false;  // b3 dashboard bar drag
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
        // a47: no direct panel operation while HMD-following.
        if (app.cfg.followTarget == "hmd") return;
        if (app.placement.grabbing() ||
            app.chatPlacement.grabbing())
            return;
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

    // b4: the stored separated offset is the strip centre
    // at the 3-entry height; the applied centre shifts up
    // by half the extra height at 5/8 entries, so the
    // bottom edge stays put and the log grows upward.
    // Position rows edit the stored (3-entry) centre;
    // grab drops convert back to it (endChatGrab).
    auto separatedChatOffsetApplied = [&]() {
        float base = chatStripHeightMeters(
            app.cfg.panelWidthMeters, app.cfg.chatLogPopupSize, 3);
        float cur = chatStripHeightMeters(
            app.cfg.panelWidthMeters, app.cfg.chatLogPopupSize,
            app.cfg.chatLogMaxVisible);
        return chatBottomAnchoredOffset(
            app.chatPlacement.offset(), base, cur);
    };
    // a48: separated chat strip absolute transform.
    // b5: targetChatTransform is where the strip belongs;
    // currentChatTransform is where it is displayed,
    // easing after the target while delayed follow is on
    // (separated only; docked stays rigid with the panel,
    // grabbing stays rigid with the hand).
    auto targetChatTransform = [&](float predictedSeconds = 0.0f) {
        if (app.cfg.chatLogDocked)
            return currentPanelTransform() * chatLocalOffset();
        if (app.chatPlacement.grabbing())
            return app.chatPlacement.grabTransform();
        Transform pose;
        if (devicePose(chatDevice, pose, predictedSeconds)) {
            lastChatPose = pose;
            haveChatPose = true;
            return pose * separatedChatOffsetApplied();
        }
        Transform fallback;
        fallback.position = {0.0f, 1.55f, -0.8f};
        return fallback;
    };
    auto chatLagActive = [&]() {
        return app.cfg.chatLogLagFollow &&
               !app.cfg.chatLogDocked &&
               !app.chatPlacement.grabbing();
    };
    // b17: delayed-follow pacing diagnostics (see
    // LagPacingStats). Aggregated over 10 s windows and
    // logged as one line while delayed follow is on and
    // the strip is shown; reset whenever it is not, so a
    // window never mixes paced and unpaced frames.
    LagPacingStats lagStats;
    auto lagStatsSince = std::chrono::steady_clock::now();
    auto lagPrevLoopTop = lagStatsSince;
    uint64_t lagPrevFrameCounter = 0;
    bool lagHaveFrameCounter = false;
    struct LagSectionTimer {
        LagPacingStats& stats;
        LagPacingSection section;
        bool active;
        std::chrono::steady_clock::time_point t0;
        LagSectionTimer(LagPacingStats& st, LagPacingSection sec,
                        bool on)
            : stats(st), section(sec), active(on),
              t0(std::chrono::steady_clock::now()) {}
        ~LagSectionTimer() {
            if (!active) return;
            stats.addSection(
                section,
                std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - t0)
                    .count());
        }
    };
    auto lagTimingOn = [&]() {
        return chatShown && chatLagActive();
    };
    auto currentChatTransform = [&]() {
        if (chatLagActive() && chatLag.initialized())
            return chatLag.current();
        return targetChatTransform();
    };
    auto beginChatGrab = [&](vr::TrackedDeviceIndex_t pointerIdx,
                             GrabSource source = GrabSource::Mouse) {
        if (app.cfg.chatLogDocked ||
            app.cfg.chatLogFollowTarget == "hmd" ||
            app.chatPlacement.grabbing() ||
            app.placement.grabbing())
            return;
        Transform pointer;
        if (!devicePose(pointerIdx, pointer)) return;
        app.chatPlacement.beginGrab(pointer,
                                    currentChatTransform());
        chatLag.snap(currentChatTransform());
        app.showChatPositionPreview(nowSecOf());  // a49
        chatGrabSource = source;
        chatGrabDevice = pointerIdx;
        chatForceRedraw = true;
        logPrintf("[muse-voice] chat log grab started\n");
    };
    auto endChatGrab = [&](GrabSource source = GrabSource::Mouse) {
        if (!app.chatPlacement.grabbing() ||
            chatGrabSource != source)
            return;
        Transform wrist;
        if (devicePose(chatDevice, wrist)) {
            lastChatPose = wrist;
            haveChatPose = true;
        } else if (haveChatPose) {
            wrist = lastChatPose;
        } else {
            app.chatPlacement.cancelGrab();
            chatGrabSource = GrabSource::None;
            placementDirty = true;
            chatForceRedraw = true;
            return;
        }
        Transform off = app.chatPlacement.endGrab(wrist);
        // b4: store the 3-entry-baseline centre (see
        // separatedChatOffsetApplied), not the dropped
        // centre at the current entry count.
        off = chatBottomAnchoredOffset(
            off,
            chatStripHeightMeters(app.cfg.panelWidthMeters,
                                  app.cfg.chatLogPopupSize,
                                  app.cfg.chatLogMaxVisible),
            chatStripHeightMeters(app.cfg.panelWidthMeters,
                                  app.cfg.chatLogPopupSize, 3));
        app.chatPlacement.setOffset(off);
        // a49: keep the test bubbles up a few seconds after
        // the drop so the settled position can be judged.
        app.showChatPositionPreview(nowSecOf());
        chatGrabSource = GrabSource::None;
        chatGrabDevice = vr::k_unTrackedDeviceIndexInvalid;
        placementDirty = true;
        app.dashDirty = true;
        chatForceRedraw = true;
        chatLag.snap(targetChatTransform());
        saveChatOffset();
        logPrintf("[muse-voice] chat log grab ended: offset "
                    "(%.2f, %.2f, %.2f) m\n",
                    off.position.x, off.position.y,
                    off.position.z);
    };
    auto resetChatPlacement = [&](bool showPreview = true) {
        app.chatPlacement.resetToDefault();
        // b4: desktop adjustments do not raise the preview.
        if (showPreview)
            app.showChatPositionPreview(nowSecOf());  // a49
        chatGrabSource = GrabSource::None;
        placementDirty = true;
        app.dashDirty = true;
        chatForceRedraw = true;
        saveChatOffset();
        logPrintf("[muse-voice] chat log offset reset\n");
    };

    // a40/a47: panel/chat click handling for the own laser
    // (grab bar drag, talk hold, chat expand arrow). Disabled
    // while HMD-following: the panel moves with the head, so
    // direct laser operation is off (settings still work).
    auto panelPointerDown = [&](int x, int y,
                                vr::TrackedDeviceIndex_t idx) {
        if (app.cfg.followTarget == "hmd") return;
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
        endChatGrab();  // a48
        if (app.panelTalkHeld) {
            app.panelTalkHeld = false;
            app.dispatch(UiEvent::TalkReleased);
        }
    };
    // Grab-only press (right grip by default): starts a grab when
    // the laser is on a grab bar, and does nothing anywhere else.
    // It never presses panel buttons or chat arrows -- that is the
    // trigger click's job. The grabbable area is exactly the grab
    // bars, as before this split.
    auto grabPointerDown = [&](vr::TrackedDeviceIndex_t idx,
                               double nowSec) {
        if (ownAimingPanel) {
            if (app.cfg.followTarget == "hmd") return;
            int x = (int)(ownPanelHit.u * Panel::kWidth);
            int y = (int)(ownPanelHit.v * Panel::kHeight);
            if (Panel::hitTest(x, y) == PanelButton::GrabBar) {
                if (idx == vr::k_unTrackedDeviceIndexInvalid)
                    idx = pointerDevice;
                beginGrab(idx, GrabSource::GrabAction);
            }
            return;
        }
        if (ownAimingChat) {
            bool chatHmd = app.cfg.chatLogDocked
                               ? app.cfg.followTarget == "hmd"
                               : app.cfg.chatLogFollowTarget == "hmd";
            if (chatHmd) return;
            ChatPopupView cv = app.chatView(nowSec);
            if (ChatPopupPanel::hitTestGrabBar(cv, ownChatHitX,
                                               ownChatHitY))
                beginChatGrab(chatLaserDevice,
                              GrabSource::GrabAction);
        }
    };
    auto chatPointerDown = [&](int x, int y, double nowSec,
                               vr::TrackedDeviceIndex_t idx) {
        // a48: direct operation follows the chat strip's own
        // target: docked inherits the panel's, separated
        // HMD-following has none (use the expand button),
        // separated hand-following can grab + expand even
        // while the panel itself follows the HMD.
        bool chatHmd = app.cfg.chatLogDocked
                           ? app.cfg.followTarget == "hmd"
                           : app.cfg.chatLogFollowTarget == "hmd";
        if (chatHmd) return;
        ChatPopupView cv = app.chatView(nowSec);
        if (ChatPopupPanel::hitTestGrabBar(cv, x, y)) {
            beginChatGrab(idx);  // b5: the aiming hand
            return;
        }
        // b1: preview bubbles are not live entries; their
        // arrow folds/unfolds the long preview entry itself.
        if (app.chatPreviewActive(nowSec)) {
            if (ChatPopupPanel::hitTestArrow(cv, x, y) >= 0) {
                app.chatPreviewExpanded =
                    !app.chatPreviewExpanded;
                logPrintf("[muse-voice] chat log preview %s\n",
                          app.chatPreviewExpanded
                              ? "expanded to full text"
                              : "collapsed to 3 lines");
                chatForceRedraw = true;
            }
            return;
        }
        int hit = ChatPopupPanel::hitTestArrow(cv, x, y);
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
    auto handleDashboardButton = [&](DashboardButton btn,
                                     bool fromDesktop = false) {
        // b4: fromDesktop only gates the chat-log preview
        // (desktop operations never raise it in VR).
        switch (btn) {
            case DashboardButton::ToggleConversation:
                app.dispatch(UiEvent::ToggleConversation);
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
            case DashboardButton::BrowserFirefox:
                break;  // b7: no longer offered, never hit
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
            case DashboardButton::FollowLeft:
            case DashboardButton::FollowRight:
            case DashboardButton::FollowHmd: {
                std::string target =
                    btn == DashboardButton::FollowLeft
                        ? "left"
                        : btn == DashboardButton::FollowRight
                              ? "right"
                              : "hmd";
                if (target != app.cfg.followTarget) {
                    // Save the current offset under the old
                    // target, then restore the new target's.
                    saveOffset();
                    app.cfg.followTarget = target;
                    if (target != "hmd") app.cfg.hand = target;
                    role = app.cfg.hand == "right"
                               ? vr::TrackedControllerRole_RightHand
                               : vr::TrackedControllerRole_LeftHand;
                    pointerRole =
                        app.cfg.hand == "right"
                            ? vr::TrackedControllerRole_LeftHand
                            : vr::TrackedControllerRole_RightHand;
                    device = vr::k_unTrackedDeviceIndexInvalid;
                    pointerDevice =
                        vr::k_unTrackedDeviceIndexInvalid;
                    lastDeviceCheck =
                        std::chrono::steady_clock::now() -
                        std::chrono::seconds(2);
                    app.placement.setDefaultOffset(
                        defaultFollowOffset(app.cfg, target));
                    if (target == "hmd" &&
                        app.cfg.hasSavedHmdOffset)
                        app.placement.setOffset(
                            app.cfg.savedHmdOffset);
                    else if (target != "hmd" &&
                             app.cfg.hasSavedOffset)
                        app.placement.setOffset(app.cfg.savedOffset);
                    else
                        app.placement.setOffset(
                            defaultFollowOffset(app.cfg, target));
                    pointerGate.reset();
                    app.panelLookGate.reset(true);
                    app.hover.clear();
                    app.chatHoverEntry = -1;
                    placementDirty = true;
                    app.dirty = true;
                    logPrintf(
                        "[muse-voice] overlay window follows: %s\n",
                        target.c_str());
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
                // b4: master setting only; the main loop
                // applies it together with the
                // hide-when-not-looking gate.
                app.wristVisible = !app.wristVisible;
                app.panelLookGate.reset(true);
                logPrintf("[muse-voice] wrist panel %s\n",
                            app.wristVisible ? "shown"
                                             : "hidden");
                saveSettings();
                break;
            // b4: hide-when-not-looking (hand following
            // only in the UI; harmless if reached otherwise).
            case DashboardButton::TogglePanelHideNotLooking:
                app.cfg.panelHideWhenNotLooking =
                    !app.cfg.panelHideWhenNotLooking;
                app.panelLookGate.reset(true);
                logPrintf("[muse-voice] hide panel when not "
                          "looking: %s (sensitivity %d%%)\n",
                          app.cfg.panelHideWhenNotLooking
                              ? "ON"
                              : "OFF",
                          app.cfg.panelLookSensitivity);
                saveSettings();
                break;
            case DashboardButton::PanelLookSensitivityDown:
            case DashboardButton::PanelLookSensitivityUp: {
                int dir =
                    btn ==
                            DashboardButton::
                                PanelLookSensitivityUp
                        ? kPanelLookSensitivityStep
                        : -kPanelLookSensitivityStep;
                app.cfg.panelLookSensitivity =
                    clampPanelLookSensitivity(
                        app.cfg.panelLookSensitivity + dir);
                logPrintf("[muse-voice] panel view "
                          "sensitivity: %d%%\n",
                          app.cfg.panelLookSensitivity);
                saveSettings();
                break;
            }
            case DashboardButton::RefetchAvatar: {
                // b4: immediate avatar rescan/re-fetch at
                // the current stage; also re-arm the
                // live-frame icon recovery for this call.
                bool queued =
                    app.adapter &&
                    app.adapter->requestAvatarRefetch();
                app.liveIconRecoveryRearm = true;
                if (queued && app.cfg.browser.detectAvatar) {
                    app.avatarRefetchPending = true;
                    app.avatarRefetchSawFetching = false;
                    app.avatarRefetchSince = nowSecOf();
                }
                app.dashDirty = true;
                logPrintf("[muse-voice] avatar re-fetch "
                          "requested from settings (%s)\n",
                          queued ? "queued"
                                 : "no web adapter");
                break;
            }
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
                    // Close the dedicated-profile browser
                    // before relaunching: left alive it
                    // outlives this process (detached on
                    // purpose for normal quits) and, before
                    // the lock fd got O_CLOEXEC, kept the
                    // single-instance lock so the new version
                    // could not start at all (b14 report).
                    // Exact-profile match only; the login
                    // profile itself is untouched, and the
                    // new copy launches a fresh browser.
                    ResolvedBrowser rb =
                        resolveBrowser(app.cfg.browser);
                    terminateBrowsersForProfiles(
                        {rb.profileDir,
                         browserRecoveryProfileDir(rb)});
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
                    // Next external-browser launch gets the
                    // new --lang; an already-running browser
                    // keeps its UI language until restarted
                    // (we do not kill it for this).
                    if (app.adapter)
                        app.adapter->setUiLanguage(
                            languageCode(lang));
                    logPrintf("[muse-voice] UI language: %s "
                                "(external browser UI follows "
                                "at its next launch)\n",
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
            case DashboardButton::VolumeDown:
            case DashboardButton::VolumeUp: {
                int dir = btn == DashboardButton::VolumeUp
                              ? kCallVolumeStep
                              : -kCallVolumeStep;
                applyCallVolume(app.cfg.callVolumePercent + dir,
                                true, false);
                break;
            }
            case DashboardButton::VolumeBar:
                // b3: handled by the surfaces' drag paths,
                // never as a plain button press.
                break;
            case DashboardButton::ChatMaxVisible3:
            case DashboardButton::ChatMaxVisible5:
            case DashboardButton::ChatMaxVisible8: {
                int count =
                    btn == DashboardButton::ChatMaxVisible8
                        ? 8
                        : btn == DashboardButton::ChatMaxVisible5
                              ? 5
                              : 3;
                if (count != app.cfg.chatLogMaxVisible) {
                    app.cfg.chatLogMaxVisible = count;
                    app.chatPopups.setMaxVisible(count);
                    placementDirty = true;  // strip height
                    chatForceRedraw = true;
                    logPrintf("[muse-voice] chat log max "
                              "visible: %d\n",
                              count);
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
            case DashboardButton::TabDisplayInput:
            case DashboardButton::TabChatLog:
            case DashboardButton::TabBrowser:
            case DashboardButton::TabOther: {
                SettingsTab tab =
                    btn == DashboardButton::TabDisplayInput
                        ? SettingsTab::DisplayInput
                        : btn == DashboardButton::TabChatLog
                              ? SettingsTab::ChatLog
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
            // a47: panel position adjustment rows.
            case DashboardButton::OffsetXDown:
            case DashboardButton::OffsetXUp:
            case DashboardButton::OffsetYDown:
            case DashboardButton::OffsetYUp:
            case DashboardButton::OffsetZDown:
            case DashboardButton::OffsetZUp:
            case DashboardButton::OffsetPitchDown:
            case DashboardButton::OffsetPitchUp:
            case DashboardButton::OffsetYawDown:
            case DashboardButton::OffsetYawUp:
            case DashboardButton::OffsetRollDown:
            case DashboardButton::OffsetRollUp: {
                if (app.placement.grabbing()) break;
                int axis = (btn == DashboardButton::OffsetXDown ||
                            btn == DashboardButton::OffsetXUp)
                               ? 0
                           : (btn == DashboardButton::OffsetYDown ||
                              btn == DashboardButton::OffsetYUp)
                               ? 1
                           : (btn == DashboardButton::OffsetZDown ||
                              btn == DashboardButton::OffsetZUp)
                               ? 2
                           : (btn == DashboardButton::OffsetPitchDown ||
                              btn == DashboardButton::OffsetPitchUp)
                               ? 3
                           : (btn == DashboardButton::OffsetYawDown ||
                              btn == DashboardButton::OffsetYawUp)
                               ? 4
                               : 5;
                int dir = (btn == DashboardButton::OffsetXUp ||
                           btn == DashboardButton::OffsetYUp ||
                           btn == DashboardButton::OffsetZUp ||
                           btn == DashboardButton::OffsetPitchUp ||
                           btn == DashboardButton::OffsetYawUp ||
                           btn == DashboardButton::OffsetRollUp)
                              ? 1
                              : -1;
                Transform off = app.placement.offset();
                adjustPanelOffset(off, axis, dir);
                app.placement.setOffset(off);
                placementDirty = true;
                Vec3 euler = panelOffsetEulerDegrees(off.rotation);
                logPrintf("[muse-voice] panel offset (%s): "
                            "pos=(%+.2f,%+.2f,%+.2f) m "
                            "pitch=%+.0f yaw=%+.0f roll=%+.0f\n",
                            app.cfg.followTarget.c_str(),
                            off.position.x, off.position.y,
                            off.position.z, (double)euler.x,
                            (double)euler.y, (double)euler.z);
                saveOffset();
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
            // a48: full exit from settings (Other tab). Same
            // path as tray Exit: the main loop shuts SteamVR
            // down and returns, ending the task. Hiding the
            // desktop window alone never exited (a47 report).
            case DashboardButton::QuitApp:
                app.quitRequested = true;
                logPrintf("[muse-voice] quit requested from "
                            "settings (Other tab)\n");
                break;
            // a48: chat-log placement.
            case DashboardButton::ChatDocked:
            case DashboardButton::ChatSeparated: {
                bool docked =
                    btn == DashboardButton::ChatDocked;
                if (docked != app.cfg.chatLogDocked) {
                    app.cfg.chatLogDocked = docked;
                    placementDirty = true;
                    chatForceRedraw = true;
                    if (!fromDesktop)
                        app.showChatPositionPreview(nowSecOf());
                    logPrintf("[muse-voice] chat log: %s\n",
                                docked ? "docked to panel"
                                       : "separated");
                    saveSettings();
                }
                break;
            }
            case DashboardButton::ChatFollowLeft:
            case DashboardButton::ChatFollowRight:
            case DashboardButton::ChatFollowHmd: {
                std::string target =
                    btn == DashboardButton::ChatFollowLeft
                        ? "left"
                        : btn == DashboardButton::ChatFollowRight
                              ? "right"
                              : "hmd";
                if (target != app.cfg.chatLogFollowTarget) {
                    saveChatOffset();  // under the old target
                    app.cfg.chatLogFollowTarget = target;
                    app.chatPlacement.setDefaultOffset(
                        defaultChatFollowOffset(app.cfg, target));
                    if (target == "hmd" &&
                        app.cfg.hasSavedChatHmdOffset)
                        app.chatPlacement.setOffset(
                            app.cfg.savedChatHmdOffset);
                    else if (target != "hmd" &&
                             app.cfg.hasSavedChatOffset)
                        app.chatPlacement.setOffset(
                            app.cfg.savedChatOffset);
                    else
                        app.chatPlacement.setOffset(
                            defaultChatFollowOffset(app.cfg,
                                                    target));
                    chatDevice =
                        vr::k_unTrackedDeviceIndexInvalid;
                    lastDeviceCheck =
                        std::chrono::steady_clock::now() -
                        std::chrono::seconds(2);
                    placementDirty = true;
                    chatForceRedraw = true;
                    if (!fromDesktop)
                        app.showChatPositionPreview(nowSecOf());
                    logPrintf("[muse-voice] chat log follows: "
                                "%s\n",
                                target.c_str());
                    saveSettings();
                }
                break;
            }
            case DashboardButton::ToggleChatAvatar:
                app.cfg.chatLogShowAvatar =
                    !app.cfg.chatLogShowAvatar;
                chatForceRedraw = true;
                logPrintf("[muse-voice] avatar beside chat log: "
                            "%s\n",
                            app.cfg.chatLogShowAvatar ? "ON"
                                                      : "OFF");
                saveSettings();
                break;
            case DashboardButton::ToggleChatLagFollow:
                app.cfg.chatLogLagFollow =
                    !app.cfg.chatLogLagFollow;
                placementDirty = true;  // rigid <-> lagged
                logPrintf("[muse-voice] chat log lag follow: "
                            "%s (speed %d%%)\n",
                            app.cfg.chatLogLagFollow ? "ON"
                                                     : "OFF",
                            app.cfg.chatLogLagSpeed);
                saveSettings();
                break;
            case DashboardButton::ChatLagSpeedDown:
            case DashboardButton::ChatLagSpeedUp: {
                int d = btn == DashboardButton::ChatLagSpeedUp
                            ? kChatLagSpeedStep
                            : -kChatLagSpeedStep;
                app.cfg.chatLogLagSpeed = clampChatLagSpeed(
                    app.cfg.chatLogLagSpeed + d);
                logPrintf("[muse-voice] chat log lag speed: "
                            "%d%%\n",
                            app.cfg.chatLogLagSpeed);
                saveSettings();
                break;
            }
            case DashboardButton::ChatOffsetXDown:
            case DashboardButton::ChatOffsetXUp:
            case DashboardButton::ChatOffsetYDown:
            case DashboardButton::ChatOffsetYUp:
            case DashboardButton::ChatOffsetZDown:
            case DashboardButton::ChatOffsetZUp:
            case DashboardButton::ChatOffsetPitchDown:
            case DashboardButton::ChatOffsetPitchUp:
            case DashboardButton::ChatOffsetYawDown:
            case DashboardButton::ChatOffsetYawUp:
            case DashboardButton::ChatOffsetRollDown:
            case DashboardButton::ChatOffsetRollUp: {
                if (app.chatPlacement.grabbing()) break;
                int axis =
                    (btn == DashboardButton::ChatOffsetXDown ||
                     btn == DashboardButton::ChatOffsetXUp)
                        ? 0
                    : (btn == DashboardButton::ChatOffsetYDown ||
                       btn == DashboardButton::ChatOffsetYUp)
                        ? 1
                    : (btn == DashboardButton::ChatOffsetZDown ||
                       btn == DashboardButton::ChatOffsetZUp)
                        ? 2
                    : (btn ==
                           DashboardButton::ChatOffsetPitchDown ||
                       btn == DashboardButton::ChatOffsetPitchUp)
                        ? 3
                    : (btn == DashboardButton::ChatOffsetYawDown ||
                       btn == DashboardButton::ChatOffsetYawUp)
                        ? 4
                        : 5;
                int dir =
                    (btn == DashboardButton::ChatOffsetXUp ||
                     btn == DashboardButton::ChatOffsetYUp ||
                     btn == DashboardButton::ChatOffsetZUp ||
                     btn == DashboardButton::ChatOffsetPitchUp ||
                     btn == DashboardButton::ChatOffsetYawUp ||
                     btn == DashboardButton::ChatOffsetRollUp)
                        ? 1
                        : -1;
                Transform off = app.chatPlacement.offset();
                adjustPanelOffset(off, axis, dir);
                app.chatPlacement.setOffset(off);
                placementDirty = true;
                // a49/b4: preview test bubbles on the real
                // strip while adjusting from VR (dashboard);
                // desktop adjustments stay out of the log.
                if (!fromDesktop)
                    app.showChatPositionPreview(nowSecOf());
                chatForceRedraw = true;
                Vec3 euler = panelOffsetEulerDegrees(off.rotation);
                logPrintf("[muse-voice] chat log offset (%s): "
                            "pos=(%+.2f,%+.2f,%+.2f) m "
                            "pitch=%+.0f yaw=%+.0f roll=%+.0f\n",
                            app.cfg.chatLogFollowTarget.c_str(),
                            off.position.x, off.position.y,
                            off.position.z, (double)euler.x,
                            (double)euler.y, (double)euler.z);
                saveChatOffset();
                break;
            }
            case DashboardButton::ResetChatPlacement:
                resetChatPlacement(!fromDesktop);
                break;
            case DashboardButton::None:
                break;
        }
        app.dashDirty = true;
    };
#ifdef _WIN32
    // Desktop settings window (a8, Windows PC only; the Steam
    // Frame standalone build has none).
    desktopWindow = std::make_unique<DesktopSettingsWindow>(
        [&]() {
            DashboardView v = app.dashboardView();
            v.desktopWindowVisible =
                desktopWindow && desktopWindow->visible();
            return v;
        },
        [&](DashboardButton btn) {
            handleDashboardButton(btn, true);
        },
        MUSE_VOICE_VERSION_LABEL,
        [&]() {
            app.quitRequested = true;
            logPrintf("[muse-voice] quit requested from tray\n");
        },
        [&](int percent, bool commit) {
            applyCallVolume(percent, commit, true);
        });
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

    logPrintf("[muse-voice] panel follows %s. Quit from the "
                "tray menu or by stopping SteamVR.\n",
                app.cfg.followTarget.c_str());
    logPrintf("[muse-voice] drag: point at the grip bar, hold trigger/grip, "
                "move, release.\n");
    while (true) {
        if (app.restartForUpdate || app.quitRequested) {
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


        // Apply the follow offset when it changes (grabbing
        // applies an absolute transform every frame further
        // below). Without the device, fall back to a fixed
        // debug spot.
        if (placementDirty && !app.placement.grabbing()) {
            placementDirty = false;
            if (device != vr::k_unTrackedDeviceIndexInvalid) {
                auto m = toVr(app.placement.offset());
                vr::VROverlay()->SetOverlayTransformTrackedDeviceRelative(
                    overlay, device, &m);
                if (chatOverlay != vr::k_ulOverlayHandleInvalid &&
                    !app.chatPlacement.grabbing()) {
                    if (app.cfg.chatLogDocked) {
                        auto cm = toVr(app.placement.offset() *
                                       chatLocalOffset());
                        vr::VROverlay()
                            ->SetOverlayTransformTrackedDeviceRelative(
                                chatOverlay, device, &cm);
                    } else if (chatDevice !=
                               vr::k_unTrackedDeviceIndexInvalid) {
                        auto cm =
                            toVr(separatedChatOffsetApplied());
                        vr::VROverlay()
                            ->SetOverlayTransformTrackedDeviceRelative(
                                chatOverlay, chatDevice, &cm);
                    }
                }
            } else {
                vr::HmdMatrix34_t m{};
                m.m[0][0] = 1; m.m[1][1] = 1; m.m[2][2] = 1;
                m.m[1][3] = 1.35f; m.m[2][3] = -0.8f;
                vr::VROverlay()->SetOverlayTransformAbsolute(
                    overlay, vr::TrackingUniverseStanding, &m);
                if (chatOverlay != vr::k_ulOverlayHandleInvalid &&
                    !app.chatPlacement.grabbing()) {
                    if (app.cfg.chatLogDocked) {
                        Transform fallback;
                        fallback.position = {0.0f, 1.35f, -0.8f};
                        auto cm =
                            toVr(fallback * chatLocalOffset());
                        vr::VROverlay()->SetOverlayTransformAbsolute(
                            chatOverlay,
                            vr::TrackingUniverseStanding, &cm);
                    } else if (chatDevice !=
                               vr::k_unTrackedDeviceIndexInvalid) {
                        auto cm =
                            toVr(separatedChatOffsetApplied());
                        vr::VROverlay()
                            ->SetOverlayTransformTrackedDeviceRelative(
                                chatOverlay, chatDevice, &cm);
                    }
                }
                logPrintf("[muse-voice] no controller; panel at fixed "
                            "fallback position\n");
            }
        }

        // b5: advance the chat log's delayed follow and
        // drive the separated strip by absolute transform
        // (overrides the relative placement above). When
        // off/docked/grabbing this just tracks the target
        // so re-enabling never glides from a stale pose.
        {
            // While easing, sample the follow pose predicted
            // to when this absolute transform is shown (the
            // next vsync): an unpredicted pose is already a
            // frame stale (the rigid relative placement gets
            // this prediction from SteamVR for free). The
            // prediction is aligned to the vsync phase at
            // the sample instant instead of a fixed full
            // period, so variable loop work before the sample
            // does not turn into over-prediction jitter.
            auto sampleNow = std::chrono::steady_clock::now();
            double lagDt = haveChatLagSample
                               ? std::chrono::duration<double>(
                                     sampleNow - lastChatLagSample)
                                     .count()
                               : (double)dt;
            lastChatLagSample = sampleNow;
            haveChatLagSample = true;
            float predictSeconds = 0.0f;
            if (chatLagActive()) {
                float sinceVsync = -1.0f;
                uint64_t frameCounter = 0;
                if (!vr::VRSystem()->GetTimeSinceLastVsync(
                        &sinceVsync, &frameCounter))
                    sinceVsync = -1.0f;
                predictSeconds =
                    (float)chatLagPosePredictionForPhaseSeconds(
                        (double)sinceVsync, displayHz);
            }
            Transform target =
                targetChatTransform(predictSeconds);
            if (chatLagActive()) {
                chatLag.update(target, lagDt,
                               app.cfg.chatLogLagSpeed, true);
                if (chatOverlay !=
                    vr::k_ulOverlayHandleInvalid) {
                    auto cm = toVr(chatLag.current());
                    vr::VROverlay()->SetOverlayTransformAbsolute(
                        chatOverlay,
                        vr::TrackingUniverseStanding, &cm);
                }
            } else {
                chatLag.snap(target);
            }
        }
        // b17: the 1 s device check runs *after* the
        // delayed-follow transform above, not before it.
        // It is a burst of OpenVR IPC calls; before the
        // transform it could push the sample late in the
        // display frame (or past the compositor deadline)
        // once a second -- a regular, periodic judder.
        // Device-index changes now take effect one frame
        // later, which is invisible next to that.
        // Track device indices (follow target + pointer hand).
        if (now - lastDeviceCheck > std::chrono::seconds(1)) {
            LagSectionTimer lagTimer(lagStats,
                LagPacingSection::DeviceCheck, lagTimingOn());
            lastDeviceCheck = now;
            auto idx = app.cfg.followTarget == "hmd"
                           ? vr::k_unTrackedDeviceIndex_Hmd
                           : vr::VRSystem()
                                 ->GetTrackedDeviceIndexForControllerRole(
                                     role);
            if (idx != device) {
                device = idx;
                placementDirty = true;
                logPrintf("[muse-voice] follow device (%s): %u\n",
                          app.cfg.followTarget.c_str(), device);
            }
            pointerDevice =
                vr::VRSystem()->GetTrackedDeviceIndexForControllerRole(
                    pointerRole);
            // a48: separated chat-log follow device.
            {
                auto cidx =
                    app.cfg.chatLogFollowTarget == "hmd"
                        ? vr::k_unTrackedDeviceIndex_Hmd
                        : vr::VRSystem()
                              ->GetTrackedDeviceIndexForControllerRole(
                                  app.cfg.chatLogFollowTarget ==
                                          "right"
                                      ? vr::TrackedControllerRole_RightHand
                                      : vr::TrackedControllerRole_LeftHand);
                if (cidx != chatDevice) {
                    chatDevice = cidx;
                    placementDirty = true;
                    logPrintf("[muse-voice] chat log device "
                                "(%s): %u\n",
                                app.cfg.chatLogFollowTarget.c_str(),
                                chatDevice);
                }
            }
            // Keep the log diagnostics current: the global-input
            // setting may be flipped in SteamVR settings while we
            // run. The controller family below is drawn (binding
            // explanation), so its change marks the dashboard
            // dirty directly; the diag fields themselves are
            // log-only and no longer force a redraw.
            refreshGlobalInput(false);
            {
                vr::ETrackedPropertyError err;
                float hz = vr::VRSystem()
                               ->GetFloatTrackedDeviceProperty(
                                   vr::k_unTrackedDeviceIndex_Hmd,
                                   vr::Prop_DisplayFrequency_Float,
                                   &err);
                if (err == vr::TrackedProp_Success && hz > 0 &&
                    hz != displayHz) {
                    displayHz = hz;
                    logPrintf("[muse-voice] display frequency: "
                              "%.1f Hz\n",
                              displayHz);
                }
            }
            {
                ControllerKind kindBefore = app.controllerKind;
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
                // Controller family for the binding
                // explanation (Display+Input tab).
                {
                    auto typeOf = [](vr::TrackedDeviceIndex_t idx) {
                        if (idx == vr::k_unTrackedDeviceIndexInvalid)
                            return std::string();
                        char buf[128] = {0};
                        vr::ETrackedPropertyError err;
                        uint32_t n =
                            vr::VRSystem()->GetStringTrackedDeviceProperty(
                                idx, vr::Prop_ControllerType_String,
                                buf, sizeof(buf), &err);
                        if (err != vr::TrackedProp_Success || n == 0)
                            return std::string();
                        return std::string(buf);
                    };
                    app.controllerKind =
                        chooseControllerKind(typeOf(li), typeOf(ri));
                }
                app.diag.inputAvailable =
                    vr::VRSystem()->IsInputAvailable();
                app.diag.scenePid =
                    vr::VRApplications()
                        ? (int)vr::VRApplications()
                              ->GetCurrentSceneProcessId()
                        : 0;
                if (app.controllerKind != kindBefore)
                    app.dashDirty = true;
            }
            if (haveInputEvent && app.diag.dashboardVisible) {
                app.diag.lastEventAgeSec =
                    (int)std::chrono::duration_cast<
                        std::chrono::seconds>(now - lastInputEventAt)
                        .count();
            }
        }


        // b4/b5: panel visibility = master setting, plus
        // the hide-when-not-looking gate while
        // hand-following, eased by PanelFade so it fades
        // in/out instead of popping (b5). Never hide
        // mid-operation: grabbing, laser aiming (previous
        // frame), holding talk on the panel, the
        // dashboard being open, or a docked chat preview
        // all force it shown. Missing poses fail open.
        // The master on/off toggle and HMD following snap
        // (no fade): the fade is the look gate's.
        {
            bool wantPanel = app.wristVisible;
            bool fadeGate = wantPanel &&
                            app.cfg.panelHideWhenNotLooking &&
                            app.cfg.followTarget != "hmd";
            float frontDeg = -1, gazeDeg = -1;
            if (fadeGate) {
                Transform hmdPose;
                bool haveHmd = devicePose(
                    vr::k_unTrackedDeviceIndex_Hmd, hmdPose);
                bool force =
                    app.diag.dashboardVisible ||
                    app.placement.grabbing() ||
                    app.panelTalkHeld || ownAimingPanel ||
                    (app.cfg.chatLogDocked &&
                     app.chatPreviewActive(nowSecOf())) ||
                    device == vr::k_unTrackedDeviceIndexInvalid ||
                    !haveHmd;
                Transform panelT = currentPanelTransform();
                if (haveHmd)
                    panelLookAngles(panelT, hmdPose, frontDeg,
                                    gazeDeg);
                wantPanel = app.panelLookGate.update(
                    panelT, hmdPose,
                    app.cfg.panelLookSensitivity, nowSecOf(),
                    force);
            } else {
                app.panelLookGate.reset(wantPanel);
            }
            if (wantPanel != app.panelWantShown) {
                app.panelWantShown = wantPanel;
                logPrintf("[muse-voice] panel %s "
                          "(hide-when-not-looking %s, "
                          "sensitivity %d%%, front %.0f deg, "
                          "gaze %.0f deg)\n",
                          wantPanel ? "showing" : "hiding",
                          app.cfg.panelHideWhenNotLooking
                              ? "ON"
                              : "OFF",
                          app.cfg.panelLookSensitivity,
                          (double)frontDeg, (double)gazeDeg);
            }
            float alpha = fadeGate
                              ? app.panelFade.update(wantPanel, dt)
                              : (app.panelFade.snap(wantPanel),
                                 app.panelFade.alpha());
            bool shown = alpha > 0.001f;
            if (shown != app.panelOverlayShown) {
                app.panelOverlayShown = shown;
                if (shown) {
                    vr::VROverlay()->ShowOverlay(overlay);
                    // Fresh copy for the compositor on show: an
                    // upload made while hidden may have been
                    // dropped, and the frame gate would call the
                    // current pixels "unchanged" (SurfacePresentGate).
                    panelGate.requestForce();
                    app.dirty = true;
                }
                else
                    vr::VROverlay()->HideOverlay(overlay);
            }
            if (shown) {
                vr::VROverlay()->SetOverlayAlpha(overlay, alpha);
                // Docked chat fades with the panel;
                // separated chat is independent (alpha 1,
                // restored in the chat block below).
                if (chatOverlay !=
                    vr::k_ulOverlayHandleInvalid)
                    vr::VROverlay()->SetOverlayAlpha(
                        chatOverlay,
                        app.cfg.chatLogDocked ? alpha * 0.97f
                                              : 0.97f);
            }
        }

        // a40/a47: own laser pointer, always on. The ray,
        // beam, cursor, hover and click are all computed
        // here; SteamVR laser-mouse mode is never requested
        // for the panel or chat strip, so the conversation
        // action set stays ACTIVE while aiming. While
        // HMD-following, direct panel operation is disabled:
        // no aiming, beam, hover or clicks on the panel
        // (controller actions and settings still work). a48:
        // the chat strip follows its own target for this:
        // docked inherits the panel's, separated hand-
        // following stays operable, separated HMD does not.
        {
            const bool hmdFollow = app.cfg.followTarget == "hmd";
            const bool chatHmd = app.cfg.chatLogDocked
                                     ? hmdFollow
                                     : app.cfg.chatLogFollowTarget ==
                                           "hmd";
            Transform pointerPose;
            bool havePointer = devicePose(pointerDevice, pointerPose);
            // a41: aim with the laser ray, not the raw
            // controller -Z (SteamVR's laser is pitched down
            // from the controller axis; default -40 degrees).
            Transform laserPose = laserPointerPose(
                pointerPose, app.cfg.laserPitchDegrees,
                app.cfg.laserYawDegrees);
            float pw = app.cfg.panelWidthMeters;
            float ph = pw * (float)Panel::kHeight / (float)Panel::kWidth;
            Transform panelT = currentPanelTransform();
            ownAimingPanel = false;
            ownAimingChat = false;
            ownNearPanel = false;
            laserDevice = pointerDevice;
            chatLaserDevice = pointerDevice;
            bool aiming = false;
            if (havePointer && app.panelOverlayShown &&
                !app.diag.dashboardVisible && !hmdFollow) {
                aiming = rayIntersectsPanel(laserPose, panelT, pw, ph,
                                            1.35f);
                ownAimingPanel = rayHitPanel(laserPose, panelT, pw, ph,
                                             1.0f, ownPanelHit);
                ownNearPanel = rayIntersectsPanel(laserPose, panelT,
                                                  pw, ph, 2.1f);
            }
            if (aiming != app.diag.aimingAtPanel) {
                app.diag.aimingAtPanel = aiming;
                app.dashDirty = true;
            }
            double nowSecLaser =
                std::chrono::duration<double>(now - appStart).count();
            // Chat strip aiming: only an actual bubble counts;
            // the transparent area above must not capture the
            // pointer. Wrist panel wins when both are hit.
            int chatHitX = 0, chatHitY = 0;
            Transform chatContentT;
            if (chatShown &&
                (app.panelOverlayShown ||
                 !app.cfg.chatLogDocked) &&
                !app.placement.grabbing() &&
                !app.chatPlacement.grabbing() &&
                !app.diag.dashboardVisible && !chatHmd &&
                chatOverlay != vr::k_ulOverlayHandleInvalid) {
                ChatPopupView cv = app.chatView(nowSecLaser);
                auto layout = chatPopupLayout(cv);
                // a48: content bounds cover bubbles plus the
                // grab bar / avatar column when separated, so
                // the bar is aimable even with no entries.
                int texW = chatPopupTextureWidth(
                    app.cfg.chatLogPopupSize);
                int texH = chatPopupTextureHeight(
                    app.cfg.chatLogPopupSize,
                    app.cfg.chatLogMaxVisible);
                int top = texH, bottomPx = 0;
                int leftPx = texW, rightPx = 0;
                for (const auto& b : layout) {
                    top = std::min(top, b.y);
                    bottomPx = std::max(bottomPx, b.y + b.h);
                    leftPx = std::min(leftPx, b.x);
                    rightPx = std::max(rightPx, b.x + b.w);
                }
                Panel::Rect grab =
                    ChatPopupPanel::grabBarRect(cv);
                if (grab.w > 0) {
                    top = std::min(top, grab.y);
                    bottomPx = std::max(bottomPx, grab.y + grab.h);
                    leftPx = std::min(leftPx, grab.x);
                    rightPx = std::max(rightPx, grab.x + grab.w);
                }
                if (cv.showAvatar && !layout.empty()) {
                    leftPx = std::min(leftPx, 16);
                    // b3: live rectangle is taller.
                    top = std::min(top, texH -
                                       (cv.avatarLive ? 260 : 160));
                    bottomPx = std::max(bottomPx, texH - 8);
                }
                if (bottomPx > top && rightPx > leftPx) {
                    float cw = chatWidthMeters();
                    float contentW =
                        cw * (float)(rightPx - leftPx) / (float)texW;
                    float chatContentH =
                        cw * (float)(bottomPx - top) / (float)texW;
                    float centreDx =
                        cw * (((float)leftPx + (float)rightPx) /
                                  2.0f -
                              (float)texW / 2.0f) /
                        (float)texW;
                    float centreDy =
                        cw * ((float)texH / 2.0f -
                              (float)(top + bottomPx) / 2.0f) /
                        (float)texW;
                    Transform chatT = currentChatTransform();
                    chatContentT = chatT;
                    chatContentT.position =
                        chatT.position +
                        chatT.rotation.rotate(
                            {centreDx, centreDy, 0.0f});
                    if (!ownAimingPanel) {
                        // b5: either hand may aim at the
                        // separated strip. Before, only the
                        // panel's opposite hand had a ray,
                        // so with the panel on the left hand
                        // and the log on the right, the left
                        // hand could not operate the log at
                        // all (and vice versa). The panel
                        // itself still takes only the
                        // opposite hand. Docked, the strip
                        // is beside the panel and the primary
                        // ray already reaches it; evaluating
                        // both is harmless there.
                        auto li = vr::VRSystem()
                            ->GetTrackedDeviceIndexForControllerRole(
                                vr::TrackedControllerRole_LeftHand);
                        auto ri = vr::VRSystem()
                            ->GetTrackedDeviceIndexForControllerRole(
                                vr::TrackedControllerRole_RightHand);
                        // Candidate order: the panel's
                        // pointer hand first, then left,
                        // then right (deduplicated). Both
                        // hands are always evaluated, even
                        // if the pointer hand is invalid or
                        // role-less, so a left-hand log is
                        // reachable from the right hand and
                        // vice versa. selectChatLaser also
                        // marks an actual hit as "near":
                        // before, the hit path skipped the
                        // near check, ownNearPanel stayed
                        // false away from the panel, and no
                        // beam/cursor was drawn on the
                        // separated strip at all.
                        std::vector<LaserCandidate> cands;
                        auto addCand =
                            [&](vr::TrackedDeviceIndex_t idx) {
                                if (idx ==
                                    vr::k_unTrackedDeviceIndexInvalid)
                                    return;
                                for (const auto& c : cands)
                                    if (c.device == (int)idx)
                                        return;
                                Transform pose;
                                if (!devicePose(idx, pose))
                                    return;
                                cands.push_back(
                                    {(int)idx, pose});
                            };
                        addCand(pointerDevice);
                        addCand(li);
                        addCand(ri);
                        ChatLaserSelection sel = selectChatLaser(
                            cands, chatContentT, contentW,
                            chatContentH,
                            app.cfg.laserPitchDegrees,
                            app.cfg.laserYawDegrees);
                        bool nearChat = sel.nearStrip;
                        vr::TrackedDeviceIndex_t nearDevice =
                            sel.device >= 0
                                ? (vr::TrackedDeviceIndex_t)
                                      sel.device
                                : pointerDevice;
                        if (sel.aiming) {
                            ownAimingChat = true;
                            ownChatHit = sel.hit;
                            chatLaserDevice = nearDevice;
                            laserDevice = nearDevice;
                        }
                        if (ownAimingChat) {
                            chatHitX = leftPx +
                                       (int)(ownChatHit.u *
                                             (rightPx - leftPx));
                            chatHitY = top + (int)(ownChatHit.v *
                                                   (bottomPx - top));
                            ownChatHitX = chatHitX;
                            ownChatHitY = chatHitY;
                        }
                        if (!ownNearPanel && nearChat) {
                            ownNearPanel = true;
                            if (!ownAimingChat)
                                laserDevice = nearDevice;
                        }
                    }
                }
            }
            aimingAtChat = ownAimingChat;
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
            // while near the panel, not while grabbing or in
            // the dashboard (SteamVR's own laser rules there).
            bool showBeam =
                laserDevice != vr::k_unTrackedDeviceIndexInvalid &&
                            (app.panelOverlayShown ||
                             (!app.cfg.chatLogDocked && chatShown)) &&
                            ownNearPanel &&
                            !app.placement.grabbing() &&
                            !app.chatPlacement.grabbing() &&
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
                vr::VROverlay()->SetOverlayWidthInMeters(
                    laserOverlay, len / 256.0f);
                Quat laserQ = laserLocalRotation(
                    app.cfg.laserPitchDegrees,
                    app.cfg.laserYawDegrees);
                Transform beam;
                beam.position =
                    laserQ.rotate({0.0f, 0.0f, -len * 0.5f});
                float h = -3.14159265f / 4.0f;
                beam.rotation =
                    (laserQ * Quat{std::sin(h), 0, 0, std::cos(h)})
                        .normalized();
                auto m = toVr(beam);
                vr::VROverlay()
                    ->SetOverlayTransformTrackedDeviceRelative(
                        laserOverlay, laserDevice, &m);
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
                Transform cur = ownAimingPanel ? panelT : chatContentT;
                Vec3 local = ownAimingPanel ? ownPanelHit.local
                                            : ownChatHit.local;
                local.z += 0.002f;
                cur.position = cur.apply(local);
                auto m = toVr(cur);
                vr::VROverlay()->SetOverlayTransformAbsolute(
                    cursorOverlay, vr::TrackingUniverseStanding, &m);
                if (!cursorShown) {
                    vr::VROverlay()->ShowOverlay(cursorOverlay);
                    cursorShown = true;
                }
            } else if (cursorShown) {
                vr::VROverlay()->HideOverlay(cursorOverlay);
                cursorShown = false;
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
                    logPrintf(
                        "[muse-voice] system event: device=%u "
                        "button=%u %s\n",
                        sev.trackedDeviceIndex,
                        (unsigned)sev.data.controller.button,
                        sev.eventType == vr::VREvent_ButtonPress
                            ? "pressed"
                            : "released");
                }
            }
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
                // a40: panel set (pointer click, grab,
                // distance) rises to 100 only while the own ray
                // aims at the panel/chat or while grabbing, so
                // the trigger is taken from the game only when
                // the user is actually pointing at this app.
                // The rest of the time it stays at 0.
                active[1].nPriority =
                    (ownAimingPanel || ownAimingChat ||
                     app.placement.grabbing() ||
                     app.chatPlacement.grabbing())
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
            // a48: controller-button full text for every
            // collapsed chat entry (the way to expand while
            // HMD-following, where arrows cannot be clicked).
            // b1: pressing again folds them all back; while
            // the preview is up it folds/unfolds the preview.
            readDigital(actExpandChat, s, ch, &act,
                        "expand_chat_log");
            app.diag.expandActive = act;
            app.diag.expandPressed = s;
            if (s && ch) {  // b5: expand button always on
                double nowSec = std::chrono::duration<double>(
                                    now - appStart)
                                    .count();
                if (app.chatPreviewActive(nowSec)) {
                    app.chatPreviewExpanded =
                        !app.chatPreviewExpanded;
                    logPrintf("[muse-voice] chat log preview "
                              "%s\n",
                              app.chatPreviewExpanded
                                  ? "expanded to full text"
                                  : "collapsed to 3 lines");
                } else {
                    int toggled =
                        app.chatPopups.toggleAllCollapsed(
                            app.chatView(nowSec), nowSec);
                    logPrintf("[muse-voice] chat log %s: %d "
                              "entr%s\n",
                              toggled >= 0 ? "expand-all"
                                           : "collapse-all",
                              toggled >= 0 ? toggled : -toggled,
                              (toggled == 1 || toggled == -1)
                                  ? "y"
                                  : "ies");
                }
                chatForceRedraw = true;
            }
            // a7 diagnostics: dump enough state that a
            // pasted console log identifies why buttons do or do
            // not arrive (binding origins, controller type, focus
            // state, priorities, global-input setting).
            {
                // b17: every 60 s (was 10 s). The dump does
                // several OpenVR IPC calls plus multi-line
                // logging on the main loop; at 10 s cadence
                // it could itself overrun a display frame
                // and judder the delayed-follow strip. The
                // first dump still lands ~2 s in, so a short
                // log still identifies the binding state.
                static auto lastDiagLog =
                    std::chrono::steady_clock::now() -
                    std::chrono::seconds(58);  // first dump ~2 s in
                if (now - lastDiagLog > std::chrono::seconds(60)) {
                    LagSectionTimer lagTimer(lagStats,
                        LagPacingSection::DiagDump, lagTimingOn());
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
                        "[muse-voice][diag] follow=%s "
                        "priority=100/%d "
                        "aimingPanel=%d aimingChat=%d "
                        "dashboard=%d globalInput=%s "
                        "scenePid=%d followDevice=%u type=%s\n",
                        app.cfg.followTarget.c_str(),
                        (ownAimingPanel || ownAimingChat ||
                         app.placement.grabbing() ||
                         app.chatPlacement.grabbing())
                            ? 100
                            : 0,
                        app.diag.aimingAtPanel ? 1 : 0,
                        aimingAtChat ? 1 : 0,
                        app.diag.dashboardVisible ? 1 : 0,
                        app.diag.globalInputOn ? "ON" : "OFF",
                        app.diag.scenePid, device,
                        typeBuf[0] ? typeBuf : "?");
                    dumpAction("push_to_talk", actTalk,
                               app.diag.talkActive);
                    dumpAction("toggle_conversation", actToggle,
                               app.diag.toggleActive);
                    dumpAction("expand_chat_log", actExpandChat,
                               app.diag.expandActive);
                }
            }
            // Panel click vs grab, edge-gated so a press that
            // started in the game never acts on the panel. Click
            // (triggers, plus the legacy optional pointer_grip for
            // manual bindings) presses buttons and can drag the
            // grab bar. The grab action (right grip by default)
            // only grabs: it never presses buttons. While
            // HMD-following aiming is always false, so no direct
            // operation happens.
            readDigital(actGrab, s, ch);
            {
                bool click = false, grip = false, dummy = false;
                readDigital(actPointerClick, click, dummy);
                readDigital(actPointerGrip, grip, dummy);
                auto edges = pointerGate.update(
                    ownAimingPanel || ownAimingChat, click || grip, s);
                double nowSec = std::chrono::duration<double>(
                                    now - appStart)
                                    .count();
                if (edges.clickPressed && ownAimingPanel)
                    panelPointerDown(
                        (int)(ownPanelHit.u * Panel::kWidth),
                        (int)(ownPanelHit.v * Panel::kHeight),
                        pointerDevice);
                else if (edges.clickPressed && ownAimingChat)
                    chatPointerDown(ownChatHitX, ownChatHitY, nowSec,
                                    chatLaserDevice);
                if (edges.grabPressed)
                    grabPointerDown(pointerDevice, nowSec);
                if (edges.clickReleased) panelPointerUp();
                if (edges.grabReleased) {
                    endGrab(GrabSource::GrabAction);
                    endChatGrab(GrabSource::GrabAction);
                }
            }
            readDigital(actReset, s, ch);
            if (s && ch) resetPlacement();
            // Stick push/pull adjusts grab distance.
            if ((app.placement.grabbing() ||
                 app.chatPlacement.grabbing()) &&
                actDistance != vr::k_ulInvalidActionHandle) {
                vr::InputAnalogActionData_t a{};
                auto e = vr::VRInput()->GetAnalogActionData(
                    actDistance, &a, sizeof(a),
                    vr::k_ulInvalidInputValueHandle);
                if (e == vr::VRInputError_None && a.bActive &&
                    std::fabs(a.y) > 0.15f)
                    (app.chatPlacement.grabbing()
                         ? app.chatPlacement
                         : app.placement)
                        .adjustDistance(a.y * dt * 0.6f);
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
                if (chatOverlay != vr::k_ulOverlayHandleInvalid &&
                    app.cfg.chatLogDocked) {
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

        // a48: while grabbing the separated chat strip, it
        // rigidly follows the pointer hand.
        if (app.chatPlacement.grabbing()) {
            Transform wrist;
            if (devicePose(chatDevice, wrist)) {
                lastChatPose = wrist;
                haveChatPose = true;
            }
            Transform pointer;
            if (devicePose(chatGrabDevice, pointer)) {
                Transform chatT =
                    app.chatPlacement.updateGrab(pointer);
                auto m = toVr(chatT);
                if (chatOverlay != vr::k_ulOverlayHandleInvalid)
                    vr::VROverlay()->SetOverlayTransformAbsolute(
                        chatOverlay, vr::TrackingUniverseStanding,
                        &m);
            } else {
                logPrintf("[muse-voice] chat log grab "
                            "cancelled: pointer lost\n");
                app.chatPlacement.cancelGrab();
                chatGrabSource = GrabSource::None;
                placementDirty = true;
                chatForceRedraw = true;
            }
        }

        // Dashboard open/closed state (present gate, chat
        // preview, log).
        // The wrist panel coexists with the dashboard (it can be
        // hidden from the dashboard UI) so size/hand changes are
        // visible immediately while adjusting them.
        {
            bool dashVisible = vr::VROverlay()->IsDashboardVisible();
            // This app's dashboard tab visibility, polled as
            // well as event-driven below: the chat-log
            // settings preview must end when the dashboard
            // closes or another tab takes over, and
            // IsDashboardVisible alone did not end it on the
            // standalone (b14 report).
            bool dashTabVisible =
                dashOverlay != vr::k_ulOverlayHandleInvalid &&
                vr::VROverlay()->IsOverlayVisible(dashOverlay);
            if (dashTabVisible != app.diag.dashboardTabVisible) {
                app.diag.dashboardTabVisible = dashTabVisible;
                if (!dashTabVisible) {
                    app.chatPreviewUntil = -1;
                    chatForceRedraw = true;
                }
            }
            if (dashVisible != app.diag.dashboardVisible) {
                app.diag.dashboardVisible = dashVisible;
                app.dashDirty = true;
                if (!dashVisible) {
                    // Closing the dashboard ends any
                    // position-adjustment preview too, not
                    // just the tab preview.
                    app.chatPreviewUntil = -1;
                    chatForceRedraw = true;
                }
                // On open, always re-present the current frame
                // (see SurfacePresentGate): updates are no
                // longer uploaded while the dashboard is closed,
                // and an upload the compositor dropped while it
                // was hidden must not leave a stale settings
                // screen up while clicks change settings below it.
                if (dashVisible) dashGate.requestForce();
                logPrintf("[muse-voice] dashboard %s\n",
                            dashVisible ? "opened" : "closed");
            }
        }

        // a47: panel/chat overlay mouse events are gone with
        // the SteamVR laser path (input method is always
        // None; the own laser handles clicks). Only the
        // dashboard overlay receives SteamVR laser mouse
        // events, below.

        // Dashboard mouse events (laser clicks in the SteamVR
        // dashboard). Settings apply immediately and save to
        // the config file; this path always has input focus, unlike
        // controller buttons outside the dashboard.
        if (dashOverlay != vr::k_ulOverlayHandleInvalid) {
            vr::VREvent_t devent{};
            while (vr::VROverlay()->PollNextOverlayEvent(
                dashOverlay, &devent, sizeof(devent))) {
                if (devent.eventType == vr::VREvent_OverlayShown ||
                    devent.eventType ==
                        vr::VREvent_DashboardActivated) {
                    // Our tab became visible: same fresh-copy
                    // re-present as the dashboard-open edge above
                    // (covers tab switches within an already-open
                    // dashboard).
                    app.diag.dashboardTabVisible = true;
                    dashGate.requestForce();
                    app.dashDirty = true;
                    continue;
                }
                if (devent.eventType == vr::VREvent_OverlayHidden ||
                    devent.eventType ==
                        vr::VREvent_DashboardDeactivated) {
                    // Our tab went away (dashboard closed or
                    // another tab selected): end the chat-log
                    // settings preview at once instead of
                    // leaving test bubbles in the real log.
                    app.diag.dashboardTabVisible = false;
                    app.chatPreviewUntil = -1;
                    chatForceRedraw = true;
                    continue;
                }
                if (devent.eventType == vr::VREvent_Quit) {
                    vr::VROverlay()->DestroyOverlay(dashOverlay);
                    vr::VROverlay()->DestroyOverlay(overlay);
                    vr::VR_Shutdown();
                    return 0;
                }
                int x = (int)devent.data.mouse.x;
                int y = DashboardPanel::kHeight - 1 -
                        (int)devent.data.mouse.y;
                DashboardPanel::HitContext ctx;
                ctx.tab = app.settingsTab;
                ctx.browserKindVisible =
                    app.cfg.adapter == "browser";
                ctx.chatSeparated = !app.cfg.chatLogDocked;
                ctx.chatLogEnabled = app.cfg.chatLogEnabled;
                ctx.panelWristFollowing =
                    app.cfg.followTarget != "hmd";  // b4
                if (devent.eventType == vr::VREvent_MouseMove) {
                    if (volumeDragging) {
                        // b3: bar drag (live, uncommitted).
                        applyCallVolume(
                            DashboardPanel::volumePercentForX(x),
                            false, true);
                    } else if (app.dashHover.update(x, y, ctx))
                        app.dashDirty = true;
                } else if (devent.eventType == vr::VREvent_MouseLeave) {
                    if (volumeDragging) {
                        // Laser left the overlay mid-drag:
                        // commit what is already applied so
                        // the drag cannot stick.
                        volumeDragging = false;
                        applyCallVolume(
                            app.cfg.callVolumePercent, true,
                            false);
                    }
                    if (app.dashHover.clear()) app.dashDirty = true;
                } else if (devent.eventType ==
                           vr::VREvent_MouseButtonDown) {
                    DashboardButton hit =
                        DashboardPanel::hitTest(x, y, ctx);
                    if (hit == DashboardButton::VolumeBar) {
                        volumeDragging = true;
                        applyCallVolume(
                            DashboardPanel::volumePercentForX(x),
                            false, true);
                    } else {
                        handleDashboardButton(hit);
                    }
                } else if (devent.eventType ==
                           vr::VREvent_MouseButtonUp) {
                    if (volumeDragging) {
                        volumeDragging = false;
                        applyCallVolume(
                            DashboardPanel::volumePercentForX(x),
                            true, true);
                    }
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
                                 app.adapter->avatarDiag() + "|" +
                                 (app.museThinking() ? "thinking"
                                                     : "standby");
            if (status != lastAdapterStatus) {
                lastAdapterStatus = status;
                app.dirty = true;
                app.dashDirty = true;
            }
            // a24: avatar arrived/changed -> redraw panel and
            // dashboard (dirty above via avatarDiag) and
            // re-upload the dashboard tab thumbnail with it.
            static AvatarImagePtr lastThumbAvatar;
            static AvatarImagePtr lastSavedAvatar;
            // b4: a new live frame forces a chat-log redraw
            // at once (the strip otherwise re-renders on
            // content/animation/100 ms gates, which quantised
            // the ~10 fps capture back to a still picture
            // whenever the bubbles were pinned/static).
            static AvatarImagePtr lastLiveFrame;
            static bool liveIconRecovered = false;
            static bool liveIconRejectedLogged = false;
            AvatarImagePtr liveFrame =
                app.adapter ? app.adapter->liveAvatar()
                            : nullptr;
            if (liveFrame != lastLiveFrame) {
                lastLiveFrame = liveFrame;
                if (liveFrame) chatForceRedraw = true;
                else {
                    liveIconRecovered = false;  // next call
                    liveIconRejectedLogged = false;
                }
            }
            // b4: manual re-fetch button bookkeeping: the
            // label stays "re-fetching" until the adapter
            // diag leaves RE-FETCHING (result landed) or a
            // 15 s timeout; the press also re-arms the
            // live-frame recovery below.
            if (app.liveIconRecoveryRearm) {
                app.liveIconRecoveryRearm = false;
                liveIconRecovered = false;
                liveIconRejectedLogged = false;
            }
            if (app.avatarRefetchPending && app.adapter) {
                std::string diag = app.adapter->avatarDiag();
                if (diag.find("RE-FETCHING") !=
                    std::string::npos)
                    app.avatarRefetchSawFetching = true;
                bool done =
                    (app.avatarRefetchSawFetching &&
                     diag.find("RE-FETCHING") ==
                         std::string::npos) ||
                    nowSecOf() - app.avatarRefetchSince > 15.0;
                if (done) {
                    app.avatarRefetchPending = false;
                    app.dashDirty = true;
                    logPrintf("[muse-voice] avatar re-fetch "
                              "done: %s\n",
                              diag.c_str());
                    std::fflush(stdout);
                }
            }
            // b4: icon recovery from the live call frame.
            // When the still fetch is suspect-default /
            // provisional / missing, the wrist/settings/tab
            // icon can sit on the default picture (on
            // device it did, across a browser reload, with
            // the default already in the cache). The large
            // call figure is the real avatar, so derive the
            // square icon from one live frame, show it via
            // the cache slot (museAvatar() already prefers
            // a differing cache over a suspect fetch) and
            // persist it, so it survives the call and the
            // next start. Once per call; a trusted still
            // fetch is never overridden, and a later trusted
            // fetch replaces the derived icon as usual.
            if (liveFrame && !liveIconRecovered &&
                app.cfg.browser.detectAvatar &&
                app.adapter &&
                (!app.adapter->museAvatar() ||
                 app.adapter->museAvatarProvisional() ||
                 app.adapter->museAvatarSuspectDefault())) {
                AvatarImagePtr icon =
                    avatarIconFromLiveFrame(*liveFrame);
                uint64_t suspectFp =
                    app.adapter->museAvatar()
                        ? avatarFingerprint(
                              *app.adapter->museAvatar())
                        : 0;
                if (icon &&
                    !avatarLiveIconUsable(*icon, suspectFp)) {
                    // Same default / flat placeholder: do
                    // not fix it through recovery; retry
                    // on later live frames (~10 fps).
                    if (!liveIconRejectedLogged) {
                        liveIconRejectedLogged = true;
                        logPrintf("[muse-voice] avatar icon "
                                  "recovery: live frame "
                                  "rejected (generic or same "
                                  "as suspect still fetch); "
                                  "retrying\n");
                        std::fflush(stdout);
                    }
                } else if (icon) {
                    liveIconRecovered = true;
                    if (!app.cachedAvatar ||
                        avatarFingerprint(*app.cachedAvatar) !=
                            avatarFingerprint(*icon)) {
                        app.cachedAvatar = icon;
                        bool saved =
                            !app.avatarCacheFile.empty() &&
                            saveAvatarCache(
                                app.avatarCacheFile, *icon);
                        logPrintf(
                            "[muse-voice] avatar icon "
                            "recovered from live call frame "
                            "(still fetch %s); cache %s\n",
                            !app.adapter->museAvatar()
                                ? "missing"
                                : app.adapter
                                          ->museAvatarProvisional()
                                      ? "provisional"
                                      : "suspect-default",
                            saved ? "updated" : "not saved");
                        std::fflush(stdout);
                    }
                }
            }
            AvatarImagePtr avatar = app.museAvatar();
            // a49: persist a freshly fetched avatar (not the
            // cache itself, not a preview override) so the
            // next start shows it immediately. b1: only a
            // named-stage fetch is cached; a provisional
            // early fetch may be the default avatar and must
            // not overwrite the cache (the named re-fetch
            // that follows does).
            if (avatar && avatar != lastSavedAvatar &&
                avatar != app.cachedAvatar &&
                avatar != app.avatarOverride &&
                app.adapter &&
                app.adapter->museAvatar() == avatar &&
                !app.adapter->museAvatarProvisional() &&
                !app.adapter->museAvatarSuspectDefault() &&
                !app.avatarCacheFile.empty()) {
                lastSavedAvatar = avatar;
                if (saveAvatarCache(app.avatarCacheFile,
                                    *avatar)) {
                    app.cachedAvatar = avatar;
                    logPrintf("[muse-voice] avatar cache saved "
                              "to %s\n",
                              app.avatarCacheFile.c_str());
                } else {
                    logPrintf("[muse-voice] WARNING: could "
                              "not save avatar cache to %s\n",
                              app.avatarCacheFile.c_str());
                }
            }
            if (avatar != lastThumbAvatar) {
                lastThumbAvatar = avatar;
                app.dirty = true;
                app.dashDirty = true;
                // a48: reflect on every surface, including
                // the separated chat log's avatar column.
                chatForceRedraw = true;
                if (dashThumb != vr::k_ulOverlayHandleInvalid) {
                    std::vector<uint8_t> thumb(
                        DashboardPanel::kThumbSize *
                        DashboardPanel::kThumbSize * 4);
                    DashboardPanel::renderThumbnail(thumb.data(),
                                                    avatar);
                    auto thumbErr = uploadRawLinear(
                        dashThumb, thumb.data(),
                        DashboardPanel::kThumbSize,
                        DashboardPanel::kThumbSize);
                    if (thumbErr != vr::VROverlayError_None)
                        logPrintf("[muse-voice] WARNING: "
                                  "dashboard tab icon upload "
                                  "failed (%d)\n",
                                  (int)thumbErr);
                    logPrintf("[muse-voice] dashboard tab icon: "
                                "%s\n",
                                avatar ? "connected Muse avatar"
                                       : "generic mark");
                    std::fflush(stdout);
                }
            }
        }

        // a25: chat-log popups. Feed the transcript/caption,
        // expire old entries, show/hide the strip.
        // a46: refresh at animation rate while visible. The
        // old 100 ms gate made fades, the remaining-time bar
        // and bubble stacking visibly step at 10 fps; now the
        // panel eases bubbles in/out and glides them when a
        // newer entry pushes older ones up, so present at
        // ~60 fps while it reports animating() (or content
        // changed). Static strips (pinned entry only) fall
        // back to the frame gate and upload nothing.
        {
            double nowSec =
                std::chrono::duration<double>(now - appStart).count();
            bool chatChanged = app.updateChatPopups(nowSec);
            // a49/b1/b4: preview start/end swaps the strip
            // content; force a redraw on the edge. Preview
            // bubbles never age out (ChatPopupView::preview),
            // however long the tab/drag stays up.
            static bool chatPreviewWasActive = false;
            bool chatPreviewActive =
                app.chatPreviewActive(nowSec);
            if (chatPreviewActive != chatPreviewWasActive) {
                chatPreviewWasActive = chatPreviewActive;
                if (chatPreviewActive) {
                    app.chatPreviewEpoch = nowSec;
                    app.chatPreviewExpanded = false;
                }
                chatChanged = true;
            }
            if (app.chatHoverEntry >=
                (int)app.chatPopups.entries().size())
                app.chatHoverEntry = -1;
            // a46: keep the strip up while a removed bubble
            // is still fading out (ghost), including the
            // frame where the last entry just expired --
            // hiding on entries-empty would cut the fade.
            // a48: a separated strip is independent of the
            // panel's visibility and stays up while enabled
            // (grab bar / avatar column / positioning), even
            // between entries. Docked keeps the old rule.
            // a49/b1: the preview shows even with the log
            // itself off (it is a positioning/settings aid),
            // docked still needs the panel.
            bool wantChat =
                chatOverlay != vr::k_ulOverlayHandleInvalid &&
                (app.cfg.chatLogDocked
                     ? (app.panelOverlayShown &&
                        (app.chatPopups.visible() ||
                         chatPreviewActive ||
                         app.chatPanel.animating() ||
                         (chatShown && chatChanged)))
                     : (app.cfg.chatLogEnabled ||
                        chatPreviewActive));
            if (wantChat != chatShown) {
                chatShown = wantChat;
                if (chatShown)
                    vr::VROverlay()->ShowOverlay(chatOverlay);
                else {
                    vr::VROverlay()->HideOverlay(chatOverlay);
                }
                chatChanged = true;
            }
            if (chatShown &&
                (chatChanged || chatForceRedraw ||
                 (app.chatPanel.animating() &&
                  useChatGpuTexture) ||
                 now - lastChatUpload >=
                     std::chrono::milliseconds(100))) {
                // 15 ms present gate: with the shortened loop
                // sleep below this lands at ~60 fps, not the
                // ~45 fps an 11 ms sleep + 16 ms gate gives.
                // b17: while delayed follow paces the loop to
                // the display, animation-only presents are
                // capped at ~30 fps instead: each present is
                // a ~2 MB convert+upload+finish on the same
                // loop that must submit the strip transform
                // every display frame, and halving that load
                // leaves headroom against frame drops. Fades
                // and the remaining-time bar still read
                // smooth at 30 fps; content changes below
                // still present immediately.
                // On the SetOverlayRaw fallback, animation-only
                // frames (fade / remaining-time bar) are not
                // presented at all: each would blink the strip.
                // Content changes still present immediately, and
                // the settled frame follows via the 100 ms path
                // once animating() goes false.
                if (chatChanged || chatForceRedraw ||
                    (now - lastChatUpload >=
                         std::chrono::milliseconds(
                             chatLagActive() ? 33 : 15) &&
                     (useChatGpuTexture ||
                      !app.chatPanel.animating()))) {
                    LagSectionTimer lagTimer(
                        lagStats, LagPacingSection::ChatPresent,
                        lagTimingOn());
                    chatForceRedraw = false;
                    ChatPopupView cv = app.chatView(nowSec);
                    if (!hoverHighlightEnabled(useChatGpuTexture))
                        cv.hoverEntry = -1;
                    // chatPresentRetry: the previous present was
                    // rejected/dropped after render() had already
                    // baselined these pixels, so present the same
                    // frame again even though render() now
                    // reports "unchanged" (SurfacePresentGate
                    // rationale, chat strip edition).
                    if ((app.chatPanel.render(cv) ||
                         chatPresentRetry) &&
                        // A persistently failing present retries
                        // at 10 Hz, not loop rate.
                        !(chatPresentRetry && !chatChanged &&
                          now - lastChatUpload <
                              std::chrono::milliseconds(100))) {
                        chatPresentRetry = !presentChat();
                        if (chatPresentRetry)
                            chatForceRedraw = true;
                        lastChatUpload = now;
                    }
                }
            }
        }

        // SurfacePresentGate (panel.hpp): hidden surfaces do not
        // render/present (dirty is kept for the show transition,
        // which forces a fresh present), and a failed present is
        // retried with the same pixels instead of freezing the
        // surface on the previous texture.
        if (panelGate.due(app.dirty, app.panelOverlayShown) &&
            now - lastUpload >= kMinUploadInterval) {
            LagSectionTimer lagTimer(lagStats,
                LagPacingSection::PanelPresent, lagTimingOn());
            // render() reports whether the pixels actually changed;
            // presenting an identical texture is skipped unless a
            // forced re-present is pending (show transition / retry).
            // (Re-uploading the same 640x400 texture every loop
            // iteration was the v0.2 laser-hover flicker; presenting
            // via SetOverlayRaw was the v0.2.1 blink-on-change.)
            PanelView v = app.view();
            if (!hoverHighlightEnabled(useGpuTexture))
                v.hover = PanelButton::None;
            bool changed = app.panel.render(v);
            if (changed || panelGate.forcePresent) {
                panelGate.presented(presentPanel());
                lastUpload = now;
            }
            app.dirty = panelGate.forcePresent;
        }
        if (dashGate.due(app.dashDirty, app.diag.dashboardVisible) &&
            dashOverlay != vr::k_ulOverlayHandleInvalid &&
            now - lastDashUpload >= kMinUploadInterval) {
            LagSectionTimer lagTimer(lagStats,
                LagPacingSection::DashPresent, lagTimingOn());
            DashboardView v = app.dashboardView();
            if (!hoverHighlightEnabled(useDashGpuTexture))
                v.hover = DashboardButton::None;
            bool changed = app.dashboard.render(v);
            if (changed || dashGate.forcePresent) {
                dashGate.presented(presentDashboard());
                lastDashUpload = now;
            }
            app.dashDirty = dashGate.forcePresent;
        }
        // a46: while the chat strip is animating, sleep
        // shorter so the 15 ms present gate above can
        // actually hit ~60 fps (11 ms sleep + loop work
        // would quantize uploads to ~45 fps). The popup is
        // up for seconds at a time, so the extra loop rate
        // is brief; idle behaviour is unchanged.
        //
        // Delayed follow instead paces to the display: the
        // old fixed 11 ms sleep came *after* the loop work,
        // so the absolute transform was only refreshed every
        // work+11 ms (easily 15-20 ms on the standalone,
        // where rendering/browser polling share the loop) at
        // a phase unrelated to vsync. The strip therefore
        // stepped unevenly while the head moved. Sleep until
        // the next vsync so each display frame gets exactly
        // one fresh transform; if this iteration already
        // overran a frame, do not sleep at all (waiting for
        // the following vsync would halve the rate). Without
        // vsync info, fall back to deadline pacing at the
        // display period measured from the loop top.
        if (chatShown && chatLagActive()) {
            double period = chatLagFramePeriodSeconds(displayHz);
            auto paceNow = std::chrono::steady_clock::now();
            double elapsed =
                std::chrono::duration<double>(paceNow - lastFrame)
                    .count();
            float sinceVsync = 0.0f;
            uint64_t frameCounter = 0;
            bool haveVsync = vr::VRSystem()->GetTimeSinceLastVsync(
                &sinceVsync, &frameCounter);
            double phase = haveVsync
                               ? std::fmod((double)sinceVsync,
                                           period)
                               : 0.0;
            // b17 pacing diagnostics: one sample per paced
            // frame, summarised every 10 s (see
            // LagPacingStats). missedVsync uses the vsync
            // frame counter: a jump of 2+ between pacing
            // points means a whole display frame went by
            // without a fresh transform.
            {
                bool missed = haveVsync && lagHaveFrameCounter &&
                              frameCounter >= lagPrevFrameCounter &&
                              frameCounter - lagPrevFrameCounter >= 2;
                if (haveVsync) {
                    lagPrevFrameCounter = frameCounter;
                    lagHaveFrameCounter = true;
                }
                lagStats.addFrame(
                    std::chrono::duration<double, std::milli>(
                        lastFrame - lagPrevLoopTop)
                        .count(),
                    elapsed * 1000.0, phase * 1000.0,
                    elapsed >= period, missed);
                lagPrevLoopTop = lastFrame;
                if (paceNow - lagStatsSince >=
                        std::chrono::seconds(10) &&
                    lagStats.frames > 0) {
                    logPrintf(
                        "[muse-voice] lag pacing 10s: "
                        "frames=%ld overrun=%ld "
                        "missedVsync=%ld intervalMax=%.1fms "
                        "workMax=%.1fms phaseMax=%.1fms "
                        "worstSection=%s(%.1fms) "
                        "deviceCheck=%ld(%.1fms) "
                        "diagDump=%ld(%.1fms) "
                        "chatPresent=%ld(%.1fms)\n",
                        lagStats.frames, lagStats.overrun,
                        lagStats.missedVsync,
                        lagStats.intervalMaxMs,
                        lagStats.workMaxMs, lagStats.phaseMaxMs,
                        lagPacingSectionName(
                            lagStats.worstSection()),
                        lagStats.worstSectionMs(),
                        lagStats.sectionCount[(int)
                            LagPacingSection::DeviceCheck],
                        lagStats.sectionMaxMs[(int)
                            LagPacingSection::DeviceCheck],
                        lagStats.sectionCount[(int)
                            LagPacingSection::DiagDump],
                        lagStats.sectionMaxMs[(int)
                            LagPacingSection::DiagDump],
                        lagStats.sectionCount[(int)
                            LagPacingSection::ChatPresent],
                        lagStats.sectionMaxMs[(int)
                            LagPacingSection::ChatPresent]);
                    lagStats.reset();
                    lagStatsSince = paceNow;
                }
            }
            if (elapsed < period && haveVsync) {
                double wait = period - phase;
                if (wait > 0.0 && wait <= period)
                    std::this_thread::sleep_for(
                        std::chrono::duration<double>(wait));
            } else if (elapsed < period) {
                std::this_thread::sleep_until(
                    lastFrame +
                    std::chrono::duration<double>(period));
            }
        } else {
            // Not pacing: drop any partial window so the
            // next summary only covers paced frames.
            lagStats.reset();
            lagStatsSince = std::chrono::steady_clock::now();
            lagPrevLoopTop = lastFrame;
            lagHaveFrameCounter = false;
            std::this_thread::sleep_for(std::chrono::milliseconds(
                chatShown && app.chatPanel.animating() ? 5 : 11));
        }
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

// Single-instance guard for the normal (VR) run.
//
// Nothing prevented a second copy from starting: auto-launch
// plus a click in the SteamVR dashboard launch list (which only
// started working in b8), or a double-click on the desktop
// entry, ran two overlays with the same keys, two browser
// adapters fighting over one Chromium profile/CDP port, and two
// writers rotating/writing the same muse-voice.log -- extra
// load on the standalone, and a settings screen whose visible
// texture belongs to the other copy while clicks land in this
// one. The second copy now exits instead.
//
// The lock is retried for a few seconds before giving up: the
// updater relaunches the new version while the old process is
// still exiting (--update-restart-wait already sleeps 2 s), and
// that handoff must win the lock, not be refused by it. If the
// lock cannot even be created (unwritable data folder), the app
// runs unlocked rather than not at all; `note` says so for the
// log. CLI modes (--demo/--preview/--browser-test/
// --check-update) never take the lock. --unregister probes it
// once (attempts = 1): it must refuse while the app is running
// (the running copy would just re-register on its next start),
// and holding the lock while unregistering keeps a fresh copy
// from starting and re-registering mid-uninstall.
bool acquireSingleInstanceLock(std::string& note, int attempts = 20) {
    const int kAttempts = attempts;  // default 20 x 250 ms = 5 s
#ifdef _WIN32
    static HANDLE mutex = nullptr;
    for (int i = 0; i < kAttempts; ++i) {
        mutex = CreateMutexW(
            nullptr, FALSE,
            L"Local\\SteamVRVoiceInterfaceForMuse.SingleInstance");
        if (mutex && GetLastError() != ERROR_ALREADY_EXISTS)
            return true;  // held for the process lifetime
        if (mutex) {
            CloseHandle(mutex);
            mutex = nullptr;
        }
        if (i + 1 < kAttempts)
            std::this_thread::sleep_for(
                std::chrono::milliseconds(250));
    }
    return false;
#else
    static int lockFd = -1;
    std::string base = appDataBaseDir();
    if (base.empty()) {
        note = "no per-user data folder";
        return true;
    }
    std::error_code ec;
    fs::create_directories(base, ec);
    std::string path =
        (fs::path(base) / (std::string(appBaseName()) + ".lock")).string();
    // O_CLOEXEC is essential: without it every child this
    // process execs inherits the lock fd -- the detached
    // Chromium (which outlives the app on purpose) and,
    // worst, the updater's relaunched new copy, which then
    // blocks on a lock held by its own inherited fd and
    // exits without ever starting (the b14 standalone
    // "updated but will not launch" report: the surviving
    // Chromium kept the lock, so even manual launches were
    // refused). flock is released only when every fd
    // referring to the locked open file description is
    // closed, so one inheriting child is enough.
#ifdef O_CLOEXEC
    lockFd = ::open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC,
                    0644);
#else
    lockFd = ::open(path.c_str(), O_CREAT | O_RDWR, 0644);
#endif
    if (lockFd < 0) {
        note = "could not open " + path;
        return true;
    }
    for (int i = 0; i < kAttempts; ++i) {
        if (::flock(lockFd, LOCK_EX | LOCK_NB) == 0)
            return true;  // fd (and lock) held for the lifetime
        if (i + 1 < kAttempts)
            std::this_thread::sleep_for(
                std::chrono::milliseconds(250));
    }
    ::close(lockFd);
    lockFd = -1;
    return false;
#endif
}

// --unregister: remove this app's SteamVR registration
// (dashboard launch-list entry + auto-launch flag) so an
// uninstall can clean up what deleting the install folder
// cannot: the registration lives in SteamVR's own settings,
// keyed by the manifest path handed to AddApplicationManifest
// at startup. Run by tools/uninstall-linux-arm64.sh before it
// deletes the folder, or by hand on Windows.
//
// Exit codes: 0 = registration removed (or was not
// registered), 1 = could not remove it (SteamVR not running,
// no OpenVR in this build, or SteamVR refused), 2 = the app
// itself is running (handled in main(), before this runs).
// The caller holds the single-instance lock, so no copy can
// start and re-register while this runs.
//
// Order matters: auto-launch is disabled BEFORE the manifest
// is removed, because SetApplicationAutoLaunch is only valid
// for a known dashboard-overlay app -- after removal the
// flag (keyed by app_key) could no longer be cleared and
// would silently reapply on a reinstall.
int runUnregister(const std::string& exeDir) {
#ifndef MUSE_VOICE_HAVE_OPENVR
    (void)exeDir;
    std::fprintf(stderr,
                 "[muse-voice] --unregister: this build has no "
                 "OpenVR support, so the SteamVR registration "
                 "could not be removed.\n");
    return 1;
#else
    // Same path derivation as registration (findAsset +
    // canonical). If the manifest file is already gone, fall
    // back to the derived absolute path: SteamVR compares
    // registrations by path string, so removal can still
    // work without the file.
    std::string vrmanifest = findAsset(exeDir, manifestRelPath());
    if (!vrmanifest.empty()) {
        std::error_code cec;
        fs::path canon = fs::canonical(vrmanifest, cec);
        if (!cec) vrmanifest = canon.string();
    } else {
        std::error_code ec;
        std::string absDir = fs::absolute(exeDir, ec).string();
        vrmanifest = manifestPathForExeDir(
            absDir.empty() ? exeDir : absDir);
    }
    std::printf("[muse-voice] --unregister: manifest %s\n",
                vrmanifest.c_str());

    vr::EVRInitError err = vr::VRInitError_None;
    vr::VR_Init(&err, vr::VRApplication_Overlay);
    if (err != vr::VRInitError_None) {
        std::fprintf(
            stderr,
            "[muse-voice] --unregister: could not connect to "
            "SteamVR (%s). Is SteamVR running? The dashboard "
            "registration could not be removed and may remain "
            "in the launch list; start SteamVR and run "
            "--unregister again before deleting the app "
            "folder.\n",
            vr::VR_GetVRInitErrorAsEnglishDescription(err));
        return 1;
    }
    if (!vr::VRApplications()) {
        std::fprintf(stderr,
                     "[muse-voice] --unregister: SteamVR "
                     "application interface unavailable; "
                     "registration could not be removed.\n");
        vr::VR_Shutdown();
        return 1;
    }
    auto* apps = vr::VRApplications();
    bool installedBefore = apps->IsApplicationInstalled(steamVrAppKey());
    bool autoLaunchBefore = apps->GetApplicationAutoLaunch(steamVrAppKey());
    std::printf("[muse-voice] --unregister: installed=%d "
                "autoLaunch=%d\n",
                installedBefore ? 1 : 0, autoLaunchBefore ? 1 : 0);

    bool ok = true;
    if (autoLaunchBefore) {
        auto ae = apps->SetApplicationAutoLaunch(steamVrAppKey(), false);
        std::printf("[muse-voice] --unregister: "
                    "SetApplicationAutoLaunch(false) -> %d\n",
                    (int)ae);
        if (!unregisterErrorIsBenign((int)ae)) ok = false;
    }

    // Candidate manifest paths: ours, plus any stale
    // registration SteamVR has stored for this app_key (an
    // older install folder, reconstructed from the stored
    // working directory / binary path like the b7 stale
    // cleanup). On the Steam Frame standalone the readback
    // showed installed=0 / unknown even while the app was in
    // the dashboard list, so do not trust IsApplicationInstalled
    // alone -- always attempt removal by path and report the
    // return codes.
    std::vector<std::string> candidates{vrmanifest};
    auto addCandidate = [&candidates](const std::string& dir) {
        if (dir.empty()) return;
        std::string p = manifestPathForExeDir(dir);
        for (const std::string& c : candidates)
            if (c == p) return;
        candidates.push_back(p);
    };
    char stored[1024] = "";
    vr::EVRApplicationError perr = vr::VRApplicationError_None;
    apps->GetApplicationPropertyString(
        steamVrAppKey(),
        vr::VRApplicationProperty_WorkingDirectory_String, stored,
        sizeof(stored), &perr);
    addCandidate(stored);
    stored[0] = '\0';
    apps->GetApplicationPropertyString(
        steamVrAppKey(), vr::VRApplicationProperty_BinaryPath_String,
        stored, sizeof(stored), &perr);
    {
        std::string binary = stored;
        size_t slash = binary.find_last_of("/\\");
        if (slash != std::string::npos)
            addCandidate(binary.substr(0, slash));
    }

    for (const std::string& path : candidates) {
        auto re = apps->RemoveApplicationManifest(path.c_str());
        std::printf("[muse-voice] --unregister: "
                    "RemoveApplicationManifest(%s) -> %d%s\n",
                    path.c_str(), (int)re,
                    (int)re == 104 ? " (not registered)" : "");
        if (!unregisterErrorIsBenign((int)re)) ok = false;
    }
    bool installedAfter = apps->IsApplicationInstalled(steamVrAppKey());
    vr::VR_Shutdown();
    if (ok) {
        std::printf(
            "[muse-voice] --unregister: SteamVR registration "
            "removed (installed now=%d; the dashboard launch "
            "list may only drop the entry after SteamVR "
            "restarts).\n",
            installedAfter ? 1 : 0);
        return 0;
    }
    std::fprintf(stderr,
                 "[muse-voice] --unregister: SteamVR refused "
                 "part of the removal (see codes above); the "
                 "registration may remain in the dashboard "
                 "launch list.\n");
    return 1;
#endif
}

}  // namespace

int main(int argc, char** argv) {
    // a47: no debug console. The Windows build is a
    // GUI-subsystem app; a normal launch never opens (or
    // attaches to) a console and logs go to muse-voice.log
    // only. Explicit CLI modes (--version / --help / --demo
    // / --preview / --browser-test / --check-update /
    // --unregister) attach to the parent terminal when there
    // is one, so their output stays visible when run from a
    // shell; they never create a new console window.
    bool cliMode = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--demo" || a == "--browser-test" ||
            a == "--check-update" || a == "--unregister" ||
            a == "--version" || a == "-V" || a == "--help" ||
            a == "-h" || a == "--preview")
            cliMode = true;
    }
#ifdef _WIN32
    if (cliMode) {
        if (AttachConsole(ATTACH_PARENT_PROCESS)) {
            std::FILE* f = nullptr;
            freopen_s(&f, "CONOUT$", "w", stdout);
            freopen_s(&f, "CONOUT$", "w", stderr);
            SetConsoleOutputCP(CP_UTF8);
        }
    } else {
        setLogToStdout(false);
    }
#endif
    std::string configPath;  // empty = default (see below)
    bool explicitConfig = false;
    std::string previewPath, previewState = "idle";
    Language previewLanguage = Language::English;
    TalkMode previewTalkMode = TalkMode::Hold;
    ChatLogFontSize previewChatFontSize = ChatLogFontSize::Small;
    ChatLogPopupSize previewChatPopupSize = ChatLogPopupSize::Medium;
    int previewChatMaxVisible = 3;  // b3
    bool previewAvatar = false;
    bool demo = false;
    bool browserTest = false;
    bool checkUpdate = false;
    bool unregister = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--demo") demo = true;
        else if (a == "--browser-test") browserTest = true;
        else if (a == "--check-update") checkUpdate = true;
        else if (a == "--unregister") unregister = true;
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
        else if (a == "--chat-max-visible" && i + 1 < argc)
            previewChatMaxVisible =
                snapChatLogMaxVisible(std::atoi(argv[++i]));
        else if (a == "--preview-avatar") previewAvatar = true;
        else if (a == "--help" || a == "-h") {
            logPrintf(
                "%s %s\n"
                "steamvr-voice-interface-for-muse [--config FILE] "
                "[--demo] [--version]\n"
                "  default config: steamvr-voice-interface-for-muse.cfg "
                "in the per-user data folder\n"
                "                 (%%LOCALAPPDATA%%\\"
                "SteamVRVoiceInterfaceForMuse\\ on Windows; a legacy\n"
                "                 config next to the exe is migrated "
                "there on first start)\n"
                "                 [--browser-test]  (headless CDP check)\n"
                "                 [--check-update]  (GitHub release check;\n"
                "                                    needs update_repo)\n"
                "                 [--unregister]    (remove the SteamVR\n"
                "                                    dashboard registration +\n"
                "                                    auto-launch; for uninstall.\n"
                "                                    SteamVR must be running,\n"
                "                                    the app must not be)\n"
                "                 [--preview out.png [--state "
                "idle|listening|speaking|in-call|grabbing|hmd|hmd-call|hmd-input|chatlog|"
                "chatlog-expanded|chatlog-separated|chatlog-live|"
                "dashboard|dashboard-call|"
                "dashboard-call-browser|dashboard-display-input|"
                "dashboard-display-input-hmd|dashboard-display-input-oculus|"
                "dashboard-display-input-index|dashboard-chatlog|"
                "dashboard-chatlog-separated|dashboard-chatlog-off|"
                "dashboard-browser|dashboard-other|dashboard-update|"
                "dashboard-thumb] [--lang en|ja] "
                "[--talk-mode hold|toggle] "
                "[--chat-font-size small|medium|large] "
                "[--chat-popup-size small|medium|large] "
                "[--chat-max-visible 3|5|8] "
                "[--preview-avatar]]\n",
                appName(), MUSE_VOICE_VERSION_LABEL);
            return 0;
        }
    }
    if (!previewPath.empty())
        return runPreview(previewPath, previewState, previewLanguage,
                          previewTalkMode, previewAvatar,
                          previewChatFontSize, previewChatPopupSize,
                          previewChatMaxVisible);
    if (demo) return runDemo();
    if (unregister) {
        // Uninstall helper (see runUnregister): no config, no
        // log file, no adapter -- just SteamVR registration
        // removal. Refuse while the app itself is running:
        // unregistering under it is pointless (it re-registers
        // on next start) and the uninstall script must not
        // delete the folder under a live copy either, so this
        // gets its own exit code (2) for the script to abort
        // on. The probe takes the lock when free, which also
        // blocks a fresh start from re-registering mid-removal.
        std::string exePath = currentExePath(argv[0]);
        std::string exeDir = fs::path(exePath).parent_path().string();
        if (exeDir.empty()) exeDir = ".";
        std::string lockNote;
        if (!acquireSingleInstanceLock(lockNote, 1)) {
            std::fprintf(stderr,
                         "[muse-voice] --unregister: the app is "
                         "running; quit it first, then run "
                         "--unregister again.\n");
            return 2;
        }
        if (!lockNote.empty())
            std::fprintf(stderr,
                         "[muse-voice] --unregister: WARNING: "
                         "single-instance lock unavailable (%s); "
                         "continuing without it.\n",
                         lockNote.c_str());
        return runUnregister(exeDir);
    }

    // Single-instance guard (normal VR run only; see
    // acquireSingleInstanceLock). Taken before the log file is
    // rotated/opened and before any adapter/browser starts, so a
    // duplicate launch touches nothing the running copy owns.
    std::string exePath = currentExePath(argv[0]);
    std::string exeDir = fs::path(exePath).parent_path().string();
    if (exeDir.empty()) exeDir = ".";
    std::string instanceLockNote;
    if (!browserTest && !checkUpdate &&
        !acquireSingleInstanceLock(instanceLockNote)) {
        // stderr is invisible for a dashboard launch, and the
        // log file is not opened yet (by design, above), so
        // without this a refused launch left no trace at all
        // -- the b14 standalone report had a b13 log and no
        // sign the new copy had ever been started. Append
        // (never rotate) one line so the reason is in the
        // file a bug report attaches.
        std::string line =
            "[muse-voice] " +
            std::string(MUSE_VOICE_VERSION_LABEL) +
            ": another copy is already running "
            "(single-instance lock held); exiting this one.\n";
        std::fprintf(stderr, "%s", line.c_str());
        appendLogLine(exeDir, line);
        return 0;
    }
    App app;
    std::string error;
    // a34/a47: log to muse-voice.log next to the exe
    // (UTF-8) only -- no console window. On-device reports
    // attach the file. The previous run is kept as
    // muse-voice.prev.log.
    if (initLogFile(exeDir))
        logPrintf("[muse-voice] %s %s\n[muse-voice] log file: %s "
                  "(previous run: muse-voice.prev.log)\n",
                  appName(), MUSE_VOICE_VERSION_LABEL,
                  logFilePath().c_str());
    else
        logPrintf("[muse-voice] WARNING: could not open a log "
                  "file; logging disabled\n");
    if (!instanceLockNote.empty())
        logPrintf("[muse-voice] WARNING: single-instance lock "
                  "unavailable (%s); running unlocked\n",
                  instanceLockNote.c_str());
    // Default config (a35): the project-name file in the
    // per-user data folder (%LOCALAPPDATA%/
    // SteamVRVoiceInterfaceForMuse on Windows, next to the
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
    // a49: show the last fetched avatar from the first
    // frame. A broken cache loads as nothing (generic mark)
    // and never blocks startup.
    if (app.cfg.browser.detectAvatar) {
        app.avatarCacheFile = avatarCachePath(appDataBaseDir());
        app.cachedAvatar = loadAvatarCache(app.avatarCacheFile);
        if (app.cachedAvatar)
            logPrintf("[muse-voice] avatar cache loaded "
                      "(%dx%d) fp=%08llx from %s; a fresh "
                      "fetch will replace it\n",
                      app.cachedAvatar->width,
                      app.cachedAvatar->height,
                      (unsigned long long)(
                          avatarFingerprint(
                              *app.cachedAvatar) &
                          0xffffffffull),
                      app.avatarCacheFile.c_str());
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

#ifdef _WIN32
// a47: GUI-subsystem entry point (no console window). The
// real logic stays in main() so CLI modes keep argv.
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    return main(__argc, __argv);
}
#endif
