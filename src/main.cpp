// SteamVR Voice Interface for Muse — SteamVR wrist panel.
// (a18: user-visible files carry the project name; identifiers
// SteamVR keys user state by and internal names keep the
// historical kleia spelling. See include/kleia/naming.hpp.)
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

#include "kleia/adapter.hpp"
#include "kleia/branding.hpp"
#include "kleia/browser_adapter.hpp"
#include "kleia/embedded_adapter.hpp"
#include "kleia/config.hpp"
#include "kleia/dashboard.hpp"
#include "kleia/legacy_input.hpp"
#include "kleia/naming.hpp"
#include "kleia/panel.hpp"
#include "kleia/placement.hpp"
#include "kleia/state.hpp"
#include "kleia/updater.hpp"
#ifdef _WIN32
#include "desktop_window.hpp"  // a8, Windows PC only
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

#ifdef KLEIA_HAVE_OPENVR
#include <openvr.h>
#endif

#if defined(_WIN32) && defined(KLEIA_HAVE_OPENVR)
#define KLEIA_HAVE_D3D11 1
#include <d3d11.h>
#include <dxgi.h>
#endif

namespace fs = std::filesystem;
using namespace kleia;

#ifndef KLEIA_VERSION_LABEL
#define KLEIA_VERSION_LABEL "a0-dev"
#endif

namespace {

std::unique_ptr<IAdapter> makeAdapter(const Config& cfg);

struct App {
    Config cfg;
    ConversationState state;
    std::unique_ptr<IAdapter> adapter;
    Panel panel;
    DashboardPanel dashboard;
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
    UpdateManager updater;              // a15: GitHub Releases update
    std::string exePath;                // for relaunch after applying
    bool restartForUpdate = false;      // set by the UPDATE button
    std::string lastUpdateLine;         // dashboard refresh tracking
    bool dirty = true;
    bool dashDirty = true;

