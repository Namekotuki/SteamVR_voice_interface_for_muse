#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <queue>
#include <string>
#include <thread>
#include <vector>
#include "muse_voice/browser_adapter.hpp"

namespace muse_voice {

// Embedded browser adapter (a14): Muse web inside the app itself,
// instead of driving an external Edge/Chrome/Chromium window over
// CDP (adapter = browser, a8-a13).
//
// Engine choice (see docs/embedded-browser.md for the full
// comparison the user asked for: "Chrome or Firefox based,
// embedded?"):
//   - WebView2 (adopted for Windows): Chromium/Edge engine, but
//     hosted in the app (desktop settings Browser tab, or a
//     separate window) with its own dedicated profile.
//     The Evergreen runtime is preinstalled on Windows 11 and
//     delivered to eligible Windows 10 machines, so the app only
//     ships WebView2Loader.dll (~195 KB) instead of a browser.
//     ExecuteScript runs the exact same in-page JS as the CDP
//     adapter (buildBrowserActionJs), so button lookup, login
//     wait and the a13 PTT mute gate are shared, not forked.
//     No debug port at all: nothing local can drive the profile.
//   - CEF (future / Steam Frame standalone candidate): true
//     Chromium embedding on Windows AND Linux, BSD licensed, but
//     ~120 MB libcef + ~25 MB resources per platform, a separate
//     subprocess executable, and its own update cadence. That is
//     the right shape for SteamOS, wrong for a 1 MB Windows zip.
//   - Firefox/Gecko: no supported desktop embedding exists.
//     GeckoView is Android-only; desktop Firefox is not an
//     embeddable widget. Not viable, however nice it would be.
//
// Honesty notes:
//   - WebView2 is still the Edge/Chromium engine under the hood;
//     what changes is that no Edge window, profile or debug port
//     is involved. The sign-in lives in a dedicated WebView2
//     profile (%LOCALAPPDATA%\SteamVRVoiceInterfaceForMuse\embedded-profile),
//     so first use needs a fresh sign-in + mic permission.
//   - Windows only. On Linux/SteamOS this adapter reports
//     "EMBEDDED: WINDOWS ONLY" and the CDP browser adapter (with
//     Chromium) remains the path until a CEF build exists.

struct EmbeddedConfig {
    // Empty = %LOCALAPPDATA%\SteamVRVoiceInterfaceForMuse\embedded-profile.
    std::string profileDir;
    // Surface the embedded page at startup (desktop settings
    // Browser tab; needed for first sign-in). False starts it
    // parked; opening the Browser tab shows it.
    bool showWindow = true;
    // Microphone permission for the Muse origin:
    //   allow  = auto-allow mic for the configured Muse origin
    //            only (never for other origins/kinds) (default,
    //            a36: with prompt as the default the request
    //            was never answered on device -- the embedded
    //            window sits on the desktop while the user is
    //            in VR, and a dismissed/denied prompt is saved
    //            in the profile, after which getUserMedia
    //            fails silently with no new prompt. The call
    //            UI unmuted but no audio was picked up.)
    //   prompt = WebView2 shows its permission prompt
    //   deny   = always deny (voice will not work; for testing)
    // allow/deny are also written into the profile via
    // ICoreWebView2Profile4::SetPermissionState at startup, so
    // a previously saved deny does not silently win.
    std::string micPermission = "allow";
    // a32: pass --disable-gpu to the WebView2 browser process.
    // A blank/white embedded window with the browser process
    // alive is a known GPU-compositing failure mode on some
    // Windows/GPU-driver combinations; this page (sign-in +
    // voice UI) does not need GPU acceleration, so software
    // rendering is the default. Set embedded_disable_gpu =
    // false to re-enable GPU rendering.
    bool disableGpu = true;
    // a38: mute the embedded browser's audio output
    // (ICoreWebView2_8::put_IsMuted). Default false: the
    // Muse's voice must be audible, and the adapter now
    // explicitly unmutes the webview at startup and logs the
    // document-audio state, after an on-device report of no
    // audible voice. Set embedded_mute_audio = true only to
    // silence the embedded window on purpose. Note WebView2
    // cannot choose the output device: if the log says audio
    // is playing but nothing is heard in the headset, check
    // the Windows default output / SteamVR audio device.
    bool muteAudio = false;
};

// --- Pure helpers (unit-tested, platform independent) ---

// ICoreWebView2::ExecuteScript returns the script result as a
// JSON-encoded value. Our probe script returns a JSON *string*,
// so the result arrives double-encoded: "\"{\\\"ok\\\":true}\"".
// This unwraps one JSON string layer. Returns "" for "null" /
// empty / malformed input, and passes through input that is
// already a bare JSON object (defensive: other engines differ).
std::string unwrapExecuteScriptResult(const std::string& json);

enum class EmbeddedPermission { Default, Allow, Deny };
// Decides a WebView2 PermissionRequested event. kind is the
// COREWEBVIEW2_PERMISSION_KIND value (1 = microphone). Only the
// microphone, only on the configured Muse origin, and only
// when embedded_mic_permission = allow (the a36 default), is
// ever auto-allowed; everything else keeps the runtime prompt.
EmbeddedPermission embeddedPermissionDecision(
    int permissionKind, const std::string& uri,
    const std::string& museUrl, const std::string& micPermission);

// Origin ("https://muse.ai") of a URL, lowercased, or ""
// when unparseable. Used to scope the microphone permission
// (event decision and profile SetPermissionState alike).
std::string embeddedOriginOf(const std::string& url);

// ExecuteScript does not await promises, but the shared probe
// script returns one after a click (it waits for the page to
// settle, a13). This wraps it so the settled JSON lands in
// window.__museVoiceResult, which the host polls. Pure/testable.
std::string buildEmbeddedActionJs(const std::string& action,
                                  const BrowserConfig& cfg);

// a24: same result-slot wrapping for the avatar fetch script
// (buildBrowserAvatarFetchJs), so the embedded connection can
// fetch the connected Muse's avatar exactly like the CDP one.
std::string buildEmbeddedAvatarFetchJs(const std::string& url);
// b2: same wrapping for the live call-screen avatar frame
// capture (buildBrowserLiveAvatarJs).
std::string buildEmbeddedLiveAvatarJs(const BrowserConfig& cfg);
// Chat switching: same wrapping for the shared chat-list
// discovery / new-side-chat scripts (chat_switch.hpp).
std::string buildEmbeddedChatListScanJs(
    const BrowserConfig& cfg, bool openList = true);
std::string buildEmbeddedCreateSideChatJs();
std::string buildEmbeddedChatRowClickJs(
    const std::string& name, const std::string& rowText);

// a31: watchdog for the embedded script slot. ExecuteScript
// does not await promises, so actions park their result in
// window.__museVoiceResult and the host polls it. If the page
// navigates (sign-in redirect, reload) between kick-off and
// poll, that slot is wiped with the old document and the poll
// reads empty forever; a script that fails to parse likewise
// never settles. Either way the single script slot stayed
// occupied and every later action (start, mute, state poll)
// was silently dropped -- the embedded browser looked dead
// while its window was fine. The host therefore abandons a
// result wait after this budget and retries from a clean slot.
double embeddedScriptTimeoutSeconds(bool avatarFetch);
bool embeddedScriptTimedOut(double startedSeconds,
                            double nowSeconds, bool avatarFetch);

// a32: white-screen diagnosis/recovery helpers (pure/testable).
// The embedded window was reported blank white while the
// WebView2 processes were alive, with no way to tell from the
// settings UI whether navigation had even started. These back
// the navigation watchdog, the in-window error page and the
// diagnostic log lines in embedded_webview2.cpp.

// Strip query/fragment (and any userinfo) so a navigation URI
// can be logged without leaking sign-in tokens.
std::string embeddedSanitizeUrlForLog(const std::string& url);
// COREWEBVIEW2_WEB_ERROR_STATUS value -> short ASCII name for
// logs/status (e.g. "CANNOT_CONNECT"). Unknown values map to
// "UNKNOWN(<n>)".
std::string embeddedWebErrorName(int webErrorStatus);
// Self-contained error page shown in the embedded window when
// navigation keeps failing, instead of a blank white window.
// Contains a retry link to the target URL. url/reason are
// HTML-escaped.
std::string embeddedErrorPageHtml(const std::string& url,
                                  const std::string& reason);
// Navigation watchdog: a navigation that has not completed
// within this budget counts as stuck (blank window).
double embeddedNavTimeoutSeconds();
// Bounded automatic navigation retries before the error page
// is shown (the relaunch button always retries immediately).
int embeddedNavMaxAttempts();
bool embeddedNavTimedOut(double startedSeconds, double nowSeconds,
                         bool pending);

// a44: timed-out / error page auto-reload (pure/testable).
// The a43 startup log: navigation completed HTTP 503, two
// ExecuteScript timeouts, then a page reading with no
// buttons at all was accepted as "usable", which reset the
// navigation retry budget -- so the timed-out page sat
// there until the user reloaded by hand. Now a page reading
// only counts as usable when it actually looks like the
// app (sign-in form, call UI, a start button, or at least
// some labelled buttons) and carries no page error; an
// unusable reading schedules a bounded auto-reload with
// backoff, never during a call or sign-in.
bool embeddedPageLooksUsable(const BrowserPageState& page);
int embeddedAutoReloadMaxAttempts();
double embeddedAutoReloadDelaySeconds(int attemptsAlready);
bool embeddedAutoReloadAllowed(int attemptsAlready, bool inCall,
                               bool loginLikely);

// a33: TargetCompatibleBrowserVersion for the WebView2
// environment options. The loader rejects environment
// creation with E_INVALIDARG (0x80070057) when this value is
// null or unparseable, which is exactly what the hand-written
// EnvOptions returned (empty string) from a14 to a32 -- the
// embedded browser therefore never created its environment
// and showed a blank white window. The official
// WebView2EnvironmentOptions.h default is the runtime version
// matching the SDK; CMake extracts that value from the SDK
// header into MUSE_VOICE_WEBVIEW2_TARGET_VERSION. The
// fallback is an old, widely available runtime version.
// True for a dotted numeric version string the loader can
// parse (e.g. "159.0.4402.50"); false for "" / "abc" / "1..2".
bool embeddedWebView2VersionValid(const std::string& v);
// The SDK target version when it validates, else the
// fallback above.
std::string embeddedWebView2TargetVersion();

class EmbeddedAdapter : public IAdapter {
public:
    EmbeddedAdapter(BrowserConfig browser, EmbeddedConfig embedded);
    ~EmbeddedAdapter() override;
    void onEvent(AdapterEvent ev) override;
    std::string name() const override { return "embedded"; }
    void pollFeedback(std::vector<UiEvent>& out) override;
    std::string subtitleOverride() const override;
    std::string statusLine() const override;
    std::string detailLine() const override;
    // Settings UI RELAUNCH BROWSER: show/focus the embedded
    // window (or retry creation if it failed). No tabs can pile
    // up: there is exactly one page, owned by this adapter.
    bool relaunchBrowser() override;
    // a42: Browser tab RELOAD: reload the embedded page (or
    // navigate again when it never became usable). Never
    // reloads during a call -- that would drop the voice
    // connection; the request is logged and ignored then.
    bool reloadBrowser();
    bool requestAvatarRefetch() override;  // b4
    // a42: host the embedded page inside the desktop settings
    // window's Browser tab instead of its own window.
    //   parentHwnd != 0: reparent the WebView2 controller to
    //     that window at (x,y,w,h) in its client coordinates;
    //     visible=false parks the page offscreen at the same
    //     size (other tab / settings window hidden) so the
    //     call and audio keep running untouched.
    //   parentHwnd == 0: separate-window mode (the pre-a42
    //     behaviour); visible shows/focuses that window.
    // Requests are applied on the worker thread; identical
    // consecutive requests are ignored by the caller.
    void setHostWindow(uintptr_t parentHwnd, int x, int y, int w,
                       int h, bool visible);
    std::string museName() const override {
        return status().museName;
    }
    AvatarImagePtr museAvatar() const override {
        return status().avatar;
    }
    AvatarImagePtr liveAvatar() const override {
        BrowserStatus s = status();
        return s.inCall ? s.liveAvatar : nullptr;
    }
    void setCallVolume(int percent) override {
        volumePercent_ = percent < 0 ? 0
                         : percent > 100 ? 100 : percent;
    }
    bool museAvatarProvisional() const override {
        return status().avatarProvisional;
    }
    bool museAvatarSuspectDefault() const override {
        return status().avatarSuspectDefault;
    }
    bool museAvatarAcceptedSuspect() const override {
        return status().avatarAcceptedSuspect;
    }
    void setAvatarAcceptance(
        uint64_t fingerprint, const std::string& name,
        const std::string& source) override {
        std::lock_guard<std::mutex> lock(avatarAcceptMutex_);
        avatarAccept_.setAccepted(fingerprint, name, source);
    }
    uint64_t avatarAcceptedFingerprint() const override {
        std::lock_guard<std::mutex> lock(avatarAcceptMutex_);
        return avatarAccept_.acceptedFingerprint();
    }
    std::string avatarAcceptedName() const override {
        std::lock_guard<std::mutex> lock(avatarAcceptMutex_);
        return avatarAccept_.acceptedName();
    }
    std::string avatarAcceptedSource() const override {
        std::lock_guard<std::mutex> lock(avatarAcceptMutex_);
        return avatarAccept_.acceptedSource();
    }
    bool museThinking() const override {
        return status().thinking;
    }
    std::string avatarDiag() const override {
        return status().avatarDiag;
    }
    std::vector<ChatMessage> chatMessages() const override {
        return status().chatMessages;
    }
    std::string chatDiag() const override {
        return status().chatDiag;
    }
    std::string captionText() const override {
        BrowserStatus s = status();
        return s.inCall ? s.caption : std::string();
    }
    bool pageCallState(bool& inCall,
                       bool& transitionPending) const override {
        BrowserStatus s = status();
        if (!s.connected || !s.pageFound || s.loginLikely)
            return false;
        inCall = s.inCall;
        transitionPending = s.callTransitionPending;
        return true;
    }
    // Chat switching (see IAdapter / chat_switch.hpp),
    // mirrored from the CDP adapter over ExecuteScript.
    void setChatSwitching(bool enabled,
                          const std::string& selectedId) override {
        chatControl_.setSwitching(enabled, selectedId);
    }
    std::vector<ChatEntry> chatEntries() const override {
        return chatControl_.entries();
    }
    std::string currentChatId() const override {
        return chatControl_.currentId();
    }
    bool haveCurrentChat() const override {
        return chatControl_.haveCurrentChat();
    }
    std::string currentChatName() const override {
        return chatControl_.currentChatName();
    }
    bool provisionalNewChat() const override {
        return chatControl_.provisionalNewChat();
    }
    bool requestChatSwitch(const std::string& id) override {
        return chatControl_.requestSwitch(id);
    }
    void setChatSwitching(
        bool enabled, const std::string& selectedId,
        const std::map<std::string, std::string>& knownIds)
        override {
        chatControl_.setSwitching(enabled, selectedId, knownIds);
    }
    bool requestChatSwitchEntry(const ChatEntry& entry) override {
        return chatControl_.requestSwitchEntry(entry);
    }
    std::map<std::string, std::string> chatKnownIds()
        const override {
        return chatControl_.knownIds();
    }
    bool requestCreateSideChat() override;
    void requestChatListRescan() override {
        chatControl_.requestRescan();
    }
    std::string chatSwitchStatus() const override {
        return chatControl_.status();
    }
    bool consumeChatSwitchFallback(
        std::string& failedId) override {
        return chatControl_.consumeFallback(failedId);
    }
    BrowserStatus status() const;

    struct Impl;  // defined in embedded_webview2.cpp

private:
    BrowserConfig browser_;
    EmbeddedConfig embedded_;
    std::atomic<int> volumePercent_{100};  // b2
    std::thread worker_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> showRequested_{false};
    std::atomic<bool> reloadRequested_{false};  // a42
    std::atomic<bool> avatarRefetchRequested_{false};  // b4
    // a42 host request (see setHostWindow), guarded by mutex_;
    // hostSeq_ bumps on every distinct request so the worker
    // applies each change exactly once.
    struct HostRequest {
        uintptr_t parentHwnd = 0;
        int x = 0, y = 0, w = 0, h = 0;
        bool visible = false;
    };
    HostRequest hostRequest_;
    uint64_t hostSeq_ = 0;
    std::mutex mutex_;
    std::queue<AdapterEvent> queue_;
    BrowserStatus status_;
    std::vector<UiEvent> feedback_;
    ChatSwitchControl chatControl_;
    mutable std::mutex avatarAcceptMutex_;
    AvatarAcceptanceTracker avatarAccept_;
    void workerMain();
    void setStatus(const BrowserStatus& s);
    friend struct Impl;
};

}  // namespace muse_voice