    void dispatch(UiEvent ev) {
        AdapterEvent out;
        if (state.apply(ev, out)) adapter->onEvent(out);
        dirty = true;
        dashDirty = true;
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
        if (state.conversationActive())
            adapter->onEvent(AdapterEvent::ConversationStarted);
        if (state.muted()) adapter->onEvent(AdapterEvent::MuteOn);
        dirty = true;
        dashDirty = true;
        std::printf("[kleia] adapter switched to %s\n", name.c_str());
    }
    // a10: switch the Chromium-family browser kind. Each kind has
    // its own dedicated profile and CDP port, so switching means
    // signing in again in the new browser; the old browser window
    // is left running untouched. Recreates the browser adapter
    // when it is the active one.
    void setBrowserKind(const std::string& kind) {
        if (cfg.browser.kind == kind) return;
        cfg.browser.kind = kind;
        std::printf("[kleia] browser kind set to %s (separate "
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
            if (state.muted()) adapter->onEvent(AdapterEvent::MuteOn);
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
        v.subtitle = state.subtitle();
        v.museName = museNameAscii();
        if (v.subtitle == "MUSE IS SPEAKING..." &&
            v.museName != "MUSE")
            v.subtitle = v.museName + " IS SPEAKING...";
        if (adapter) {
            std::string override_ = adapter->subtitleOverride();
            if (!override_.empty()) v.subtitle = override_;
        }
        v.hover = hover.button();
        v.version = KLEIA_VERSION_LABEL;
        v.grabbing = placement.grabbing();
        v.offsetCustomized = placement.isCustomized();
        return v;
    }
    DashboardView dashboardView() const {
        DashboardView v;
        v.museName = museNameAscii();
        v.version = KLEIA_VERSION_LABEL;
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

int runPreview(const std::string& path, const std::string& stateName) {
    App app;
    app.cfg = defaultConfig();
    // Preview only renders pixels: never open a real connection.
    app.adapter = std::make_unique<LoggingAdapter>();
    if (stateName == "dashboard" || stateName == "dashboard-thumb") {
        if (stateName == "dashboard-thumb") {
            std::vector<uint8_t> thumb(
                DashboardPanel::kThumbSize * DashboardPanel::kThumbSize * 4);
            DashboardPanel::renderThumbnail(thumb.data());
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
            app.cfg.update.repo = "owner/steamvr-voice-interface-for-muse";
            app.updater.init(app.cfg.update, KLEIA_VERSION_LABEL, ".");
            app.dashboard.render(app.dashboardView());
            if (!writePng(path, app.dashboard.data(),
                          DashboardPanel::kWidth, DashboardPanel::kHeight))
                return 1;
        }
        std::printf("[kleia] preview written: %s (state=%s)\n", path.c_str(),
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
        std::printf("[kleia] failed to write preview: %s\n", path.c_str());
        return 1;
    }
    std::printf("[kleia] preview written: %s (state=%s)\n", path.c_str(),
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
        std::printf("[kleia][browser-test] connected=%d inCall=%d "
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
        std::printf("[kleia][browser-test] login wait: sign in in "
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
        std::printf("[kleia][browser-test] -> %s\n", toString(ev));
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
    std::printf("[kleia] %s %s\n", appName(), KLEIA_VERSION_LABEL);
    std::printf("[kleia] headless demo: simulated button sequence\n");
    const UiEvent seq[] = {UiEvent::ToggleConversation, UiEvent::TalkPressed,
                           UiEvent::TalkReleased,       UiEvent::ToggleMute,
                           UiEvent::ToggleMute,         UiEvent::TalkPressed,
                           UiEvent::TalkReleased,       UiEvent::ToggleConversation};
    for (UiEvent ev : seq) {
        app.dispatch(ev);
        app.panel.render(app.view());
        std::printf("[kleia] status=%s subtitle=\"%s\"\n",
                    toString(app.state.status()),
                    app.state.subtitle().c_str());
    }
    return 0;
}

#ifdef KLEIA_HAVE_OPENVR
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

#ifdef KLEIA_HAVE_D3D11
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
            std::printf("[kleia] D3D11CreateDevice failed: 0x%08lx\n",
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
            std::printf("[kleia] CreateTexture2D failed: 0x%08lx\n",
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
            std::printf("[kleia] GetSharedHandle failed: 0x%08lx\n",
                        (unsigned long)hr);
            return false;
        }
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
#endif  // KLEIA_HAVE_D3D11

int runOverlay(const std::string& exeDir, const std::string& configPath,
               App& app) {
    vr::EVRInitError err = vr::VRInitError_None;
    vr::VR_Init(&err, vr::VRApplication_Overlay);
    if (err != vr::VRInitError_None) {
        std::printf("[kleia] VR_Init failed: %s\n",
                    vr::VR_GetVRInitErrorAsEnglishDescription(err));
        std::printf("[kleia] Is SteamVR running? (headless: use --demo / "
                    "--preview)\n");
        return 1;
    }
    std::printf("[kleia] %s %s\n", appName(), KLEIA_VERSION_LABEL);
    std::printf("[kleia] OpenVR overlay app started (adapter=%s)\n",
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
        // Relaunch target after applying an update: always the
        // renamed exe, even if this process was started through
        // the legacy-name forwarder.
        app.exePath = installDir + "/" + exeFileName();
        app.updater.init(app.cfg.update, KLEIA_VERSION_LABEL, installDir);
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
    std::printf("[kleia] button input mode: %s\n",
                app.runningInputMode.c_str());

    // Register app manifest (lets SteamVR show bindings when app
    // is off). a18 name first; the legacy alias file (shipped
    // with the new binary_path) is the fallback, and also keeps
    // a pre-a18 SteamVR registration auto-launching this exe.
    // The app_key inside is unchanged, so saved bindings and
    // the auto-launch flag carry over.
    std::string vrmanifest =
        findAsset(exeDir, manifestRelPath(legacyMode));
    if (vrmanifest.empty())
        vrmanifest = findAsset(exeDir, legacyManifestRelPath(legacyMode));
    if (!vrmanifest.empty() && vr::VRApplications()) {
        auto e = vr::VRApplications()->AddApplicationManifest(
            vrmanifest.c_str(), false);
        std::printf("[kleia] AddApplicationManifest -> %d\n", (int)e);
    }

    // SteamVR Input actions (push-to-talk etc.). Absolute path required.
    //
    // Two action sets (a2): conversation actions live in /actions/kleia
    // and are activated at overlay-global priority, so the buttons work
    // even when the laser pointer is NOT on the panel. At priority 0 an
    // overlay app only receives SteamVR Input while it has input focus
    // (laser intersecting the panel), which was the a1 bug: controller
    // buttons did nothing unless pointing at the panel.
    // Panel actions (grab/reset/distance) stay at normal priority in
    // /actions/kleia_panel so e.g. the right trigger is not taken away
    // from the scene app when it is not being used to drag the panel.
    vr::VRActionSetHandle_t actionSet = vr::k_ulInvalidActionSetHandle;
    vr::VRActionSetHandle_t panelActionSet = vr::k_ulInvalidActionSetHandle;
    vr::VRActionHandle_t actTalk = vr::k_ulInvalidActionHandle;
    vr::VRActionHandle_t actToggle = vr::k_ulInvalidActionHandle;
    vr::VRActionHandle_t actMute = vr::k_ulInvalidActionHandle;
    vr::VRActionHandle_t actGrab = vr::k_ulInvalidActionHandle;
    vr::VRActionHandle_t actReset = vr::k_ulInvalidActionHandle;
    vr::VRActionHandle_t actDistance = vr::k_ulInvalidActionHandle;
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
        std::printf("[kleia] legacy polling: action manifest not set, "
                    "buttons are read without consuming them (game "
                    "keeps its buttons).\n");
    } else if (!actions.empty() && vr::VRInput()) {
        auto e = vr::VRInput()->SetActionManifestPath(actions.c_str());
        std::printf("[kleia] SetActionManifestPath(%s) -> %d\n",
                    actions.c_str(), (int)e);
        vr::VRInput()->GetActionSetHandle("/actions/kleia", &actionSet);
        vr::VRInput()->GetActionSetHandle("/actions/kleia_panel",
                                          &panelActionSet);
        vr::VRInput()->GetActionHandle("/actions/kleia/in/push_to_talk",
                                       &actTalk);
        vr::VRInput()->GetActionHandle("/actions/kleia/in/toggle_conversation",
                                       &actToggle);
        vr::VRInput()->GetActionHandle("/actions/kleia/in/toggle_mute",
                                       &actMute);
        vr::VRInput()->GetActionHandle("/actions/kleia_panel/in/grab_panel",
                                       &actGrab);
        vr::VRInput()->GetActionHandle("/actions/kleia_panel/in/reset_placement",
                                       &actReset);
        vr::VRInput()->GetActionHandle("/actions/kleia_panel/in/grab_distance",
                                       &actDistance);
    } else {
        std::printf("[kleia] WARNING: actions.json not found; controller "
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
            std::printf("[kleia] SteamVR global overlay input "
                        "(globalActionSetPriority): %s (err=%d)\n",
                        on ? "ON" : "OFF", (int)serr);
            app.dashDirty = true;
        }
        app.diag.globalInputKnown = known;
        app.diag.globalInputOn = on;
    };
    refreshGlobalInput(true);
    if (app.diag.globalInputOn)
        std::printf(
            "[kleia] NOTE: SteamVR global overlay input is ON. a6 "
            "does not need it (normal-priority actions); leaving it "
            "ON can take bound buttons away from the game in apps "
            "that use the overlay-global priority band. You can "
            "turn it OFF from the Muse dashboard tab.\n");

    vr::VROverlayHandle_t overlay = vr::k_ulOverlayHandleInvalid;
    auto oerr = vr::VROverlay()->CreateOverlay(
        "com.kleia.vr-overlay.panel", appName(), &overlay);
    if (oerr != vr::VROverlayError_None) {
        std::printf("[kleia] CreateOverlay failed: %d\n", (int)oerr);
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
#ifdef KLEIA_HAVE_D3D11
    D3DPanelTexture gpuTexture;
    bool useGpuTexture = gpuTexture.init(Panel::kWidth, Panel::kHeight);
    D3DPanelTexture dashGpuTexture;
    bool useDashGpuTexture =
        dashGpuTexture.init(DashboardPanel::kWidth, DashboardPanel::kHeight);
    if (!useGpuTexture || !useDashGpuTexture)
        std::printf("[kleia] WARNING: D3D11 texture unavailable; falling "
                    "back to SetOverlayRaw (panel may blink on content "
                    "change).\n");
#else
    bool useGpuTexture = false;
    bool useDashGpuTexture = false;
#endif
    auto present = [&](vr::VROverlayHandle_t handle,
                       const uint8_t* data, int w, int h,
                       bool& useGpu
#ifdef KLEIA_HAVE_D3D11
                       ,
                       D3DPanelTexture& gpu
#endif
                       ) {
#ifdef KLEIA_HAVE_D3D11
        if (useGpu) {
            gpu.upload(data, (uint32_t)w);
            vr::Texture_t tex{};
            tex.handle = gpu.sharedHandle;
            tex.eType = vr::TextureType_DXGISharedHandle;
            tex.eColorSpace = vr::ColorSpace_Auto;
            auto e = vr::VROverlay()->SetOverlayTexture(handle, &tex);
            if (e == vr::VROverlayError_None) return;
            std::printf("[kleia] WARNING: SetOverlayTexture failed (%d); "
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
#ifdef KLEIA_HAVE_D3D11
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
    std::printf("[kleia] panel texture path: %s\n",
                useGpuTexture ? "D3D11 shared handle (in-place updates)"
                              : "SetOverlayRaw (fallback)");
    app.wristVisible = app.cfg.startVisible;
    if (app.wristVisible) vr::VROverlay()->ShowOverlay(overlay);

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
#ifdef KLEIA_HAVE_D3D11
                ,
                dashGpuTexture
#endif
        );
    };
    {
        auto derr = vr::VROverlay()->CreateDashboardOverlay(
            "com.kleia.vr-overlay.dashboard", appName(), &dashOverlay,
            &dashThumb);
        if (derr != vr::VROverlayError_None) {
            std::printf("[kleia] WARNING: CreateDashboardOverlay failed "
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
            // Tab icon: static image, uploaded once.
            std::vector<uint8_t> thumb(DashboardPanel::kThumbSize *
                                       DashboardPanel::kThumbSize * 4);
            DashboardPanel::renderThumbnail(thumb.data());
            vr::VROverlay()->SetOverlayRaw(
                dashThumb, thumb.data(), DashboardPanel::kThumbSize,
                DashboardPanel::kThumbSize, 4);
            app.dashboard.render(app.dashboardView());
            presentDashboard();
            app.dashDirty = false;
            std::printf("[kleia] dashboard overlay created: open the "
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
        std::printf("[kleia] restored saved wrist offset\n");
    }
    app.dirty = true;  // view may differ now placement is known
    Transform lastWristPose;  // for endGrab if the pose drops out
    bool haveWristPose = false;
    bool placementDirty = true;  // (re)apply transform to the overlay
    bool laserInteractive = false;  // laser-mouse mode requested (a6)
    enum class GrabSource { None, Mouse, Action };
    GrabSource grabSource = GrabSource::None;
    vr::TrackedDeviceIndex_t grabDevice = vr::k_unTrackedDeviceIndexInvalid;

    auto saveOffset = [&]() {
        if (saveOffsetToConfig(configPath, app.placement.offset()))
            std::printf("[kleia] wrist offset saved to %s\n",
                        configPath.c_str());
        else
            std::printf("[kleia] WARNING: could not save wrist offset "
                        "to %s\n",
                        configPath.c_str());
    };
    auto saveSettings = [&]() {
        app.cfg.startVisible = app.wristVisible;
        if (saveSettingsToConfig(configPath, app.cfg))
            std::printf("[kleia] settings saved to %s\n",
                        configPath.c_str());
        else
            std::printf("[kleia] WARNING: could not save settings "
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
            std::printf("[kleia] grab: pointer pose unavailable\n");
            return;
        }
        app.placement.beginGrab(pointer, currentPanelTransform());
        grabSource = source;
        grabDevice = pointerIdx;
        app.dirty = true;
        std::printf("[kleia] grab started (drag the panel; on release "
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
            std::printf("[kleia] grab cancelled: no wrist pose\n");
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
        std::printf("[kleia] grab ended: new wrist offset "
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
        std::printf("[kleia] wrist offset reset to default\n");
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
                // web connection is selected.
                if (app.cfg.adapter != "browser" &&
                    app.cfg.adapter != "embedded") {
                    app.setAdapter("browser");
                    saveSettings();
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
                    std::printf(
                        "[kleia] wrist panel hand: %s\n",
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
                std::printf("[kleia] panel width: %.2f m\n",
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
                std::printf("[kleia] wrist panel %s\n",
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
                    std::printf(
                        "[kleia] auto-launch with SteamVR: "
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
                    std::printf(
                        "[kleia] button input mode set "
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
                    std::printf(
                        "[kleia] global overlay input "
                        "set to %s via dashboard "
                        "(err=%d)\n",
                        target ? "ON" : "OFF",
                        (int)serr);
                    app.diag.globalInputJustChanged =
                        (serr == vr::VRSettingsError_None);
                    refreshGlobalInput(true);
                    if (target &&
                        app.diag.globalInputOn)
                        std::printf(
                            "[kleia] if buttons are "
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
                        std::printf("[kleia][update] new version "
                                    "launched; exiting this one\n");
                    else
                        std::printf("[kleia][update] applied, but "
                                    "relaunch failed: %s (restart "
                                    "the app manually)\n",
                                    relaunchError.c_str());
                    app.restartForUpdate = true;
                }
                break;
            }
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
        KLEIA_VERSION_LABEL);
    if (desktopWindow->create() && app.cfg.desktopSettingsWindow)
        desktopWindow->show();
#endif

    std::printf("[kleia] panel on %s controller. Ctrl+C to quit.\n",
                app.cfg.hand.c_str());
    std::printf("[kleia] drag: point at the grip bar, hold trigger/grip, "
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
                std::printf("[kleia] wrist controller: %u\n", device);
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
            } else {
                vr::HmdMatrix34_t m{};
                m.m[0][0] = 1; m.m[1][1] = 1; m.m[2][2] = 1;
                m.m[1][3] = 1.35f; m.m[2][3] = -0.8f;
                vr::VROverlay()->SetOverlayTransformAbsolute(
                    overlay, vr::TrackingUniverseStanding, &m);
                std::printf("[kleia] no controller; panel at fixed "
                            "fallback position\n");
            }
        }

        // a6: request laser-mouse mode ONLY while the pointer ray
        // aims at the panel (with enter/exit hysteresis), while
        // grabbing, or while the dashboard is open. The rest of the
        // time the panel is a passive overlay: controller buttons
        // reach this app and the game alike, laser or no laser.
        {
            Transform pointerPose;
            bool havePointer = devicePose(pointerDevice, pointerPose);
            float pw = app.cfg.panelWidthMeters;
            float ph = pw * (float)Panel::kHeight / (float)Panel::kWidth;
            bool aiming =
                havePointer && app.wristVisible &&
                rayIntersectsPanel(pointerPose, currentPanelTransform(),
                                   pw, ph,
                                   laserInteractive ? 1.7f : 1.35f);
            if (aiming != app.diag.aimingAtPanel) {
                app.diag.aimingAtPanel = aiming;
                app.dashDirty = true;
            }
            bool wantInteractive = app.wristVisible &&
                                   (aiming || app.placement.grabbing() ||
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
                if (!laserInteractive && app.hover.clear())
                    app.dirty = true;
                std::printf("[kleia] laser interactive: %s\n",
                            laserInteractive ? "ON (aiming at panel)"
                                             : "OFF (buttons free)");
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
                    std::printf(
                        "[kleia] system event: device=%u button=%s %s "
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
                std::printf("[kleia] legacy %s: %s (raw %s)\n", name,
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
            if (la.grab && !prevLegacyGrab &&
                app.hover.button() == PanelButton::GrabBar)
                beginGrab(pointerDevice, GrabSource::Action);
            if (!la.grab && prevLegacyGrab) endGrab(GrabSource::Action);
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
                active[1].nPriority = 0;
                setCount = 2;
            }
            auto uerr = vr::VRInput()->UpdateActionState(
                active, sizeof(active[0]), setCount);
            static bool loggedUpdateError = false;
            if (uerr != vr::VRInputError_None && !loggedUpdateError) {
                loggedUpdateError = true;
                std::printf("[kleia] WARNING: UpdateActionState -> %d\n",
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
                            std::printf("[kleia] input %s: %s\n", logName,
                                        isActive ? "ACTIVE (buttons "
                                                   "reach the app)"
                                                 : "inactive");
                        }
                    }
                    if (changed) {
                        std::printf("[kleia] input %s: %s\n", logName,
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
                        std::printf(
                            "[kleia][diag] %s active=%d origins=%d "
                            "(err=%d) bindings=%u (err=%d)",
                            name, activeFlag ? 1 : 0, originCount,
                            (int)oe, returned, (int)be);
                        for (uint32_t i = 0; i < returned && i < 4;
                             ++i)
                            std::printf(" [%s -> %s]",
                                        info[i].rchDevicePathName,
                                        info[i].rchInputPathName);
                        std::printf("\n");
                    };
                    char typeBuf[128] = "";
                    vr::ETrackedPropertyError perr =
                        vr::TrackedProp_Success;
                    if (device != vr::k_unTrackedDeviceIndexInvalid)
                        vr::VRSystem()->GetStringTrackedDeviceProperty(
                            device, vr::Prop_ControllerType_String,
                            typeBuf, sizeof(typeBuf), &perr);
                    std::printf(
                        "[kleia][diag] mode=%s priority=100/0 "
                        "laserInteractive=%d dashboard=%d "
                        "globalInput=%s legacyInput=%d "
                        "scenePid=%d wristDevice=%u type=%s\n",
                        app.runningInputMode.c_str(),
                        laserInteractive ? 1 : 0,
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
            if (s && ch && app.hover.button() == PanelButton::GrabBar)
                beginGrab(pointerDevice, GrabSource::Action);
            if (!s && ch) endGrab(GrabSource::Action);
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
                auto m = toVr(app.placement.updateGrab(pointer));
                vr::VROverlay()->SetOverlayTransformAbsolute(
                    overlay, vr::TrackingUniverseStanding, &m);
            } else {
                std::printf("[kleia] grab cancelled: pointer lost\n");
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
                std::printf("[kleia] dashboard %s\n",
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
                // Only a hovered-BUTTON change is a visual change.
                // MouseMove fires constantly from hand tremor;
                // treating every pixel as dirty re-uploaded the
                // overlay texture ~90x/s and flickered (v0.2 bug).
                if (app.hover.update(x, y)) app.dirty = true;
            } else if (event.eventType == vr::VREvent_MouseLeave) {
                if (!app.placement.grabbing() && app.hover.clear())
                    app.dirty = true;
            } else if (event.eventType == vr::VREvent_MouseButtonDown) {
                switch (Panel::hitTest(x, y)) {
                    case PanelButton::GrabBar: {
                        auto idx = event.trackedDeviceIndex;
                        if (idx == vr::k_unTrackedDeviceIndexInvalid)
                            idx = pointerDevice;
                        beginGrab(idx, GrabSource::Mouse);
                        break;
                    }
                    case PanelButton::ResetPlacement:
                        resetPlacement();
                        break;
                    case PanelButton::Talk:
                        app.panelTalkHeld = true;
                        app.dispatch(UiEvent::TalkPressed);
                        break;
                    case PanelButton::ToggleConversation:
                        app.dispatch(UiEvent::ToggleConversation);
                        break;
                    case PanelButton::ToggleMute:
                        app.dispatch(UiEvent::ToggleMute);
                        break;
                    case PanelButton::None: break;
                }
            } else if (event.eventType == vr::VREvent_MouseButtonUp) {
                endGrab(GrabSource::Mouse);
                if (app.panelTalkHeld) {
                    app.panelTalkHeld = false;
                    app.dispatch(UiEvent::TalkReleased);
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
                    if (app.dashHover.update(x, y)) app.dashDirty = true;
                } else if (devent.eventType == vr::VREvent_MouseLeave) {
                    if (app.dashHover.clear()) app.dashDirty = true;
                } else if (devent.eventType ==
                           vr::VREvent_MouseButtonDown) {
                    handleDashboardButton(
                        DashboardPanel::hitTest(x, y));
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
        // Adapter feedback (a8 browser: caption/speaking + status
        // changes observed on the web page).
        {
            std::vector<UiEvent> feedback;
            app.adapter->pollFeedback(feedback);
            for (UiEvent ev : feedback) app.dispatch(ev);
            static std::string lastAdapterStatus;
            std::string status = app.adapter->statusLine() + "|" +
                                 app.adapter->subtitleOverride() +
                                 "|" + app.adapter->museName();
            if (status != lastAdapterStatus) {
                lastAdapterStatus = status;
                app.dirty = true;
                app.dashDirty = true;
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
#endif  // KLEIA_HAVE_OPENVR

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

// a18 rename: when started under the legacy exe name
// (kleia-vr-overlay.exe -- an old shortcut, a pre-a18 SteamVR
// auto-launch registration, or the a17 updater relaunching after
// applying the legacy-name zip) and the renamed exe sits next to
// it, forward to the renamed exe with the same arguments, wait
// for it, and propagate its exit code. The legacy copy therefore
// never runs stale code. Returns -1 to continue in this process
// (normal start, no renamed sibling, forwarding disabled with
// --no-legacy-forward / STEAMVR_VOICE_INTERFACE_NO_LEGACY_FORWARD,
// or the forward itself failed -- running this build beats not
// running at all).
int forwardLegacyExeIfNeeded(int argc, char** argv) {
    for (int i = 1; i < argc; ++i)
        if (std::string(argv[i]) == "--no-legacy-forward") return -1;
    if (std::getenv("STEAMVR_VOICE_INTERFACE_NO_LEGACY_FORWARD"))
        return -1;
    std::string self = currentExePath(argc > 0 ? argv[0] : "");
    if (self.empty()) return -1;
    fs::path selfPath(self);
    fs::path sibling = selfPath.parent_path() / exeFileName();
    std::error_code ec;
    if (!shouldForwardLegacyExe(selfPath.filename().string(),
                                fs::is_regular_file(sibling, ec)))
        return -1;
    std::printf("[kleia] started as %s; forwarding to %s "
                "(--no-legacy-forward runs this copy instead)\n",
                legacyExeFileName(), sibling.string().c_str());
    std::fflush(stdout);
#ifdef _WIN32
    std::wstring cmdLine = quoteArg(sibling.string());
    for (int i = 1; i < argc; ++i) cmdLine += L" " + quoteArg(argv[i]);
    std::vector<wchar_t> cmdBuf(cmdLine.begin(), cmdLine.end());
    cmdBuf.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(widenUtf8(sibling.string()).c_str(),
                        cmdBuf.data(), nullptr, nullptr, FALSE, 0,
                        nullptr, nullptr, &si, &pi)) {
        std::printf("[kleia] forward failed (CreateProcess error %lu); "
                    "running this copy instead\n",
                    (unsigned long)GetLastError());
        return -1;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return (int)code;
#else
    std::vector<char*> args;
    std::string siblingStr = sibling.string();
    args.push_back(siblingStr.data());
    for (int i = 1; i < argc; ++i) args.push_back(argv[i]);
    args.push_back(nullptr);
    execv(siblingStr.c_str(), args.data());
    std::printf("[kleia] forward failed; running this copy instead\n");
    return -1;
#endif
}

}  // namespace

int main(int argc, char** argv) {
    if (int forwarded = forwardLegacyExeIfNeeded(argc, argv);
        forwarded >= 0)
        return forwarded;
    std::string configPath;  // empty = default (see below)
    bool explicitConfig = false;
    std::string previewPath, previewState = "idle";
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
            std::printf("%s %s (%s)\n", appName(), KLEIA_VERSION_LABEL,
                        appBaseName());
            return 0;
        }
        else if (a == "--config" && i + 1 < argc) {
            configPath = argv[++i];
            explicitConfig = true;
        }
        else if (a == "--preview" && i + 1 < argc) previewPath = argv[++i];
        else if (a == "--state" && i + 1 < argc) previewState = argv[++i];
        else if (a == "--help" || a == "-h") {
            std::printf(
                "%s %s\n"
                "steamvr-voice-interface-for-muse [--config FILE] "
                "[--demo] [--version]\n"
                "  default config: steamvr-voice-interface-for-muse.cfg "
                "next to the exe\n"
                "  (a legacy kleia.cfg there is migrated automatically)\n"
                "                 [--browser-test]  (headless CDP check)\n"
                "                 [--check-update]  (GitHub release check;\n"
                "                                    needs update_repo)\n"
                "                 [--preview out.png [--state "
                "idle|listening|speaking|muted|grabbing|dashboard|"
                "dashboard-thumb]]\n",
                appName(), KLEIA_VERSION_LABEL);
            return 0;
        }
    }
    if (!previewPath.empty()) return runPreview(previewPath, previewState);
    if (demo) return runDemo();

    App app;
    std::string error;
    std::string exePath = currentExePath(argv[0]);
    std::string exeDir = fs::path(exePath).parent_path().string();
    if (exeDir.empty()) exeDir = ".";
    // Default config: the project-name file next to the exe,
    // migrating a legacy kleia.cfg on first start (naming.hpp).
    // An explicit --config is used exactly as given.
    std::string cfgToLoad =
        explicitConfig ? configPath
                       : resolveConfigPath(exeDir, ".").path;
    if (!loadConfig(cfgToLoad, app.cfg, error)) {
        std::printf("[kleia] config error: %s\n", error.c_str());
        return 1;
    }
    if (browserTest) return runBrowserTest(app.cfg);
    if (checkUpdate) {
        // Headless a15 check: same code path as the dashboard
        // CHECK UPDATE button, without SteamVR.
        std::error_code ec;
        std::string installDir = fs::absolute(exeDir, ec).string();
        UpdateManager updater;
        updater.init(app.cfg.update, KLEIA_VERSION_LABEL,
                     installDir.empty() ? exeDir : installDir);
        if (!updater.enabled()) {
            std::printf("[kleia][update] disabled: set "
                        "update_repo = owner/repo in %s "
                        "(public GitHub repo; no account needed "
                        "on the app side)\n",
                        configFileName());
            return 1;
        }
        UpdateStatus st = updater.checkSync();
        std::printf("[kleia][update] %s\n", st.message.c_str());
        return st.state == UpdateState::Error ? 1 : 0;
    }
    app.adapter = makeAdapter(app.cfg);

#ifdef KLEIA_HAVE_OPENVR
    return runOverlay(exeDir, cfgToLoad, app);
#else
    std::printf("[kleia] built WITHOUT OpenVR (KLEIA_WITH_OPENVR=OFF or SDK "
                "unavailable).\n[kleia] running headless demo instead.\n");
    return runDemo();
#endif
}
