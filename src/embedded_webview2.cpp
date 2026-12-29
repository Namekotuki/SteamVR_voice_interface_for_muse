// Embedded browser host: Windows + WebView2 (a14).
// Compiled only when MUSE_VOICE_WITH_WEBVIEW2=ON (see CMakeLists and
// tools/fetch-webview2.sh). Other builds use the stub worker in
// embedded_adapter.cpp.
//
// Threading: WebView2 is STA/COM. The adapter worker thread owns
// the window and pumps messages; controller events arrive through
// the adapter queue and are drained on a 250 ms timer, the same
// cadence as the CDP adapter. ExecuteScript is asynchronous and
// does not await promises, so actions go through
// buildEmbeddedActionJs (result lands in window.__museVoiceResult)
// and the tick polls for it. At most one script is in flight.
//
// The loader DLL is loaded dynamically from next to the exe, so
// the app still starts and reports a clear error if the DLL or
// the Evergreen runtime is missing. No debug port is opened.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <objbase.h>
#include <WebView2.h>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <functional>
#include <utility>
#include "muse_voice/embedded_adapter.hpp"
#include "muse_voice/log.hpp"
#include "muse_voice/naming.hpp"
#include <filesystem>
#include <vector>

namespace muse_voice {
namespace {

std::wstring widen(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(),
                                (int)s.size(), nullptr, 0);
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(),
                        w.data(), n);
    return w;
}

std::string narrow(const wchar_t* w) {
    if (!w) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0,
                                nullptr, nullptr);
    if (n <= 1) return "";
    std::string s((size_t)n - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr,
                        nullptr);
    return s;
}

std::string exeDir() {
    std::vector<wchar_t> buf(MAX_PATH);
    DWORD n = 0;
    for (;;) {
        n = GetModuleFileNameW(nullptr, buf.data(),
                               (DWORD)buf.size());
        if (n == 0 || n < buf.size()) break;
        buf.resize(buf.size() * 2);
    }
    std::wstring p(buf.data(), n < buf.size() ? n : 0);
    size_t slash = p.find_last_of(L"\\/");
    return narrow(slash == std::wstring::npos
                      ? L"."
                      : p.substr(0, slash).c_str());
}

// a32: keep the profile path wide end to end. The previous
// path went through getenv("LOCALAPPDATA") (ANSI codepage
// bytes) and was then reinterpreted as UTF-8 by widen(), so a
// Windows user name with non-ASCII characters produced a
// mangled profile folder and environment creation could fail
// or use a broken profile -- one blank-window candidate.
std::wstring defaultProfileDirW() {
    DWORD need = GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
    std::vector<wchar_t> buf(need ? need : 1);
    DWORD n = need ? GetEnvironmentVariableW(L"LOCALAPPDATA",
                                            buf.data(), need)
                   : 0;
    std::wstring base =
        (n > 0 && n < need) ? std::wstring(buf.data(), n) : L".";
    // Project-name data folder (see naming.hpp). Pre-a20
    // profiles are not migrated.
    return base +
           L"\\SteamVRVoiceInterfaceForMuse\\embedded-profile";
}

void ensureDirW(const std::wstring& path) {
    std::wstring cur;
    for (size_t i = 0; i < path.size(); ++i) {
        cur += path[i];
        if (path[i] == L'\\' || path[i] == L'/')
            CreateDirectoryW(cur.c_str(), nullptr);
    }
    CreateDirectoryW(path.c_str(), nullptr);
}

template <typename T>
void releaseCom(T*& p) {
    if (p) {
        p->Release();
        p = nullptr;
    }
}

// Minimal COM callback handler (no WRL: its headers are not in
// the MinGW cross toolchain used for releases).
template <typename I, typename Sig>
struct Callback;
template <typename I, typename... A>
struct Callback<I, HRESULT(A...)> : public I {
    std::function<HRESULT(A...)> fn;
    const IID& iid;
    std::atomic<long> refs{1};
    Callback(const IID& i, std::function<HRESULT(A...)> f)
        : fn(std::move(f)), iid(i) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid,
                                             void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == iid) {
            *ppv = static_cast<I*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        long r = --refs;
        if (r == 0) delete this;
        return (ULONG)r;
    }
    HRESULT STDMETHODCALLTYPE Invoke(A... args) override {
        return fn ? fn(args...) : S_OK;
    }
};

template <typename I, typename... A, typename F>
Callback<I, HRESULT(A...)>* makeCallback(const IID& iid, F&& fn) {
    return new Callback<I, HRESULT(A...)>(
        iid, std::function<HRESULT(A...)>(std::forward<F>(fn)));
}

// ICoreWebView2EnvironmentOptions without WRL. Only the browser
// arguments matter here: autoplay so the Muse's voice can play
// without a click in the embedded window (the call itself is
// started from the controller, which the page cannot see as a
// user gesture).
//
// a33 root-cause fix: until a32, get_Language and
// get_TargetCompatibleBrowserVersion both returned an empty
// string. The WebView2 loader parses
// TargetCompatibleBrowserVersion and rejects environment
// creation with E_INVALIDARG (0x80070057) when it is null or
// unparseable -- so CreateCoreWebView2EnvironmentWithOptions
// failed on every attempt since a14, no environment/controller
// was ever created, and the embedded window stayed blank white
// (real-device log a32: runtime detected, then
// "CreateCoreWebView2EnvironmentWithOptions hr=80070057"
// repeating through auto-recovery). The official
// WebView2EnvironmentOptions.h (unusable here: it needs WRL)
// defaults TargetCompatibleBrowserVersion to the runtime
// version matching the SDK and returns nullptr for unset
// strings; mirror that exactly.
struct EnvOptions : public ICoreWebView2EnvironmentOptions {
    std::atomic<long> refs{1};
    std::wstring args =
        L"--autoplay-policy=no-user-gesture-required";
    std::wstring language;  // empty = unset (nullptr)
    std::wstring targetVersion =
        widen(embeddedWebView2TargetVersion());
    bool allowSso = false;
    explicit EnvOptions(bool disableGpu) {
        // a32: blank white window with the browser process
        // alive is a known GPU-compositing failure mode; the
        // sign-in/voice page does not need GPU acceleration.
        if (disableGpu) args += L" --disable-gpu";
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid,
                                             void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown ||
            riid == IID_ICoreWebView2EnvironmentOptions) {
            *ppv = static_cast<ICoreWebView2EnvironmentOptions*>(this);
            AddRef();
            return S_OK;
        }
        // ICoreWebView2EnvironmentOptions2..8 are optional; the
        // loader falls back to defaults when they are absent.
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        long r = --refs;
        if (r == 0) delete this;
        return (ULONG)r;
    }
    // Unset strings must come back as nullptr, not "" (see
    // above: "" is what made the loader reject the options).
    static HRESULT copyOut(const std::wstring& v, LPWSTR* out) {
        if (!out) return E_POINTER;
        if (v.empty()) { *out = nullptr; return S_OK; }
        *out = (LPWSTR)CoTaskMemAlloc((v.size() + 1) * sizeof(wchar_t));
        if (!*out) return E_OUTOFMEMORY;
        memcpy(*out, v.c_str(), (v.size() + 1) * sizeof(wchar_t));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_AdditionalBrowserArguments(
        LPWSTR* v) override { return copyOut(args, v); }
    HRESULT STDMETHODCALLTYPE put_AdditionalBrowserArguments(
        LPCWSTR v) override { args = v ? v : L""; return S_OK; }
    HRESULT STDMETHODCALLTYPE get_Language(LPWSTR* v) override {
        return copyOut(language, v);
    }
    HRESULT STDMETHODCALLTYPE put_Language(LPCWSTR v) override {
        language = v ? v : L"";
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_TargetCompatibleBrowserVersion(
        LPWSTR* v) override { return copyOut(targetVersion, v); }
    HRESULT STDMETHODCALLTYPE put_TargetCompatibleBrowserVersion(
        LPCWSTR v) override {
        targetVersion = v ? v : L"";
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_AllowSingleSignOnUsingOSPrimaryAccount(
        BOOL* v) override {
        if (!v) return E_POINTER;
        *v = allowSso ? TRUE : FALSE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE put_AllowSingleSignOnUsingOSPrimaryAccount(
        BOOL v) override { allowSso = v != FALSE; return S_OK; }
};

using CreateEnvFn = HRESULT(WINAPI*)(
    PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions*,
    ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*);
using BrowserVersionFn = HRESULT(WINAPI*)(PCWSTR, LPWSTR*);

}  // namespace

struct EmbeddedAdapter::Impl {
    EmbeddedAdapter* a;
    HWND hwnd = nullptr;
    HMODULE loader = nullptr;
    CreateEnvFn createEnv = nullptr;
    ICoreWebView2Environment* env = nullptr;
    ICoreWebView2Controller* controller = nullptr;
    ICoreWebView2* webview = nullptr;
    bool creating = false;
    bool createFailed = false;
    // a33: if environment creation with our options object is
    // rejected, retry once with options=nullptr (loader
    // defaults) and stay on that path for the session, instead
    // of auto-recovery repeating the same failing call forever.
    bool envOptionsRejected = false;
    int envAttemptGen = 0;  // stale env-handler guard
    bool scriptInFlight = false;   // ExecuteScript outstanding
    bool awaitingResult = false;   // polling window.__museVoiceResult
    std::string pendingAction;
    // a31: script-slot watchdog (see embedded_adapter.hpp).
    // Generation guards against a stale ExecuteScript callback
    // clearing a newer script's slot after a timeout abandon.
    int scriptGeneration = 0;
    std::chrono::steady_clock::time_point scriptStartedAt =
        std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point awaitingSince =
        std::chrono::steady_clock::now();
    // a31: bounded auto-recovery after environment/controller/
    // process failure, instead of staying dead until the user
    // finds the relaunch button.
    int recoveryAttempts = 0;
    std::chrono::steady_clock::time_point nextRecoveryAt =
        std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point lastDiagLog =
        std::chrono::steady_clock::now() - std::chrono::seconds(60);
    BrowserStatus st;
    MuteGate gate;
    int muteAttempts = 0;
    std::string lastMicGateLabel;  // log transitions only
    // a39: call-audio output unmute repair (see probe).
    int outputAttempts = 0;
    std::chrono::steady_clock::time_point lastOutputEnforce =
        std::chrono::steady_clock::now() -
        std::chrono::seconds(10);
    // a38: desired call state, enforced with retries (see
    // CallGate). lastCallEnforce spaces the clicks;
    // callQueuedLogged keeps the slot-busy note to one line
    // per request.
    CallGate callGate;
    bool callQueuedLogged = false;
    std::chrono::steady_clock::time_point lastCallEnforce =
        std::chrono::steady_clock::now() - std::chrono::seconds(10);
    std::string lastAudioDiagLog;
    ICoreWebView2_8* webview8 = nullptr;  // IsMuted / audio diag
    bool prevInCall = false;
    std::string lastButtonsLog;
    std::string lastCaption;
    std::string lastChatDiagLog;  // a25
    bool speaking = false;
    std::chrono::steady_clock::time_point lastPoll =
        std::chrono::steady_clock::now() - std::chrono::seconds(10);
    std::chrono::steady_clock::time_point lastMuteEnforce =
        std::chrono::steady_clock::now() - std::chrono::seconds(10);
    std::chrono::steady_clock::time_point lastCaptionChange =
        std::chrono::steady_clock::now();
    // a24 avatar fetch bookkeeping (URLs worker-private).
    std::string avatarWantedUrl, avatarFetchedUrl, avatarTriedUrl;
    std::string avatarWantedSource;
    int avatarAttempts = 0;
    std::chrono::steady_clock::time_point lastAvatarTry =
        std::chrono::steady_clock::now() - std::chrono::seconds(3600);
    std::string lastAvatarDiagLog;
    std::string lastNameDiagLog;  // a49: title -> name verdict
    bool avatarRescanPending = false;  // a49: usable-edge rescan
    // b2: live call-screen avatar frame (chat-log column).
    std::chrono::steady_clock::time_point lastLiveAvatar =
        std::chrono::steady_clock::now() - std::chrono::seconds(10);
    bool liveAvatarOk = false;
    bool avatarNameKnown = false;  // b1: see browser adapter
    // b3: default-avatar suspicion / verification (see
    // browser adapter / avatar.hpp).
    uint64_t avatarEarlyFingerprint = 0;
    uint64_t avatarFingerprintSeen = 0;
    int avatarSameVerifyCount = 0;
    std::chrono::steady_clock::time_point lastAvatarFetchOk =
        std::chrono::steady_clock::now() -
        std::chrono::seconds(3600);
    // a32: navigation / white-screen tracking. pageUsable
    // becomes true once a page-state poll has succeeded; only
    // before that may the watchdog retry navigation or show
    // the in-window error page (never hijack a sign-in the
    // user is typing into, or a call).
    bool pageUsable = false;
    bool navPending = false;
    bool showingErrorPage = false;
    bool errorPageDue = false;  // deferred to tick()
    bool awaitingPageState = false;
    int navAttempts = 0;
    // a44: timed-out / error page auto-reload. Bounded
    // attempts with backoff between healthy page readings;
    // never during a call or sign-in. autoReloadOwnsRetry
    // keeps the older navigation retry from double-reloading
    // alongside it.
    int autoReloadAttempts = 0;
    bool autoReloadPending = false;
    bool autoReloadOwnsRetry = false;
    bool autoReloadGaveUpLogged = false;
    std::string autoReloadReason;
    std::chrono::steady_clock::time_point nextAutoReloadAt{};
    int consecutiveScriptTimeouts = 0;
    std::chrono::steady_clock::time_point navStartedAt =
        std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point navCompletedAt =
        std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point nextNavRetryAt =
        std::chrono::steady_clock::now() +
        std::chrono::seconds(3600);
    std::chrono::steady_clock::time_point lastBoundsCheck =
        std::chrono::steady_clock::now() -
        std::chrono::seconds(60);
    std::string lastNavError;
    // a42: Browser-tab hosting. hostParent != nullptr means
    // the controller is reparented into the desktop settings
    // window at hostRect (its client coordinates); when the
    // tab is not showing, the page is parked offscreen at the
    // same size with IsVisible still TRUE, so the call/audio
    // are never suspended by a tab switch. hostParent ==
    // nullptr is the pre-a42 separate window.
    HWND hostParent = nullptr;
    RECT hostRect{0, 0, 960, 608};
    bool hostVisible = false;
    uint64_t appliedHostSeq = 0;
    bool hostApplyFailed = false;  // fell back to separate
    // Chat switching (chat_switch.hpp), mirrored from the
    // CDP adapter. Inert while disabled.
    ChatSwitchTracker chatTracker;
    bool chatSwitchNeeded = false;
    int chatNavAttempts = 0;
    std::chrono::steady_clock::time_point chatNavRetryAt =
        std::chrono::steady_clock::now();
    bool chatWaitingLogged = false;
    bool chatCreateQueued = false;
    bool chatRowQueued = false;
    ChatEntry chatRowEntry;
    std::vector<std::string> chatCreateBeforeIds;
    std::string chatCreateReturnId;
    ChatListScanScheduler chatScan;
    std::string lastChatScanLog;
    bool chatRetainedLogged = false;
    double lastChatScanDecisionLog = 0;
    bool chatCreatePreScanDone = false;
    double chatCreateQueuedAt = 0;

    explicit Impl(EmbeddedAdapter* adapter) : a(adapter) {
        st.browserName = "WEBVIEW2";
        st.error = "STARTING";
    }

    // a44: publish call-transition-pending for UI sync.
    void syncCallGateStatus() {
        st.callTransitionPending =
            callGate.transitionPending(st.inCall);
    }

    void resetAutoReload() {
        autoReloadAttempts = 0;
        autoReloadPending = false;
        autoReloadOwnsRetry = false;
        autoReloadGaveUpLogged = false;
        consecutiveScriptTimeouts = 0;
    }

    // a44: schedule one bounded auto-reload for a timed-out /
    // error / unusable page. Repeated detections while one
    // is already pending do not stack or push the time out.
    void scheduleAutoReload(const std::string& reason) {
        if (autoReloadPending) return;
        if (!embeddedAutoReloadAllowed(autoReloadAttempts,
                                       st.inCall,
                                       st.loginLikely)) {
            if (!st.inCall && !st.loginLikely &&
                !autoReloadGaveUpLogged) {
                autoReloadGaveUpLogged = true;
                log("page still unusable (%s) after %d auto "
                    "reloads; giving up (manual reload in the "
                    "browser tab still works)",
                    reason.c_str(), autoReloadAttempts);
            }
            return;
        }
        double delay =
            embeddedAutoReloadDelaySeconds(autoReloadAttempts);
        autoReloadPending = true;
        autoReloadOwnsRetry = true;
        autoReloadReason = reason;
        nextAutoReloadAt = std::chrono::steady_clock::now() +
                           std::chrono::milliseconds(
                               (int)(delay * 1000.0));
        // Supersede the navigation retry: one owner only.
        nextNavRetryAt = std::chrono::steady_clock::now() +
                         std::chrono::hours(24);
        log("page timed out / unusable detected (%s); auto "
            "reload in %ds (attempt %d/%d)",
            reason.c_str(), (int)delay, autoReloadAttempts + 1,
            embeddedAutoReloadMaxAttempts());
    }

    // a44: two script timeouts in a row with no usable page
    // reading between them is the timed-out-page shape from
    // the a43 log, even if no error text is visible.
    void noteScriptTimeout() {
        ++consecutiveScriptTimeouts;
        if (consecutiveScriptTimeouts >= 2 && !pageUsable)
            scheduleAutoReload("script-timeout");
    }

    void log(const char* fmt, ...) {
        char buf[1024];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        logPrintf("[muse-voice][adapter:embedded] %s\n", buf);
        std::fflush(stdout);
    }

    static double chatNowSeconds() {
        return std::chrono::duration<double>(
                   std::chrono::steady_clock::now()
                       .time_since_epoch())
            .count();
    }
    std::string effectiveUrl() {
        return effectiveChatUrl(a->browser_.url,
                                chatTracker.enabled(),
                                chatTracker.selectedId());
    }
    void publishChat() {
        a->chatControl_.publish(chatTracker.snapshot());
        std::string failedId;
        if (chatTracker.takeFallback(failedId)) {
            a->chatControl_.pushFallback(failedId);
            log("chat switch to %s fell back to %s (thread "
                "redirected away: deleted / archived / no "
                "access)",
                failedId.empty() ? "(main)" : failedId.c_str(),
                chatTracker.currentId().empty()
                    ? "(main)"
                    : chatTracker.currentId().c_str());
        }
    }
    void drainChatCommands() {
        auto now = std::chrono::steady_clock::now();
        for (const ChatSwitchCommand& cmd :
             a->chatControl_.drainCommands()) {
            switch (cmd.type) {
                case ChatSwitchCommand::Type::SetSwitching:
                    chatTracker.setKnownIds(cmd.knownIds);
                    if (chatTracker.setSwitching(cmd.enabled,
                                                 cmd.id)) {
                        chatSwitchNeeded = true;
                        chatNavAttempts = 0;
                        chatScan.requestImmediate();
                        log("chat switching %s selected=%s "
                            "effective=%s",
                            cmd.enabled ? "enabled" : "disabled",
                            cmd.id.empty() ? "(main)"
                                           : cmd.id.c_str(),
                            effectiveUrl().c_str());
                    }
                    break;
                case ChatSwitchCommand::Type::Switch:
                    if (!cmd.entry.main && cmd.entry.id.empty() &&
                        !cmd.entry.name.empty()) {
                        if (chatTracker.requestSwitchRow(
                                cmd.entry)) {
                            chatRowEntry = cmd.entry;
                            chatRowQueued = true;
                            log("chat switch by row: %s",
                                cmd.entry.name.c_str());
                        }
                        break;
                    }
                    if (chatTracker.requestSwitch(cmd.id)) {
                        chatSwitchNeeded = true;
                        chatNavAttempts = 0;
                        log("chat switch requested: %s",
                            cmd.id.empty() ? "(main)"
                                           : cmd.id.c_str());
                    } else {
                        log("chat switch refused: %s (%s)",
                            cmd.id.empty() ? "(main)"
                                           : cmd.id.c_str(),
                            chatTracker.status().c_str());
                    }
                    break;
                case ChatSwitchCommand::Type::Create:
                    chatCreateQueued = true;
                    chatCreatePreScanDone = false;
                    chatCreateQueuedAt = chatNowSeconds();
                    if (chatTracker.entries().size() <= 1)
                        chatScan.requestImmediate();
                    break;
                case ChatSwitchCommand::Type::Rescan:
                    chatScan.requestImmediate();
                    log("chat-list rescan requested (UI)");
                    break;
            }
            publishChat();
        }
        if (chatTracker.checkTimeouts(chatNowSeconds()))
            publishChat();
    }

    void fail(const std::string& error, const std::string& detail) {
        chatTracker.noteDisconnected();
        if (chatTracker.enabled()) chatSwitchNeeded = true;
        publishChat();
        st.connected = false;
        st.inCall = false;
        st.error = error;
        st.detail = detail;
        a->setStatus(st);
        log("error: %s (%s)", error.c_str(), detail.c_str());
        // a31: retry creation a few times with a cooldown. A
        // transient profile lock (previous instance still
        // shutting down) or a crashed browser process should
        // heal on its own; the relaunch button remains as the
        // manual path and resets the budget.
        if (recoveryAttempts < 3) {
            nextRecoveryAt = std::chrono::steady_clock::now() +
                             std::chrono::seconds(3);
            log("auto-recovery %d/3 in ~3s (or press relaunch)",
                recoveryAttempts + 1);
        }
    }

    // Abandon the script slot (timeout / navigation / process
    // failure). Bumping the generation makes any late
    // ExecuteScript callback a no-op.
    void abandonScriptSlot(const char* why) {
        if (scriptInFlight || awaitingResult)
            log("script slot abandoned (%s): action=%s "
                "inFlight=%d awaiting=%d",
                why, pendingAction.c_str(),
                scriptInFlight ? 1 : 0, awaitingResult ? 1 : 0);
        ++scriptGeneration;
        scriptInFlight = false;
        awaitingResult = false;
        pendingAction.clear();
    }

    // a32: (re)apply bounds + visibility and log what the
    // controller actually reports. A controller created (or
    // left) while its window was hidden, or with stale/empty
    // bounds, renders as a blank white window even though the
    // browser process and page are fine; nothing previously
    // re-applied IsVisible when the window was shown again.
    // Desired controller bounds for the current host mode.
    RECT desiredBounds() {
        if (hostParent) {
            if (hostVisible) return hostRect;
            long w = hostRect.right - hostRect.left;
            long h = hostRect.bottom - hostRect.top;
            if (w <= 0) w = 960;
            if (h <= 0) h = 608;
            return RECT{-10000, -10000, -10000 + w, -10000 + h};
        }
        RECT rc{};
        if (hwnd) GetClientRect(hwnd, &rc);
        return rc;
    }

    // a42: (re)parent the controller per the latest host
    // request and apply bounds/visibility. Falls back to the
    // separate window (with a log line) if WebView2 refuses
    // the desktop settings window as parent.
    void applyHost(const char* why) {
        if (!controller) return;
        HWND parent = hostParent ? hostParent : hwnd;
        if (!parent) return;
        HRESULT hr = controller->put_ParentWindow(parent);
        if (FAILED(hr) && hostParent) {
            log("host: put_ParentWindow(desktop settings) "
                "hr=%08lx (%s); falling back to separate "
                "window",
                (unsigned long)hr, why);
            hostParent = nullptr;
            hostApplyFailed = true;
            parent = hwnd;
            hr = controller->put_ParentWindow(parent);
        } else if (SUCCEEDED(hr)) {
            hostApplyFailed = false;
        }
        if (hostParent) {
            if (hwnd) ShowWindow(hwnd, SW_HIDE);
        } else if (hostVisible && hwnd) {
            ShowWindow(hwnd, SW_SHOW);
            SetForegroundWindow(hwnd);
        } else if (hwnd) {
            ShowWindow(hwnd, SW_HIDE);
        }
        RECT rc = desiredBounds();
        controller->put_Bounds(rc);
        // IsVisible stays TRUE in every mode: hiding is done
        // by parking offscreen / hiding the separate window,
        // never by suspending the page (call audio).
        controller->put_IsVisible(TRUE);
        controller->NotifyParentWindowPositionChanged();
        log("host: %s parent=%s visible=%d bounds=%ld,%ld-%ld,%ld "
            "hr=%08lx",
            why, hostParent ? "desktop-settings-tab" : "separate",
            hostVisible ? 1 : 0, rc.left, rc.top, rc.right,
            rc.bottom, (unsigned long)hr);
    }

    // Pull the latest host request from the adapter (main
    // thread writes it via setHostWindow every frame; only
    // distinct requests bump the sequence).
    void applyHostRequest() {
        EmbeddedAdapter::HostRequest req;
        uint64_t seq;
        {
            std::lock_guard<std::mutex> lock(a->mutex_);
            req = a->hostRequest_;
            seq = a->hostSeq_;
        }
        if (seq == appliedHostSeq) return;
        appliedHostSeq = seq;
        hostParent = (HWND)(uintptr_t)req.parentHwnd;
        hostRect = RECT{req.x, req.y, req.x + req.w, req.y + req.h};
        hostVisible = req.visible;
        if (controller)
            applyHost("host-request");
        else
            log("host: request stored until controller ready "
                "(parent=%s visible=%d)",
                hostParent ? "desktop-settings-tab" : "separate",
                hostVisible ? 1 : 0);
    }

    void refreshController(const char* why, bool forceLog) {
        if (!controller || !hwnd) return;
        RECT rc = desiredBounds();
        RECT b{};
        controller->get_Bounds(&b);
        BOOL vis = FALSE;
        controller->get_IsVisible(&vis);
        HWND parent = nullptr;
        controller->get_ParentWindow(&parent);
        HWND wantParent = hostParent ? hostParent : hwnd;
        bool mismatch = b.left != rc.left || b.top != rc.top ||
                        b.right != rc.right ||
                        b.bottom != rc.bottom || !vis ||
                        parent != wantParent;
        if (mismatch || forceLog)
            log("controller refresh (%s): host=%s "
                "desired=%ld,%ld-%ld,%ld "
                "bounds=%ld,%ld-%ld,%ld visible=%d "
                "windowVisible=%d%s",
                why, hostParent ? "tab" : "separate", rc.left,
                rc.top, rc.right, rc.bottom, b.left, b.top,
                b.right, b.bottom, vis ? 1 : 0,
                IsWindowVisible(hwnd) ? 1 : 0,
                mismatch ? " (fixing)" : "");
        if (parent != wantParent) {
            applyHost(why);
            return;
        }
        controller->put_Bounds(rc);
        controller->put_IsVisible(TRUE);
        controller->NotifyParentWindowPositionChanged();
    }

    void showWindow() {
        if (!hwnd) return;
        if (hostParent) {
            // Hosted in the Browser tab: the shell switches
            // the tab / shows the desktop settings window;
            // just make sure the controller placement is fresh.
            refreshController("show-window-hosted", true);
            return;
        }
        ShowWindow(hwnd, SW_SHOW);
        SetForegroundWindow(hwnd);
        refreshController("show-window", true);
    }

    // a32: navigateTo/onNavFailure/showErrorPage are defined
    // below (in-class definitions see the whole class).

    bool loadLoader() {
        if (loader) return createEnv != nullptr;
        std::string path = exeDir() + "\\WebView2Loader.dll";
        loader = LoadLibraryW(widen(path).c_str());
        if (!loader) {
            fail("WEBVIEW2 LOADER MISSING",
                 "WEBVIEW2LOADER.DLL NEXT TO EXE?");
            return false;
        }
        createEnv = (CreateEnvFn)GetProcAddress(
            loader, "CreateCoreWebView2EnvironmentWithOptions");
        auto versionFn = (BrowserVersionFn)GetProcAddress(
            loader, "GetAvailableCoreWebView2BrowserVersionString");
        if (!createEnv) {
            fail("WEBVIEW2 LOADER BAD", "ENTRY POINT NOT FOUND");
            return false;
        }
        if (versionFn) {
            LPWSTR ver = nullptr;
            HRESULT hr = versionFn(nullptr, &ver);
            if (SUCCEEDED(hr) && ver) {
                log("WebView2 runtime %s", narrow(ver).c_str());
                CoTaskMemFree(ver);
            } else {
                fail("WEBVIEW2 RUNTIME MISSING",
                     "INSTALL EDGE WEBVIEW2 RUNTIME");
                return false;
            }
        }
        return true;
    }

    void createEnvironment() {
        if (creating || webview) return;
        if (!loadLoader()) {
            createFailed = true;
            return;
        }
        // a31: a previous controller failure may leave an
        // environment behind; do not leak/stack a second one.
        if (env && !webview) releaseCom(env);
        creating = true;
        createFailed = false;
        std::wstring profile =
            a->embedded_.profileDir.empty()
                ? defaultProfileDirW()
                : widen(a->embedded_.profileDir);
        ensureDirW(profile);
        attemptCreateEnvironment(profile, !envOptionsRejected);
    }

    // One CreateCoreWebView2EnvironmentWithOptions attempt.
    // withOptions=false passes options=nullptr (loader
    // defaults: no autoplay argument, GPU rendering on) as the
    // a33 fallback when the options object is rejected.
    void attemptCreateEnvironment(const std::wstring& profile,
                                  bool withOptions) {
        int gen = ++envAttemptGen;
        EnvOptions* options =
            withOptions ? new EnvOptions(a->embedded_.disableGpu)
                        : nullptr;
        log("creating environment: browserExecutableFolder=null "
            "userDataFolder=%s options=%s args=%s language=%s "
            "targetCompatibleBrowserVersion=%s disableGpu=%d",
            narrow(profile.c_str()).c_str(),
            withOptions ? "custom" : "null (loader defaults)",
            options ? narrow(options->args.c_str()).c_str() : "-",
            options && !options->language.empty()
                ? narrow(options->language.c_str()).c_str()
                : "(unset)",
            options
                ? narrow(options->targetVersion.c_str()).c_str()
                : "-",
            a->embedded_.disableGpu ? 1 : 0);
        auto* handler = makeCallback<
            ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
            HRESULT, ICoreWebView2Environment*>(
            IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
            [this, profile, withOptions, gen](
                HRESULT hr, ICoreWebView2Environment* e) {
                if (gen != envAttemptGen) {
                    log("stale environment handler ignored "
                        "(hr=%08lx)", (unsigned long)hr);
                    return S_OK;
                }
                if (FAILED(hr) || !e) {
                    onEnvCreateFailed(hr, profile, withOptions);
                    return S_OK;
                }
                env = e;
                env->AddRef();
                log("environment created hr=%08lx; creating "
                    "controller (window client=%ldx%ld "
                    "visible=%d)",
                    (unsigned long)hr,
                    [&] {
                        RECT rc{};
                        if (hwnd) GetClientRect(hwnd, &rc);
                        return rc.right - rc.left;
                    }(),
                    [&] {
                        RECT rc{};
                        if (hwnd) GetClientRect(hwnd, &rc);
                        return rc.bottom - rc.top;
                    }(),
                    hwnd && IsWindowVisible(hwnd) ? 1 : 0);
                createController();
                return S_OK;
            });
        HRESULT hr = createEnv(nullptr, profile.c_str(), options,
                               handler);
        log("CreateCoreWebView2EnvironmentWithOptions hr=%08lx "
            "(options=%s)",
            (unsigned long)hr, withOptions ? "custom" : "null");
        if (options) options->Release();
        handler->Release();
        if (FAILED(hr)) onEnvCreateFailed(hr, profile, withOptions);
    }

    void onEnvCreateFailed(HRESULT hr, const std::wstring& profile,
                           bool withOptions) {
        if (withOptions && !envOptionsRejected) {
            // a33: do not let auto-recovery repeat the identical
            // rejected call; fall back to loader defaults once
            // and stay there for the session.
            envOptionsRejected = true;
            log("environment creation with custom options failed "
                "hr=%08lx; retrying with options=null (loader "
                "defaults; autoplay argument and --disable-gpu "
                "will not apply)",
                (unsigned long)hr);
            attemptCreateEnvironment(profile, false);
            return;
        }
        creating = false;
        createFailed = true;
        char buf[64];
        snprintf(buf, sizeof(buf), "ENV CREATE FAILED %08lx",
                 (unsigned long)hr);
        fail(buf, "RELAUNCH = RETRY");
    }

    void createController() {
        auto* handler = makeCallback<
            ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,
            HRESULT, ICoreWebView2Controller*>(
            IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler,
            [this](HRESULT hr, ICoreWebView2Controller* c) {
                creating = false;
                if (FAILED(hr) || !c) {
                    createFailed = true;
                    char buf[64];
                    snprintf(buf, sizeof(buf),
                             "CONTROLLER FAILED %08lx",
                             (unsigned long)hr);
                    fail(buf, "RELAUNCH = RETRY");
                    return S_OK;
                }
                controller = c;
                controller->AddRef();
                onControllerReady();
                return S_OK;
            });
        HRESULT hr = env->CreateCoreWebView2Controller(hwnd, handler);
        log("CreateCoreWebView2Controller hr=%08lx",
            (unsigned long)hr);
        handler->Release();
        if (FAILED(hr)) {
            creating = false;
            createFailed = true;
            fail("CONTROLLER FAILED", "RELAUNCH = RETRY");
        }
    }


    // a36: write the configured microphone permission into
    // the profile up front (allow/deny modes). On device the
    // call UI unmuted but no audio was picked up: with the
    // old prompt default the WebView2 prompt sits in the
    // desktop window while the user is in VR, and a
    // dismissed/denied prompt is saved in the profile --
    // after that getUserMedia fails silently and
    // PermissionRequested may not even fire again, so merely
    // answering the event is not enough to recover. Setting
    // the state here overrides any saved answer. prompt mode
    // leaves the profile alone (the runtime prompts).
    void applyMicPermissionState() {
        std::string mode = a->embedded_.micPermission;
        for (char& c : mode)
            c = (char)std::tolower((unsigned char)c);
        if (mode != "allow" && mode != "deny") {
            log("mic permission mode=%s (runtime prompt; "
                "profile state left as-is)",
                mode.c_str());
            return;
        }
        std::string origin = embeddedOriginOf(a->browser_.url);
        if (origin.empty()) {
            log("mic permission: no origin in url=%s; "
                "cannot preset profile state",
                a->browser_.url.c_str());
            return;
        }
        ICoreWebView2_13* wv13 = nullptr;
        if (FAILED(webview->QueryInterface(
                IID_ICoreWebView2_13, (void**)&wv13)) ||
            !wv13) {
            log("mic permission: ICoreWebView2_13 unavailable; "
                "relying on PermissionRequested only");
            return;
        }
        ICoreWebView2Profile* profile = nullptr;
        HRESULT hr = wv13->get_Profile(&profile);
        wv13->Release();
        if (FAILED(hr) || !profile) {
            log("mic permission: get_Profile hr=%08lx",
                (unsigned long)hr);
            return;
        }
        ICoreWebView2Profile4* profile4 = nullptr;
        hr = profile->QueryInterface(
            IID_ICoreWebView2Profile4, (void**)&profile4);
        profile->Release();
        if (FAILED(hr) || !profile4) {
            log("mic permission: ICoreWebView2Profile4 "
                "unavailable hr=%08lx; relying on "
                "PermissionRequested only",
                (unsigned long)hr);
            return;
        }
        COREWEBVIEW2_PERMISSION_STATE state =
            mode == "allow"
                ? COREWEBVIEW2_PERMISSION_STATE_ALLOW
                : COREWEBVIEW2_PERMISSION_STATE_DENY;
        auto* done = makeCallback<
            ICoreWebView2SetPermissionStateCompletedHandler,
            HRESULT>(
            IID_ICoreWebView2SetPermissionStateCompletedHandler,
            [this, mode, origin](HRESULT errorCode) {
                log("mic permission profile state set: "
                    "mode=%s origin=%s hr=%08lx",
                    mode.c_str(), origin.c_str(),
                    (unsigned long)errorCode);
                return S_OK;
            });
        hr = profile4->SetPermissionState(
            COREWEBVIEW2_PERMISSION_KIND_MICROPHONE,
            widen(origin).c_str(), state, done);
        log("mic permission preset: mode=%s origin=%s "
            "SetPermissionState hr=%08lx",
            mode.c_str(), origin.c_str(), (unsigned long)hr);
        done->Release();
        profile4->Release();
    }

    void onControllerReady() {
        controller->get_CoreWebView2(&webview);
        if (!webview) {
            createFailed = true;
            fail("NO WEBVIEW", "RELAUNCH = RETRY");
            return;
        }
        // a42: honour a Browser-tab host request that arrived
        // before the controller existed.
        applyHostRequest();
        applyHost("controller-ready");

        ICoreWebView2Settings* settings = nullptr;
        if (SUCCEEDED(webview->get_Settings(&settings)) && settings) {
            settings->put_IsScriptEnabled(TRUE);
            settings->put_AreDefaultContextMenusEnabled(TRUE);
            settings->put_IsStatusBarEnabled(FALSE);
            settings->Release();
        }

        // a38: audio output. On device the Muse's voice was
        // not audible in the embedded browser. The autoplay
        // argument is already passed (see EnvOptions), so make
        // sure the WebView2 itself is not muted (IsMuted is a
        // per-webview switch nothing previously touched or
        // logged) and log document-audio state changes: if
        // the log says audio is playing but nothing is heard,
        // the sound is routed to another Windows output
        // device, which WebView2 cannot select.
        if (SUCCEEDED(webview->QueryInterface(
                IID_ICoreWebView2_8, (void**)&webview8)) &&
            webview8) {
            BOOL wasMuted = FALSE;
            webview8->get_IsMuted(&wasMuted);
            HRESULT muteHr = webview8->put_IsMuted(
                a->embedded_.muteAudio ? TRUE : FALSE);
            BOOL isMuted = FALSE, playing = FALSE;
            webview8->get_IsMuted(&isMuted);
            webview8->get_IsDocumentPlayingAudio(&playing);
            log("audio output: webviewMuted was=%d now=%d "
                "(embedded_mute_audio=%d, put_IsMuted hr=%08lx) "
                "documentPlayingAudio=%d",
                wasMuted ? 1 : 0, isMuted ? 1 : 0,
                a->embedded_.muteAudio ? 1 : 0,
                (unsigned long)muteHr, playing ? 1 : 0);
            EventRegistrationToken audioToken{};
            auto* playingChanged = makeCallback<
                ICoreWebView2IsDocumentPlayingAudioChangedEventHandler,
                ICoreWebView2*, IUnknown*>(
                IID_ICoreWebView2IsDocumentPlayingAudioChangedEventHandler,
                [this](ICoreWebView2*, IUnknown*) {
                    BOOL nowPlaying = FALSE, nowMuted = FALSE;
                    if (webview8) {
                        webview8->get_IsDocumentPlayingAudio(
                            &nowPlaying);
                        webview8->get_IsMuted(&nowMuted);
                    }
                    log("audio output: documentPlayingAudio=%d "
                        "webviewMuted=%d",
                        nowPlaying ? 1 : 0, nowMuted ? 1 : 0);
                    return S_OK;
                });
            webview8->add_IsDocumentPlayingAudioChanged(
                playingChanged, &audioToken);
            playingChanged->Release();
            auto* mutedChanged = makeCallback<
                ICoreWebView2IsMutedChangedEventHandler,
                ICoreWebView2*, IUnknown*>(
                IID_ICoreWebView2IsMutedChangedEventHandler,
                [this](ICoreWebView2*, IUnknown*) {
                    BOOL nowMuted = FALSE;
                    if (webview8)
                        webview8->get_IsMuted(&nowMuted);
                    log("audio output: webviewMuted changed to "
                        "%d", nowMuted ? 1 : 0);
                    return S_OK;
                });
            webview8->add_IsMutedChanged(mutedChanged,
                                         &audioToken);
            mutedChanged->Release();
        } else {
            log("audio output: ICoreWebView2_8 unavailable; "
                "cannot check/force webview mute state");
        }

        EventRegistrationToken token{};
        auto* perm = makeCallback<
            ICoreWebView2PermissionRequestedEventHandler,
            ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs*>(
            IID_ICoreWebView2PermissionRequestedEventHandler,
            [this](ICoreWebView2*,
                   ICoreWebView2PermissionRequestedEventArgs* args) {
                COREWEBVIEW2_PERMISSION_KIND kind =
                    COREWEBVIEW2_PERMISSION_KIND_UNKNOWN_PERMISSION;
                LPWSTR uri = nullptr;
                BOOL userInitiated = FALSE;
                COREWEBVIEW2_PERMISSION_STATE stateBefore =
                    COREWEBVIEW2_PERMISSION_STATE_DEFAULT;
                args->get_PermissionKind(&kind);
                args->get_Uri(&uri);
                args->get_IsUserInitiated(&userInitiated);
                args->get_State(&stateBefore);
                std::string uriStr = narrow(uri);
                if (uri) CoTaskMemFree(uri);
                EmbeddedPermission decision =
                    embeddedPermissionDecision(
                        (int)kind, uriStr, a->browser_.url,
                        a->embedded_.micPermission);
                // a36: log enough to tell from muse-voice.log
                // whether the mic request arrived at all, and
                // what was decided. URI is sanitized (origin
                // only matters here; no tokens).
                log("permission requested kind=%d%s uri=%s "
                    "userInitiated=%d stateBefore=%d mode=%s "
                    "decision=%s",
                    (int)kind,
                    kind == COREWEBVIEW2_PERMISSION_KIND_MICROPHONE
                        ? " (microphone)"
                        : "",
                    embeddedSanitizeUrlForLog(uriStr).c_str(),
                    userInitiated ? 1 : 0, (int)stateBefore,
                    a->embedded_.micPermission.c_str(),
                    decision == EmbeddedPermission::Allow
                        ? "allow"
                        : decision == EmbeddedPermission::Deny
                              ? "deny"
                              : "prompt");
                if (decision != EmbeddedPermission::Default) {
                    HRESULT hr = args->put_State(
                        decision == EmbeddedPermission::Allow
                            ? COREWEBVIEW2_PERMISSION_STATE_ALLOW
                            : COREWEBVIEW2_PERMISSION_STATE_DENY);
                    // Mark handled + save in profile when the
                    // runtime supports it, so the decision
                    // persists and no prompt is shown.
                    ICoreWebView2PermissionRequestedEventArgs2*
                        args2 = nullptr;
                    if (SUCCEEDED(args->QueryInterface(
                            IID_ICoreWebView2PermissionRequestedEventArgs2,
                            (void**)&args2)) &&
                        args2) {
                        args2->put_Handled(TRUE);
                        args2->Release();
                    }
                    ICoreWebView2PermissionRequestedEventArgs3*
                        args3 = nullptr;
                    if (SUCCEEDED(args->QueryInterface(
                            IID_ICoreWebView2PermissionRequestedEventArgs3,
                            (void**)&args3)) &&
                        args3) {
                        args3->put_SavesInProfile(TRUE);
                        args3->Release();
                    }
                    log("permission applied decision=%s "
                        "put_State hr=%08lx",
                        decision == EmbeddedPermission::Allow
                            ? "allow"
                            : "deny",
                        (unsigned long)hr);
                }
                // Default: leave state alone; WebView2 prompts
                // in the embedded window.
                return S_OK;
            });
        HRESULT permHr =
            webview->add_PermissionRequested(perm, &token);
        log("add_PermissionRequested hr=%08lx micPermission=%s",
            (unsigned long)permHr,
            a->embedded_.micPermission.c_str());
        perm->Release();
        // a36: preset the profile mic state (allow/deny) so a
        // previously saved deny cannot silently block
        // getUserMedia without any event firing.
        applyMicPermissionState();

        auto* nav = makeCallback<
            ICoreWebView2NavigationCompletedEventHandler,
            ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*>(
            IID_ICoreWebView2NavigationCompletedEventHandler,
            [this](ICoreWebView2*,
                   ICoreWebView2NavigationCompletedEventArgs* args) {
                BOOL ok = FALSE;
                args->get_IsSuccess(&ok);
                COREWEBVIEW2_WEB_ERROR_STATUS webErr =
                    COREWEBVIEW2_WEB_ERROR_STATUS_UNKNOWN;
                args->get_WebErrorStatus(&webErr);
                UINT64 navId = 0;
                args->get_NavigationId(&navId);
                int httpStatus = 0;
                ICoreWebView2NavigationCompletedEventArgs2* args2 =
                    nullptr;
                if (SUCCEEDED(args->QueryInterface(
                        IID_ICoreWebView2NavigationCompletedEventArgs2,
                        (void**)&args2)) &&
                    args2) {
                    args2->get_HttpStatusCode(&httpStatus);
                    args2->Release();
                }
                LPWSTR src = nullptr;
                if (webview) webview->get_Source(&src);
                std::string srcStr =
                    embeddedSanitizeUrlForLog(narrow(src));
                if (src) CoTaskMemFree(src);
                log("navigation completed id=%llu success=%d "
                    "webError=%s http=%d source=%s",
                    (unsigned long long)navId, ok ? 1 : 0,
                    embeddedWebErrorName((int)webErr).c_str(),
                    httpStatus, srcStr.c_str());
                navPending = false;
                navCompletedAt = std::chrono::steady_clock::now();
                chatScan.requestImmediate();
                lastPoll = navCompletedAt - std::chrono::seconds(10);
                if (showingErrorPage) return S_OK;
                if (ok && httpStatus < 400) {
                    if (!pageUsable) awaitingPageState = true;
                } else {
                    onNavFailure(
                        embeddedWebErrorName((int)webErr) +
                        (httpStatus
                             ? " HTTP " + std::to_string(httpStatus)
                             : ""));
                }
                return S_OK;
            });
        webview->add_NavigationCompleted(nav, &token);
        nav->Release();

        // a31: a navigation wipes window.__museVoiceResult
        // with the old document. Without this, a script kicked
        // off just before a sign-in redirect left the host
        // polling an empty slot forever (watchdog in tick()
        // is the backstop for navigations we do not see).
        auto* navStart = makeCallback<
            ICoreWebView2NavigationStartingEventHandler,
            ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs*>(
            IID_ICoreWebView2NavigationStartingEventHandler,
            [this](ICoreWebView2*,
                   ICoreWebView2NavigationStartingEventArgs* args) {
                LPWSTR uri = nullptr;
                args->get_Uri(&uri);
                std::string uriStr = narrow(uri);
                if (uri) CoTaskMemFree(uri);
                BOOL userInit = FALSE, redirected = FALSE;
                args->get_IsUserInitiated(&userInit);
                args->get_IsRedirected(&redirected);
                UINT64 navId = 0;
                args->get_NavigationId(&navId);
                log("navigation starting id=%llu uri=%s "
                    "userInitiated=%d redirected=%d",
                    (unsigned long long)navId,
                    embeddedSanitizeUrlForLog(uriStr).c_str(),
                    userInit ? 1 : 0, redirected ? 1 : 0);
                if (showingErrorPage &&
                    uriStr.rfind("about:", 0) != 0) {
                    // Retry link on the error page.
                    showingErrorPage = false;
                    navAttempts = 0;
                    navPending = true;
                    navStartedAt =
                        std::chrono::steady_clock::now();
                }
                abandonScriptSlot("navigation");
                // b4: a fresh document starts on the first
                // screen again, where the avatar element
                // may show the default picture: reset the
                // fetch stage so the next grab is early /
                // provisional and the named re-fetch re-arms
                // when the name returns (even unchanged).
                if (avatarNameKnown)
                    log("avatar stage reset to early "
                        "(navigation)");
                avatarNameKnown = false;
                avatarEarlyFingerprint = 0;
                avatarSameVerifyCount = 0;
                avatarFetchedUrl.clear();
                avatarTriedUrl.clear();
                avatarAttempts = 0;
                avatarRescanPending = true;
                return S_OK;
            });
        webview->add_NavigationStarting(navStart, &token);
        navStart->Release();

        auto* procFail = makeCallback<
            ICoreWebView2ProcessFailedEventHandler, ICoreWebView2*,
            ICoreWebView2ProcessFailedEventArgs*>(
            IID_ICoreWebView2ProcessFailedEventHandler,
            [this](ICoreWebView2*,
                   ICoreWebView2ProcessFailedEventArgs* args) {
                COREWEBVIEW2_PROCESS_FAILED_KIND kind{};
                args->get_ProcessFailedKind(&kind);
                log("process failed kind=%d; tearing down for "
                    "recovery", (int)kind);
                // a31: previously this only set a detail line:
                // webview stayed non-null, so relaunch (which
                // recreates only when webview is null) could
                // never recover and the embedded browser was
                // dead until app restart. Tear down fully;
                // tick() recreates within the recovery budget.
                abandonScriptSlot("process-failed");
                chatTracker.noteDisconnected();
                if (chatTracker.enabled())
                    chatSwitchNeeded = true;
                publishChat();
                pageUsable = false;
                navPending = false;
                showingErrorPage = false;
                awaitingPageState = false;
                navAttempts = 0;
                if (controller) controller->Close();
                releaseCom(webview8);
                releaseCom(webview);
                releaseCom(controller);
                releaseCom(env);
                creating = false;
                createFailed = true;
                fail("WEBVIEW PROCESS FAILED",
                     "RECOVERING (RELAUNCH = RETRY NOW)");
                return S_OK;
            });
        webview->add_ProcessFailed(procFail, &token);
        procFail->Release();

        recoveryAttempts = 0;  // a31: healthy again
        st.connected = true;
        st.pageFound = true;
        st.error.clear();
        st.detail = "EMBEDDED WINDOW: SIGN IN IF ASKED";
        a->setStatus(st);
        log("controller ready");
        refreshController("controller-ready", true);
        navAttempts = 0;
        drainChatCommands();
        if (chatTracker.enabled()) {
            chatSwitchNeeded = true;
            chatScan.requestImmediate();
        }
        navigateTo(effectiveUrl(), "initial");
        if (a->embedded_.showWindow) showWindow();
    }

    // a32: single navigation entry point with diagnostics.
    bool navigateTo(const std::string& url, const char* why) {
        if (!webview) return false;
        ++navAttempts;
        navPending = true;
        showingErrorPage = false;
        errorPageDue = false;
        navStartedAt = std::chrono::steady_clock::now();
        HRESULT hr = webview->Navigate(widen(url).c_str());
        log("navigate (%s, attempt %d) -> %s hr=%08lx", why,
            navAttempts,
            embeddedSanitizeUrlForLog(url).c_str(),
            (unsigned long)hr);
        refreshController("navigate", true);
        if (FAILED(hr)) {
            navPending = false;
            char buf[64];
            snprintf(buf, sizeof(buf), "NAVIGATE FAILED %08lx",
                     (unsigned long)hr);
            onNavFailure(buf);
            return false;
        }
        st.detail = "EMBEDDED: LOADING PAGE...";
        a->setStatus(st);
        return true;
    }

    void onNavFailure(const std::string& reason) {
        lastNavError = reason;
        log("navigation failure: %s (attempt %d/%d "
            "pageUsable=%d inCall=%d login=%d)",
            reason.c_str(), navAttempts,
            embeddedNavMaxAttempts(), pageUsable ? 1 : 0,
            st.inCall ? 1 : 0, st.loginLikely ? 1 : 0);
        if (pageUsable || st.inCall || st.loginLikely) {
            // Never hijack a working page / sign-in / call with
            // retries or the error page; the state poll and the
            // relaunch button remain the recovery paths.
            return;
        }
        st.connected = false;
        st.error = "EMBEDDED NAV FAILED";
        // a44: an HTTP error / timed-out navigation goes
        // through the bounded auto-reload (backoff, logged,
        // never in a call) instead of only the fixed 5 s
        // navigation retry; the state poll may also detect
        // the error page, and scheduleAutoReload de-dupes.
        scheduleAutoReload("navigation " + reason);
        if (autoReloadPending) {
            st.detail = reason + " (AUTO RELOADING...)";
        } else if (navAttempts < embeddedNavMaxAttempts() &&
                   !autoReloadOwnsRetry) {
            st.detail = reason + " (RETRYING...)";
            nextNavRetryAt = std::chrono::steady_clock::now() +
                             std::chrono::seconds(5);
        } else {
            st.detail = reason + " (RELAUNCH = RETRY)";
        }
        a->setStatus(st);
        if (navAttempts >= embeddedNavMaxAttempts() &&
            !autoReloadPending && !autoReloadOwnsRetry)
            errorPageDue = true;  // shown from tick(), not from
                                  // inside a navigation event
    }

    void showErrorPage(const std::string& reason) {
        if (!webview || showingErrorPage) return;
        showingErrorPage = true;
        navPending = false;
        std::string html =
            embeddedErrorPageHtml(effectiveUrl(), reason);
        HRESULT hr =
            webview->NavigateToString(widen(html).c_str());
        log("showing in-window error page (%s) hr=%08lx",
            reason.c_str(), (unsigned long)hr);
        refreshController("error-page", true);
    }

    // --- page state / actions (shared JS with the CDP adapter) ---

    void applyPageState(const BrowserPageState& page) {
        // a44: only a reading that actually looks like the
        // app counts as usable. The a43 timed-out page read
        // as "no buttons, empty title" and was accepted here,
        // resetting the retry budget and stranding the user
        // on the error page until a manual reload.
        bool usable = embeddedPageLooksUsable(page);
        if (usable) {
            consecutiveScriptTimeouts = 0;
            if (autoReloadAttempts > 0 || autoReloadPending)
                log("page recovered after %d auto reload(s)",
                    autoReloadAttempts);
            resetAutoReload();
            if (!pageUsable) {
                pageUsable = true;
                awaitingPageState = false;
                navAttempts = 0;
                lastNavError.clear();
                log("page state OK: embedded page is usable "
                    "(title=%.60s)",
                    page.title.c_str());
                // Chat list only exists once the page has
                // rendered; the pre-navigation scan found an
                // empty DOM and must not be the last word.
                chatScan.requestImmediate();
                refreshController("page-usable", true);
                // a49: rescan for the avatar right away,
                // cache dropped. The first screen (where
                // the avatar element lives) can be gone a
                // few seconds later, and a miss cached
                // during loading would block the scan
                // exactly through that window.
                if (!st.avatar && avatarWantedUrl.empty() &&
                    a->browser_.detectAvatar) {
                    avatarRescanPending = true;
                    lastPoll = std::chrono::steady_clock::now() -
                               std::chrono::seconds(10);
                }
            }
        } else {
            if (pageUsable) {
                pageUsable = false;
                log("page no longer usable (%s); not counting "
                    "it as connected",
                    page.pageError.empty()
                        ? "no call controls"
                        : page.pageError.c_str());
            }
            awaitingPageState = false;
            // st.inCall/loginLikely are updated below; the
            // schedule check uses the fresh page values via
            // the copies set right after this block, so set
            // them first for an accurate never-in-call guard.
            st.inCall = page.inCall;
            st.loginLikely = page.loginLikely;
            scheduleAutoReload(page.pageError.empty()
                                   ? "no-call-controls"
                                   : page.pageError);
        }
        if (page.loginLikely != st.loginLikely) {
            log("%s", page.loginLikely
                          ? "login wait: sign in in the embedded "
                            "window (polling slowed, input "
                            "untouched)"
                          : "login detected: resuming control");
            // a49: sign-in finishing is the other moment the
            // first screen (with the avatar) appears; the
            // page may already count as usable from the
            // login form, so rescan on this edge too.
            if (!page.loginLikely && !st.avatar &&
                avatarWantedUrl.empty() &&
                a->browser_.detectAvatar) {
                avatarRescanPending = true;
                lastPoll = std::chrono::steady_clock::now() -
                           std::chrono::seconds(10);
            }
        }
        st.connected = true;
        st.pageFound = true;
        st.loginLikely = page.loginLikely;
        st.inCall = page.inCall;
        if (!page.inCall) st.liveAvatar.reset();  // b2
        st.mutedKnown = page.mutedKnown;
        st.muted = page.muted;
        st.outputMutedKnown = page.outputMutedKnown;
        st.outputMuted = page.outputMuted;
        st.caption = page.caption;
        // Chat switching: which chat is this page on?
        bool chatPageKnown = !page.loginLikely &&
                             page.pageError.empty() &&
                             isMusePageUrl(page.url,
                                           a->browser_.url);
        ChatPageNote chatNote = chatTracker.notePage(
            page.url, chatPageKnown, chatNowSeconds());
        if (chatNote.navigateBack) chatSwitchNeeded = true;
        if (chatNote.landed || chatNote.fellBack ||
            chatNote.chatChanged)
            chatScan.requestImmediate();
        if (chatNote.landed)
            log("chat switch landed: current=%s",
                chatTracker.currentId().empty()
                    ? "(main)"
                    : chatTracker.currentId().c_str());
        // a25: chat transcript for the popup (shared probe;
        // text itself is never logged). A chat change
        // clears the cached transcript/caption.
        st.chatMessages =
            chatNote.chatChanged
                ? std::vector<ChatMessage>{}
                : page.chatMessages;
        if (chatNote.chatChanged) st.caption.clear();
        st.chatDiag =
            page.chatMessages.empty()
                ? (a->browser_.detectChat
                       ? "CHAT: NONE (CAPTION ONLY)"
                       : "CHAT: OFF (browser_detect_chat=false)")
                : "CHAT: " +
                      std::to_string(page.chatMessages.size()) +
                      " MSG (" +
                      (page.chatSource.empty() ? "dom"
                                               : page.chatSource) +
                      ")" +
                      (page.chatRoleDiag.empty()
                           ? ""
                           : " " + page.chatRoleDiag);
        if (st.chatDiag != lastChatDiagLog) {
            lastChatDiagLog = st.chatDiag;
            log("%s", st.chatDiag.c_str());
        }
        // a49: name-detection diagnostics, once per title
        // change: the page title and what the probe made of
        // it, so a missed name is explainable from the log
        // alone (the a48 log had the title but no verdict).
        if (!page.loginLikely && !page.title.empty()) {
            std::string diag = page.title + "|" + page.museName +
                               "|" + page.museNameSource;
            if (diag != lastNameDiagLog) {
                lastNameDiagLog = diag;
                log("name check: title='%.80s' -> %s",
                    page.title.c_str(),
                    page.museName.empty()
                        ? "no name detected"
                        : ("name='" + page.museName + "' via " +
                           page.museNameSource)
                              .c_str());
            }
        }
        // b4: name gone (reload / first screen) resets
        // the avatar stage; the name returning re-arms
        // the named re-fetch even when unchanged (see
        // browser adapter).
        if (avatarNameKnown && page.museName.empty() &&
            !page.loginLikely) {
            avatarNameKnown = false;
            avatarEarlyFingerprint = 0;
            avatarSameVerifyCount = 0;
            log("avatar stage reset to early (name gone: "
                "reload / first screen)");
        }
        if (!page.museName.empty() &&
            (page.museName != st.museName ||
             !avatarNameKnown)) {
            log("connected Muse name: %s (via %s)",
                page.museName.c_str(),
                page.museNameSource.c_str());
            // b1: name known (or changed): rescan and
            // re-fetch the avatar (see browser adapter).
            avatarNameKnown = true;
            chatScan.requestImmediate();
            if (a->browser_.detectAvatar) {
                avatarRescanPending = true;
                avatarFetchedUrl.clear();
                avatarTriedUrl.clear();
                avatarAttempts = 0;
                lastPoll = std::chrono::steady_clock::now() -
                           std::chrono::seconds(10);
                log("avatar re-fetch at named stage (early "
                    "fetch may be the default avatar)");
            }
        }
        if (!page.museName.empty()) {
            st.museName = page.museName;
            st.thinking = page.thinking;
        }
        // a24: avatar candidate (see browser_adapter.cpp).
        if (!page.loginLikely && a->browser_.detectAvatar) {
            if (!page.avatarUrl.empty() &&
                (page.avatarUrl != avatarWantedUrl ||
                 page.avatarSource != avatarWantedSource)) {
                bool urlChanged =
                    page.avatarUrl != avatarWantedUrl;
                avatarWantedUrl = page.avatarUrl;
                avatarWantedSource = page.avatarSource;
                avatarAttempts = 0;
                if (!urlChanged) {
                    avatarFetchedUrl.clear();
                    avatarTriedUrl.clear();
                }
                log("avatar candidate via %s stage=%s (%s); "
                    "fetching",
                    page.avatarSource.c_str(),
                    avatarStageLabel(avatarNameKnown),
                    page.avatarDiag.c_str());
            } else if (page.avatarUrl.empty() &&
                       avatarWantedUrl.empty() && !st.avatar) {
                st.avatarDiag = "AVATAR: NOT FOUND (" +
                                page.avatarDiag + ")";
                if (st.avatarDiag != lastAvatarDiagLog) {
                    lastAvatarDiagLog = st.avatarDiag;
                    log("%s; keeping cached/recovered "
                        "icon if any (generic mark "
                        "only if none); set "
                        "browser_avatar_selector if the page "
                        "shows one)",
                        st.avatarDiag.c_str());
                }
            }
        }
        if (page.detail.rfind("clicked:", 0) == 0) {
            // a38: clicks were never logged in the embedded
            // adapter, so the a37 log could not show whether
            // an end click had even been dispatched.
            log("%s (inCall=%d)", page.detail.c_str(),
                page.inCall ? 1 : 0);
        }
        if (page.detail == "not-found:start")
            callGate.noteNotFound(true);
        else if (page.detail == "not-found:end")
            callGate.noteNotFound(false);
        callGate.onPageState(page.inCall);
        syncCallGateStatus();
        if (page.inCall && !page.audioDiag.empty() &&
            page.audioDiag != lastAudioDiagLog) {
            lastAudioDiagLog = page.audioDiag;
            log("audio: %s", page.audioDiag.c_str());
        }
        if (page.inCall && !prevInCall) {
            gate.onCallAppeared(a->browser_.pttMode == "mute",
                                a->browser_.startMuted);
            muteAttempts = 0;
            outputAttempts = 0;
            log("call UI appeared: start='%s' end='%s' mute='%s' "
                "unmute='%s' muted=%d known=%d desiredMuted=%d "
                "outputMuted=%s",
                page.startLabel.c_str(), page.endLabel.c_str(),
                page.muteLabel.c_str(),
                page.unmuteLabel.c_str(), page.muted ? 1 : 0,
                page.mutedKnown ? 1 : 0,
                gate.desiredKnown && gate.desiredMuted ? 1 : 0,
                page.outputMutedKnown
                    ? (page.outputMuted ? "1" : "0")
                    : "?");
        } else if (!page.inCall && prevInCall) {
            gate.onCallEnded();
            muteAttempts = 0;
            outputAttempts = 0;
        }
        prevInCall = page.inCall;
        if (page.inCall && !page.buttons.empty() &&
            page.buttons != lastButtonsLog) {
            lastButtonsLog = page.buttons;
            log("buttons: %s", page.buttons.c_str());
        }
        if (page.detail.rfind("not-found:", 0) == 0)
            log("%s; visible buttons: %s", page.detail.c_str(),
                page.buttons.empty() ? "(none)"
                                     : page.buttons.c_str());
        if (usable) {
            st.error.clear();
        } else {
            st.error = "EMBEDDED PAGE TIMED OUT";
        }
        if (!page.inCall)
            st.detail =
                page.loginLikely
                    ? "SIGN IN IN THE EMBEDDED WINDOW"
                    : usable ? "EMBEDDED (WEBVIEW2)"
                             : (autoReloadPending
                                    ? "PAGE TIMED OUT: AUTO "
                                      "RELOADING"
                                    : "PAGE TIMED OUT: RELOAD "
                                      "IN BROWSER TAB");
        else
            // In call there is no settings detail to show
            // (mic-gate state is log-only now); do not leave
            // the pre-call detail sitting in the Browser tab.
            st.detail.clear();
        auto now = std::chrono::steady_clock::now();
        if (page.inCall && !page.caption.empty() &&
            page.caption != lastCaption) {
            lastCaption = page.caption;
            lastCaptionChange = now;
            if (!speaking) {
                speaking = true;
                std::lock_guard<std::mutex> lock(a->mutex_);
                a->feedback_.push_back(
                    UiEvent::AdapterSpeakingStarted);
            }
        } else if (speaking &&
                   now - lastCaptionChange >
                       std::chrono::seconds(4)) {
            speaking = false;
            std::lock_guard<std::mutex> lock(a->mutex_);
            a->feedback_.push_back(UiEvent::AdapterSpeakingStopped);
        }
        publishChat();
        a->setStatus(st);
    }

    bool runScript(const std::string& js, bool awaitResult) {
        if (!webview || scriptInFlight) return false;
        scriptInFlight = true;
        scriptStartedAt = std::chrono::steady_clock::now();
        int generation = ++scriptGeneration;
        auto* handler = makeCallback<
            ICoreWebView2ExecuteScriptCompletedHandler, HRESULT,
            LPCWSTR>(
            IID_ICoreWebView2ExecuteScriptCompletedHandler,
            [this, awaitResult, generation](HRESULT hr,
                                            LPCWSTR result) {
                if (generation != scriptGeneration)
                    return S_OK;  // abandoned; stale callback
                scriptInFlight = false;
                if (FAILED(hr)) {
                    log("ExecuteScript failed %08lx (action=%s)",
                        (unsigned long)hr, pendingAction.c_str());
                    awaitingResult = false;
                    return S_OK;
                }
                std::string inner =
                    unwrapExecuteScriptResult(narrow(result));
                if (awaitResult) {
                    // Kick-off script returned; the settled page
                    // state is polled from window.__museVoiceResult.
                    // a31: the wrapper always returns 'pending'.
                    // Anything else (empty/null = the script did
                    // not even parse, or a direct value) means
                    // no result will ever land in the slot, so
                    // do not start polling it.
                    if (inner != "pending") {
                        log("script kick-off failed "
                            "(action=%s result=%.60s); slot freed",
                            pendingAction.c_str(), inner.c_str());
                        awaitingResult = false;
                        st.detail =
                            "EMBEDDED: SCRIPT ERROR (RETRYING)";
                        a->setStatus(st);
                        return S_OK;
                    }
                    awaitingResult = true;
                    awaitingSince =
                        std::chrono::steady_clock::now();
                    return S_OK;
                }
                if (inner.empty()) return S_OK;  // not settled yet
                awaitingResult = false;
                if (pendingAction == "live-avatar") {
                    // b2: settled live-frame capture. Failure
                    // clears the frame (still avatar fallback)
                    // and logs only on transitions.
                    AvatarImage img;
                    std::string why;
                    if (parseAvatarFetchResult(inner, img, &why)) {
                        st.liveAvatar =
                            std::make_shared<const AvatarImage>(
                                std::move(img));
                        std::string liveAvatarSource =
                            avatarFetchSource(inner);
                        if (!liveAvatarOk)
                            log("live avatar capturing (%dx%d) "
                                "via %s",
                                st.liveAvatar->width,
                                st.liveAvatar->height,
                                liveAvatarSource.c_str());
                        liveAvatarOk = true;
                    } else {
                        if (liveAvatarOk)
                            log("live avatar unavailable: %s "
                                "(still avatar shown)",
                                why.c_str());
                        liveAvatarOk = false;
                        st.liveAvatar.reset();
                    }
                    a->setStatus(st);
                    return S_OK;
                }
                if (pendingAction == "chat-list") {
                    handleChatScanResult(inner);
                    return S_OK;
                }
                if (pendingAction == "chat-create") {
                    handleChatCreateResult(inner);
                    return S_OK;
                }
                if (pendingAction == "chat-row") {
                    handleChatRowResult(inner);
                    return S_OK;
                }
                if (pendingAction == "avatar") {
                    // a24: settled avatar fetch result.
                    AvatarImage img;
                    std::string why;
                    if (parseAvatarFetchResult(inner, img, &why)) {
                        avatarFetchedUrl = avatarWantedUrl;
                        lastAvatarFetchOk =
                            std::chrono::steady_clock::now();
                        uint64_t fp = avatarFingerprint(img);
                        bool changed =
                            fp != avatarFingerprintSeen;
                        if (changed) avatarSameVerifyCount = 0;
                        else ++avatarSameVerifyCount;
                        avatarFingerprintSeen = fp;
                        if (!avatarNameKnown)
                            avatarEarlyFingerprint = fp;
                        int colors = 0;
                        bool generic =
                            avatarLooksGeneric(img, &colors);
                        bool hinted =
                            avatarSourceSuspectDefault(
                                avatarWantedSource, "");
                        // Same verdict as the browser
                        // adapter: colour count alone never
                        // condemns a tagged fetch, generic
                        // low-colour is suspect, bounded
                        // identical re-checks accept.
                        bool sameEarly = avatarSameAsEarly(
                            avatarNameKnown, fp,
                            avatarEarlyFingerprint);
                        AvatarSuspectVerdict verdict;
                        {
                            std::lock_guard<std::mutex> lock(
                                a->avatarAcceptMutex_);
                            verdict = a->avatarAccept_.evaluate(
                                avatarNameKnown, st.museName,
                                avatarWantedSource, hinted,
                                generic, colors, sameEarly,
                                fp);
                        }
                        if (verdict.newlyAccepted)
                            log("avatar suspect picture "
                                "accepted after bounded "
                                "re-checks (fp=%08llx "
                                "reason=%s); no longer "
                                "re-checking",
                                (unsigned long long)(
                                    fp & 0xffffffffull),
                                verdict.reason.c_str());
                        st.avatar =
                            std::make_shared<const AvatarImage>(
                                std::move(img));
                        st.avatarProvisional = !avatarNameKnown;
                        st.avatarSuspectDefault =
                            verdict.suspect;
                        st.avatarAcceptedSuspect =
                            verdict.acceptedSuspect;
                        st.avatarSuspectReason =
                            verdict.suspect ? verdict.reason
                                            : "";
                        st.avatarDiag =
                            st.avatarSuspectDefault
                                ? "AVATAR: SUSPECT-DEFAULT (" +
                                      st.avatarSuspectReason +
                                      ", re-fetching)"
                                : "AVATAR: OK (" +
                                      avatarWantedSource + ", " +
                                      avatarStageLabel(
                                          avatarNameKnown) +
                                      ")";
                        {
                            std::string method =
                                avatarFetchSource(inner);
                            if (!method.empty())
                                log("avatar capture method: "
                                    "%s",
                                    method.c_str());
                        }
                        log("avatar fetched via %s stage=%s "
                            "(%dx%d) fp=%08llx colors=%d %s%s%s",
                            avatarWantedSource.c_str(),
                            avatarStageLabel(avatarNameKnown),
                            st.avatar->width, st.avatar->height,
                            (unsigned long long)(
                                fp & 0xffffffffull),
                            colors,
                            changed ? "changed"
                                    : "same-as-before",
                            st.avatarProvisional
                                ? " (provisional, not cached)"
                                : "",
                            st.avatarSuspectDefault
                                ? (" (suspect default: " +
                                   st.avatarSuspectReason +
                                   ", re-fetching, not cached)")
                                      .c_str()
                                : "");
                    } else {
                        st.avatarDiag =
                            "AVATAR: FETCH FAILED (" + why + ")";
                        log("avatar fetch failed: %s (attempt %d); "
                            "keeping previous/cached icon "
                            "if any",
                            why.c_str(), avatarAttempts);
                    }
                    a->setStatus(st);
                    return S_OK;
                }
                BrowserPageState page;
                if (parseBrowserPageState(inner, page))
                    applyPageState(page);
                else
                    log("bad page state: %.120s", inner.c_str());
                return S_OK;
            });
        HRESULT hr = webview->ExecuteScript(widen(js).c_str(),
                                            handler);
        handler->Release();
        if (FAILED(hr)) {
            scriptInFlight = false;
            log("ExecuteScript call failed %08lx",
                (unsigned long)hr);
            return false;
        }
        return true;
    }

    bool runAction(const std::string& action) {
        if (!webview || scriptInFlight || awaitingResult)
            return false;
        a->browser_.volumePercent = a->volumePercent_;  // b2
        pendingAction = action;
        return runScript(
            buildEmbeddedActionJs(action, a->browser_), true);
    }

    // b2: capture one live avatar frame (lowest priority;
    // tick() only calls this with the script slot free,
    // after call/mute enforcement).
    bool runLiveAvatar() {
        if (!webview || scriptInFlight || awaitingResult)
            return false;
        lastLiveAvatar = std::chrono::steady_clock::now();
        pendingAction = "live-avatar";
        return runScript(buildEmbeddedLiveAvatarJs(a->browser_),
                         true);
    }

    // a24: fetch the wanted avatar's pixels through the page.
    bool runAvatarFetch() {
        if (!webview || scriptInFlight || awaitingResult)
            return false;
        avatarTriedUrl = avatarWantedUrl;
        ++avatarAttempts;
        lastAvatarTry = std::chrono::steady_clock::now();
        pendingAction = "avatar";
        return runScript(
            buildEmbeddedAvatarFetchJs(avatarWantedUrl), true);
    }

    void handleChatScanResult(const std::string& inner) {
        ChatListScanResult scan;
        if (!parseChatListScanResult(inner, scan)) {
            log("chat-list scan: bad result");
            return;
        }
        if (scan.loginLikely) return;
        bool verified = chatTracker.noteScan(scan);
        int side = 0;
        for (const ChatEntry& e : scan.entries)
            if (!e.main) ++side;
        // Retained list (section absent, e.g. /thread/new):
        // cadence/side-known follow the retained entries,
        // and the decision is logged once per episode.
        int retainedSide = 0;
        if (chatTracker.retainedList())
            for (const ChatEntry& e : chatTracker.entries())
                if (!e.main) ++retainedSide;
        chatScan.noteScanResult(
            side > retainedSide ? side : retainedSide);
        if (chatTracker.retainedList() &&
            !chatRetainedLogged) {
            chatRetainedLogged = true;
            log("chat-list retained last known entries=%d "
                "(section missing on this page; "
                "provisional=%d)",
                retainedSide,
                chatTracker.provisionalNewChat() ? 1 : 0);
        } else if (!chatTracker.retainedList() &&
                   chatRetainedLogged) {
            chatRetainedLogged = false;
            log("chat-list section back; list reconciled "
                "entries=%d", side);
        }
        if (chatCreateQueued) chatCreatePreScanDone = true;
        std::string line = chatListScanLogLine(scan);
        // Log changes, and while the list is still empty
        // log every scan (2 s cadence): identical-result
        // suppression hid whether rescans ran at all in
        // the 2026-12-26 device log.
        if (line != lastChatScanLog || side == 0) {
            lastChatScanLog = line;
            line = "chat-list scan#" +
                   std::to_string(chatScan.scanCount()) +
                   " " + line;
            // log() truncates at 1 KB; chunk long lists.
            for (size_t off = 0; off < line.size();
                 off += 900)
                log("%s%s", off ? "..." : "",
                    line.substr(off, 900).c_str());
        }
        if (verified)
            log("side chat creation adopted from chat list "
                "(current=%s name=%s bound=%s)",
                chatTracker.currentId().empty()
                    ? "(row)"
                    : chatTracker.currentId().c_str(),
                chatTracker.currentName().c_str(),
                chatTracker.currentEntryId().empty()
                    ? "(pending)"
                    : chatTracker.currentEntryId().c_str());
        publishChat();
    }

    bool runChatScan() {
        if (!webview || scriptInFlight || awaitingResult)
            return false;
        double now = chatNowSeconds();
        ChatScanDecision decision = chatScan.decide(
            now, true,  // scan = switching or name tracking
            pageUsable || avatarNameKnown, st.loginLikely,
            chatTracker.pending(), st.inCall,
            chatTracker.createInProgress());
        if (decision != ChatScanDecision::Run) {
            // Throttled decision log while hunting for the
            // list, so a device log shows why no scan ran.
            if (chatTracker.enabled() && !chatScan.sideKnown() &&
                decision != ChatScanDecision::NotDue &&
                now - lastChatScanDecisionLog >= 15.0) {
                lastChatScanDecisionLog = now;
                log("chat-list scan deferred: %s "
                    "(pageUsable=%d nameKnown=%d login=%d "
                    "pending=%d)",
                    decision == ChatScanDecision::NotUsable
                        ? "page-not-usable"
                    : decision == ChatScanDecision::Pending
                        ? "switch-pending"
                        : "in-call-known",
                    pageUsable ? 1 : 0,
                    avatarNameKnown ? 1 : 0,
                    st.loginLikely ? 1 : 0,
                    chatTracker.pending() ? 1 : 0);
            }
            return false;
        }
        chatScan.noteScanStarted(
            now, st.inCall, chatTracker.createInProgress());
        pendingAction = "chat-list";
        if (!runScript(buildEmbeddedChatListScanJs(
                           a->browser_,
                           chatTracker.enabled()),
                       true)) {
            chatScan.requestImmediate();
            return false;
        }
        return true;
    }

    void handleChatCreateResult(const std::string& inner) {
        CreateSideChatResult result;
        if (!parseCreateSideChatResult(inner, result)) {
            chatTracker.noteCreateRefused("BAD RESULT");
            publishChat();
            return;
        }
        log("create side chat: %s label='%s' url=%s%s%s",
            result.detail.c_str(), result.label.c_str(),
            result.url.c_str(),
            result.candidates.empty()
                ? ""
                : " sidebar candidates: ",
            result.candidates.c_str());
        if (result.loginLikely) {
            chatTracker.noteCreateRefused("LOGIN WAIT");
        } else if (result.clicked) {
            chatTracker.beginCreate(chatNowSeconds(),
                                    chatCreateBeforeIds,
                                    chatCreateReturnId,
                                    result.label);
            chatScan.requestImmediate();
            bool known =
                isMusePageUrl(result.url, a->browser_.url);
            ChatPageNote note = chatTracker.notePage(
                result.url, known, chatNowSeconds());
            if (note.navigateBack) chatSwitchNeeded = true;
            if (note.chatChanged) {
                st.chatMessages.clear();
                st.caption.clear();
                a->setStatus(st);
            }
        } else {
            chatTracker.noteCreateNotFound(result.detail);
        }
        publishChat();
    }

    void handleChatRowResult(const std::string& inner) {
        ChatRowClickResult result;
        if (!parseChatRowClickResult(inner, result)) {
            chatTracker.noteRowClickFailed("BAD RESULT");
            publishChat();
            return;
        }
        log("chat row click: %s label='%s' url=%s%s%s",
            result.detail.c_str(), result.label.c_str(),
            result.url.c_str(),
            result.candidates.empty() ? "" : " ",
            result.candidates.c_str());
        if (result.loginLikely) {
            chatTracker.noteRowClickFailed("LOGIN WAIT");
        } else if (result.clicked) {
            chatTracker.beginPendingRow(chatRowEntry.name,
                                        chatNowSeconds());
            chatScan.requestImmediate();
            bool known =
                isMusePageUrl(result.url, a->browser_.url);
            ChatPageNote note = chatTracker.notePage(
                result.url, known, chatNowSeconds());
            if (note.chatChanged) {
                st.chatMessages.clear();
                st.caption.clear();
                a->setStatus(st);
            }
        } else {
            chatTracker.noteRowClickFailed(result.detail);
        }
        publishChat();
    }

    bool runChatRowClick() {
        if (!chatRowQueued) return false;
        if (!chatTracker.enabled() || !webview ||
            st.loginLikely) {
            chatRowQueued = false;
            chatTracker.noteRowClickFailed("NOT CONNECTED");
            publishChat();
            return false;
        }
        if (st.inCall || scriptInFlight || awaitingResult)
            return false;  // shell ends the call first
        chatRowQueued = false;
        pendingAction = "chat-row";
        return runScript(buildEmbeddedChatRowClickJs(
                             chatRowEntry.name,
                             chatRowEntry.rowText),
                         true);
    }

    bool runChatCreate() {
        if (!chatCreateQueued) return false;
        if (!chatTracker.enabled()) {
            chatCreateQueued = false;
            chatTracker.noteCreateRefused("DISABLED");
            publishChat();
            return false;
        }
        if (!webview || st.loginLikely) {
            chatCreateQueued = false;
            chatTracker.noteCreateRefused("NOT CONNECTED");
            publishChat();
            return false;
        }
        if (st.inCall) {
            chatCreateQueued = false;
            chatTracker.noteCreateRefused("IN CALL");
            log("create side chat refused at execution: call "
                "in progress");
            publishChat();
            return false;
        }
        if (chatTracker.pending() || chatSwitchNeeded ||
            scriptInFlight || awaitingResult)
            return false;  // let the switch / script land
        // Empty/stale list: rescan first (the scan opens a
        // collapsed chat list), then create. Bounded: after
        // 4 s proceed anyway; the create script also opens
        // the list itself.
        if (chatTracker.entries().size() <= 1 &&
            !chatCreatePreScanDone &&
            chatNowSeconds() - chatCreateQueuedAt < 4.0) {
            chatScan.requestImmediate();
            return false;
        }
        chatCreateQueued = false;
        chatCreateBeforeIds.clear();
        for (const ChatEntry& e : chatTracker.entries())
            chatCreateBeforeIds.push_back(
                e.id.empty() && !e.main ? "row:" + e.name
                                        : e.id);
        chatCreateReturnId = chatTracker.desiredId();
        pendingAction = "chat-create";
        return runScript(buildEmbeddedCreateSideChatJs(), true);
    }

    // Navigate to the desired chat when the page is known
    // to be elsewhere (mirrors the CDP adapter; deferred
    // during a call / login / navigation / script).
    void maybeChatNavigate() {
        auto now = std::chrono::steady_clock::now();
        if (!chatSwitchNeeded || !webview || st.loginLikely ||
            !chatTracker.haveCurrent() ||
            chatTracker.rowSwitchPending() || navPending ||
            scriptInFlight || awaitingResult ||
            now < chatNavRetryAt)
            return;
        std::string desired = chatTracker.desiredId();
        if (chatTracker.currentId() == desired) {
            chatSwitchNeeded = false;
            chatWaitingLogged = false;
            publishChat();
            return;
        }
        if (st.inCall) {
            chatTracker.noteWaitingForCallEnd();
            if (!chatWaitingLogged) {
                chatWaitingLogged = true;
                log("chat switch to %s deferred: call in "
                    "progress",
                    desired.empty() ? "(main)"
                                    : desired.c_str());
            }
            publishChat();
            return;
        }
        chatWaitingLogged = false;
        log("chat switch: %s -> %s (%s)",
            chatTracker.currentId().empty()
                ? "(main)"
                : chatTracker.currentId().c_str(),
            desired.empty() ? "(main)" : desired.c_str(),
            effectiveUrl().c_str());
        st.chatMessages.clear();
        st.caption.clear();
        st.liveAvatar.reset();
        a->setStatus(st);
        abandonScriptSlot("chat-switch");
        if (navigateTo(effectiveUrl(), "chat-switch")) {
            chatTracker.beginPending(desired,
                                     chatNowSeconds());
            chatSwitchNeeded = false;
            chatNavAttempts = 0;
            lastPoll = now - std::chrono::seconds(10);
            chatScan.requestImmediate();
        } else {
            ++chatNavAttempts;
            chatTracker.noteNavigateFailed(desired);
            if (chatNavAttempts >= 3) {
                chatSwitchNeeded = false;
                log("chat switch navigate failed %d times; "
                    "giving up until next request",
                    chatNavAttempts);
            } else {
                chatNavRetryAt = now + std::chrono::seconds(2);
            }
        }
        publishChat();
    }

    void handleEvent(AdapterEvent ev) {
        if (st.loginLikely) {
            log("event %s ignored: waiting for login",
                toString(ev));
            return;
        }
        bool wasKnown = gate.desiredKnown;
        bool wasMuted = gate.desiredMuted;
        gate.onEvent(ev, a->browser_.pttMode == "mute",
                     a->browser_.startMuted);
        if (gate.desiredKnown != wasKnown ||
            gate.desiredMuted != wasMuted)
            muteAttempts = 0;
        log("event %s (inCall=%d muted=%d known=%d "
            "desiredMuted=%s)",
            toString(ev), st.inCall ? 1 : 0, st.muted ? 1 : 0,
            st.mutedKnown ? 1 : 0,
            gate.desiredKnown ? (gate.desiredMuted ? "1" : "0")
                              : "-");
        // a38: record the desired call state; tick() enforces
        // it with retries. The old code fired one runAction()
        // here and silently dropped it whenever a script was
        // already in flight (state poll / mute enforcement),
        // which is how the end button did nothing on device.
        switch (ev) {
            case AdapterEvent::ConversationStarted:
                callGate.want(true);
                callQueuedLogged = false;
                break;
            case AdapterEvent::ConversationStopped:
                callGate.want(false);
                callQueuedLogged = false;
                break;
            case AdapterEvent::TalkStarted:
                if (a->browser_.pttMode == "mute" && !st.inCall) {
                    callGate.want(true);
                    callQueuedLogged = false;
                }
                break;
            case AdapterEvent::TalkStopped:
                break;  // gate enforcement in tick()
        }
        syncCallGateStatus();
        a->setStatus(st);
    }

    void tick() {
        if (a->stop_) {
            PostQuitMessage(0);
            return;
        }
        auto tickNow = std::chrono::steady_clock::now();
        drainChatCommands();
        // a42: Browser-tab hosting / separate-window switches
        // and page reloads, applied on this (STA) thread.
        applyHostRequest();
        if (a->reloadRequested_.exchange(false)) {
            resetAutoReload();  // a44: manual = fresh budget
            if (st.inCall) {
                log("reload ignored during call (would drop "
                    "the voice connection)");
            } else if (!webview) {
                if (!creating) createEnvironment();
            } else if (pageUsable && !showingErrorPage &&
                       !(chatTracker.enabled() &&
                         chatTracker.haveCurrent() &&
                         chatTracker.currentId() !=
                             chatTracker.desiredId())) {
                abandonScriptSlot("reload");
                pageUsable = false;
                awaitingPageState = false;
                navAttempts = 0;
                navPending = true;
                navStartedAt = tickNow;
                HRESULT hr = webview->Reload();
                log("reload hr=%08lx", (unsigned long)hr);
                if (FAILED(hr)) {
                    navPending = false;
                    navigateTo(effectiveUrl(),
                               "reload-fallback");
                    if (chatTracker.enabled())
                        chatTracker.beginPending(
                            chatTracker.desiredId(),
                            chatNowSeconds());
                }
            } else {
                abandonScriptSlot("reload-renavigate");
                navAttempts = 0;
                navigateTo(effectiveUrl(), "reload");
                if (chatTracker.enabled()) {
                    chatTracker.beginPending(
                        chatTracker.desiredId(),
                        chatNowSeconds());
                    chatSwitchNeeded = false;
                    publishChat();
                }
            }
        }
        if (a->showRequested_.exchange(false)) {
            showWindow();
            recoveryAttempts = 0;  // manual retry: fresh budget
            if (!webview && !creating) createEnvironment();
            else if (webview && !pageUsable && !st.inCall &&
                     !st.loginLikely) {
                // a31/a32: window exists but the page never
                // became usable (blank white window); relaunch
                // means navigate again, not just raise a dead
                // window. Never during a call or while the
                // user may be typing a sign-in. (a32: keyed on
                // pageUsable, not st.connected, which was set
                // true at controller-ready even when navigation
                // had failed -- so relaunch previously did
                // nothing for exactly this failure.)
                abandonScriptSlot("relaunch-renavigate");
                resetAutoReload();
                navAttempts = 0;
                log("relaunch: navigating again to %s",
                    effectiveUrl().c_str());
                chatTracker.noteDisconnected();
                if (chatTracker.enabled())
                    chatSwitchNeeded = true;
                publishChat();
                navigateTo(effectiveUrl(), "relaunch");
            }
        }
        // a31: bounded auto-recovery after creation/process
        // failure (fail() schedules it).
        if (!webview && !creating && createFailed &&
            recoveryAttempts < 3 && tickNow >= nextRecoveryAt) {
            ++recoveryAttempts;
            log("auto-recovery attempt %d/3", recoveryAttempts);
            createEnvironment();
        }
        if (!webview) return;  // events stay queued until ready
        maybeChatNavigate();

        // a32: navigation watchdog + bounded retry + periodic
        // bounds/visibility verification. A blank white window
        // must not sit there forever with no explanation.
        if (tickNow - lastBoundsCheck > std::chrono::seconds(5)) {
            lastBoundsCheck = tickNow;
            if ((hostParent && hostVisible) ||
                (hwnd && IsWindowVisible(hwnd)))
                refreshController("periodic-check", false);
        }
        if (errorPageDue && !pageUsable && !showingErrorPage) {
            errorPageDue = false;
            showErrorPage(lastNavError);
        }
        // a44: due auto-reload for a timed-out / error page.
        // Never during a call or sign-in (cancel instead: a
        // call starting means the page recovered by itself).
        if (autoReloadPending && tickNow >= nextAutoReloadAt) {
            if (st.inCall || st.loginLikely || pageUsable) {
                autoReloadPending = false;
                autoReloadOwnsRetry = false;
                log("auto reload cancelled (inCall=%d login=%d "
                    "pageUsable=%d)",
                    st.inCall ? 1 : 0, st.loginLikely ? 1 : 0,
                    pageUsable ? 1 : 0);
            } else if (!navPending) {
                autoReloadPending = false;
                ++autoReloadAttempts;
                abandonScriptSlot("auto-reload");
                showingErrorPage = false;
                log("auto reload attempt %d/%d (%s)",
                    autoReloadAttempts,
                    embeddedAutoReloadMaxAttempts(),
                    autoReloadReason.c_str());
                navigateTo(effectiveUrl(), "auto-reload");
                if (chatTracker.enabled()) {
                    chatTracker.beginPending(
                        chatTracker.desiredId(),
                        chatNowSeconds());
                    publishChat();
                }
            }
            // else: navigation still in flight; recheck next
            // tick (its completion/failure reschedules).
        }
        if (!pageUsable && !showingErrorPage) {
            double navFor = std::chrono::duration<double>(
                                tickNow - navStartedAt)
                                .count();
            if (embeddedNavTimedOut(
                    0.0, navFor, navPending)) {
                log("navigation watchdog: no completion after "
                    "%.0fs (attempt %d)",
                    navFor, navAttempts);
                navPending = false;
                refreshController("nav-watchdog", true);
                onNavFailure("NAV TIMEOUT");
            } else if (awaitingPageState &&
                       tickNow - navCompletedAt >
                           std::chrono::seconds(20)) {
                // Navigation "succeeded" but no page state ever
                // arrived: the classic white-screen shape
                // (page/compositor not really rendering).
                awaitingPageState = false;
                log("page loaded but no page state after 20s "
                    "(white screen?); bounds/visibility above, "
                    "retrying navigation");
                refreshController("no-page-state", true);
                onNavFailure("PAGE LOADED, NO STATE");
            } else if (tickNow >= nextNavRetryAt &&
                       navAttempts > 0 &&
                       navAttempts < embeddedNavMaxAttempts() &&
                       !navPending) {
                nextNavRetryAt = tickNow + std::chrono::seconds(3600);
                navigateTo(effectiveUrl(), "auto-retry");
                if (chatTracker.enabled())
                    chatSwitchNeeded = true;
            }
        }

        // a31: script-slot watchdog. A result wait that never
        // settles (navigation wiped the slot, script threw
        // outside its guards, renderer hung) must not block
        // every later action forever.
        {
            double awaited = std::chrono::duration<double>(
                                 tickNow - awaitingSince)
                                 .count();
            double inFlightFor = std::chrono::duration<double>(
                                     tickNow - scriptStartedAt)
                                     .count();
            bool avatar = pendingAction == "avatar";
            if (awaitingResult && !scriptInFlight &&
                embeddedScriptTimedOut(0.0, awaited, avatar)) {
                log("script result timeout after %.1fs "
                    "(action=%s); freeing slot and retrying",
                    awaited, pendingAction.c_str());
                abandonScriptSlot("result-timeout");
                noteScriptTimeout();
                st.detail = "EMBEDDED: SCRIPT TIMEOUT (RETRYING)";
                a->setStatus(st);
                lastPoll = tickNow - std::chrono::seconds(10);
            } else if (scriptInFlight &&
                       embeddedScriptTimedOut(0.0, inFlightFor,
                                              avatar)) {
                log("ExecuteScript callback timeout after %.1fs "
                    "(action=%s); freeing slot",
                    inFlightFor, pendingAction.c_str());
                abandonScriptSlot("callback-timeout");
                noteScriptTimeout();
                st.detail = "EMBEDDED: SCRIPT TIMEOUT (RETRYING)";
                a->setStatus(st);
                lastPoll = tickNow - std::chrono::seconds(10);
            }
        }
        // a31: periodic diagnostic while anything is unhealthy,
        // so a pasted console log identifies the stuck state.
        if ((!st.connected || !pageUsable || scriptInFlight ||
             awaitingResult) &&
            tickNow - lastDiagLog > std::chrono::seconds(15)) {
            lastDiagLog = tickNow;
            RECT rc{};
            if (hwnd) GetClientRect(hwnd, &rc);
            RECT b{};
            BOOL vis = FALSE;
            if (controller) {
                controller->get_Bounds(&b);
                controller->get_IsVisible(&vis);
            }
            log("diag: connected=%d login=%d inCall=%d "
                "pageUsable=%d navPending=%d navAttempts=%d "
                "errorPage=%d client=%ldx%ld bounds=%ld,%ld-%ld,%ld "
                "visible=%d scriptInFlight=%d awaiting=%d "
                "host=%s hostVisible=%d "
                "action=%s error=%s detail=%s",
                st.connected ? 1 : 0, st.loginLikely ? 1 : 0,
                st.inCall ? 1 : 0, pageUsable ? 1 : 0,
                navPending ? 1 : 0, navAttempts,
                showingErrorPage ? 1 : 0, rc.right - rc.left,
                rc.bottom - rc.top, b.left, b.top, b.right,
                b.bottom, vis ? 1 : 0, scriptInFlight ? 1 : 0,
                awaitingResult ? 1 : 0,
                hostParent ? "tab" : "separate",
                hostVisible ? 1 : 0, pendingAction.c_str(),
                st.error.c_str(), st.detail.c_str());
        }

        // Drain controller events (cap per tick; the rest next).
        for (int i = 0; i < 16; ++i) {
            AdapterEvent ev;
            {
                std::lock_guard<std::mutex> lock(a->mutex_);
                if (a->queue_.empty()) break;
                ev = a->queue_.front();
                a->queue_.pop();
            }
            handleEvent(ev);
        }

        auto now = std::chrono::steady_clock::now();
        // a38 call-gate enforcement: converge the page to the
        // desired call state. Queued while the script slot is
        // busy (the a37 dropped-end-press), retried when the
        // click did not take, capped by callGateAction.
        {
            CallAction cact = callGateAction(callGate, st.inCall,
                                             st.loginLikely);
            if (cact != CallAction::None) {
                if (scriptInFlight || awaitingResult) {
                    if (!callQueuedLogged) {
                        callQueuedLogged = true;
                        log("call %s queued: script slot busy "
                            "(action=%s), will retry",
                            cact == CallAction::ClickEnd ? "end"
                                                         : "start",
                            pendingAction.c_str());
                    }
                } else if (now - lastCallEnforce >
                           std::chrono::milliseconds(700)) {
                    lastCallEnforce = now;
                    callGate.noteDispatched(
                        cact == CallAction::ClickStart);
                    syncCallGateStatus();
                    a->setStatus(st);
                    log("enforcing call %s (attempt %d, page "
                        "inCall=%d)",
                        cact == CallAction::ClickEnd ? "end"
                                                     : "start",
                        callGate.attempts, st.inCall ? 1 : 0);
                    runAction(cact == CallAction::ClickEnd
                                  ? "end"
                                  : "start");
                    return;
                }
            } else if (callGate.desiredKnown &&
                       st.inCall != callGate.desiredInCall &&
                       !st.loginLikely &&
                       callGate.attempts >= 6 &&
                       !callQueuedLogged) {
                callQueuedLogged = true;
                syncCallGateStatus();
                a->setStatus(st);
                log("call %s gave up after %d attempts (page "
                    "inCall=%d); see not-found/clicked lines "
                    "above",
                    callGate.desiredInCall ? "start" : "end",
                    callGate.attempts, st.inCall ? 1 : 0);
            }
        }
        if (awaitingResult && !scriptInFlight) {
            runScript("window.__museVoiceResult||''", false);
            return;
        }
        // b4: manual avatar re-fetch (settings UI), same
        // policy as the browser adapter: immediate rescan
        // at the current stage, suspicion kept.
        if (a->avatarRefetchRequested_.exchange(false)) {
            avatarFetchedUrl.clear();
            avatarTriedUrl.clear();
            avatarAttempts = 0;
            avatarRescanPending = true;
            lastPoll = now - std::chrono::seconds(10);
            lastAvatarFetchOk = now;
            st.avatarDiag = "AVATAR: RE-FETCHING...";
            a->setStatus(st);
            log("avatar manual re-fetch: rescan queued "
                "(stage=%s)",
                avatarStageLabel(avatarNameKnown));
        }
        if (runChatRowClick()) return;
        if (runChatCreate()) return;
        if (!scriptInFlight &&
            now - lastPoll >
                std::chrono::seconds(browserPollIntervalSeconds(
                    a->browser_, st.loginLikely))) {
            lastPoll = now;
            // a49: usable-edge avatar rescan (cache dropped
            // in-page) instead of the regular state poll.
            runAction(avatarRescanPending ? "state-rescan"
                                          : "state");
            avatarRescanPending = false;
            return;
        }
        // a39: unmute a muted call-audio output first (a38
        // could leave it muted, silencing the voice while
        // chimes stayed audible; see probe isOutputMute).
        if (!st.loginLikely && st.inCall && !scriptInFlight &&
            !awaitingResult && st.outputMutedKnown &&
            st.outputMuted && a->volumePercent_ > 0 &&
            outputAttempts < 3 &&
            now - lastOutputEnforce >
                std::chrono::milliseconds(700)) {
            lastOutputEnforce = now;
            ++outputAttempts;
            log("enforcing output unmute (attempt %d)",
                outputAttempts);
            runAction("output-unmute");
            return;
        }
        // a13 mute gate enforcement, identical policy to CDP.
        if (!st.loginLikely && st.inCall && !scriptInFlight &&
            !awaitingResult) {
            MuteAction act = muteGateAction(
                gate, st.inCall, st.mutedKnown, st.muted,
                muteAttempts);
            if (act != MuteAction::None &&
                now - lastMuteEnforce >
                    std::chrono::milliseconds(700)) {
                lastMuteEnforce = now;
                ++muteAttempts;
                log("enforcing %s (attempt %d, page muted=%d "
                    "known=%d)",
                    act == MuteAction::ClickMute ? "mute"
                                                 : "unmute",
                    muteAttempts, st.muted ? 1 : 0,
                    st.mutedKnown ? 1 : 0);
                runAction(act == MuteAction::ClickMute ? "mute"
                                                       : "unmute");
            }
            // Mic-gate state is log-only (see the CDP
            // adapter): the settings detail line no longer
            // shows "MIC OPEN (TALK)" etc.; transitions stay
            // in the log for triage.
            std::string micLabel = micGateStateLabel(
                gate, st.mutedKnown, st.muted);
            if (!micLabel.empty() &&
                micLabel != lastMicGateLabel) {
                lastMicGateLabel = micLabel;
                log("mic gate: %s (page muted=%d known=%d "
                    "attempts=%d)",
                    micLabel.c_str(), st.muted ? 1 : 0,
                    st.mutedKnown ? 1 : 0, muteAttempts);
            }
        }
        // Chat-list discovery (enabled only, bounded
        // cadence; after call/mute enforcement so control
        // always wins the script slot).
        runChatScan();
        // b3: periodic avatar verification (see browser
        // adapter): rescan + re-fetch even if the candidate
        // URL never changes.
        if (!st.loginLikely && a->browser_.detectAvatar &&
            (avatarVerifyDue(
                 avatarNameKnown, st.avatarProvisional,
                 st.avatar != nullptr,
                 st.avatarSuspectDefault,
                 (int)std::chrono::duration_cast<
                     std::chrono::seconds>(
                     now - lastAvatarFetchOk)
                     .count()) ||
             avatarMissingRescanDue(
                 avatarNameKnown, st.avatar != nullptr,
                 (int)std::chrono::duration_cast<
                     std::chrono::seconds>(
                     now - lastAvatarFetchOk)
                     .count()))) {
            avatarFetchedUrl.clear();
            avatarTriedUrl.clear();
            avatarAttempts = 0;
            avatarRescanPending = true;
            lastAvatarFetchOk = now;
            if (st.avatarSuspectDefault)
                log("avatar verify re-fetch (suspect default: "
                    "%s)",
                    st.avatarSuspectReason.c_str());
            else if (!st.avatar)
                log("avatar still missing; rescanning "
                    "(keeping cached/recovered icon if any)");
        }
        // a24: avatar fetch (after mute enforcement above, so
        // mic control always wins the script slot; never during
        // login wait).
        if (!st.loginLikely && !scriptInFlight &&
            !awaitingResult &&
            avatarFetchDue(
                avatarWantedUrl, avatarFetchedUrl, avatarTriedUrl,
                avatarAttempts,
                (int)std::chrono::duration_cast<std::chrono::seconds>(
                    now - lastAvatarTry)
                    .count()))
            runAvatarFetch();
        // b2: live avatar frame while in a call, after
        // everything above so call / mute control always
        // wins the script slot. b4: ~10 fps (100 ms gate
        // on the 50 ms tick; each frame takes a kick-off
        // tick plus a result-poll tick).
        if (!st.loginLikely && st.inCall && !scriptInFlight &&
            !awaitingResult && a->browser_.detectAvatar &&
            liveAvatarDue((int)std::chrono::duration_cast<
                              std::chrono::milliseconds>(
                              now - lastLiveAvatar)
                              .count()))
            runLiveAvatar();
    }

    void shutdown() {
        if (controller) controller->Close();
        releaseCom(webview8);
        releaseCom(webview);
        releaseCom(controller);
        releaseCom(env);
        if (hwnd) DestroyWindow(hwnd);
        hwnd = nullptr;
        // Loader stays loaded for process lifetime on purpose:
        // WebView2 browser processes may outlive the controller
        // briefly, and unloading under them can crash on exit.
    }
};

LRESULT CALLBACK embeddedWndProc(HWND hwnd, UINT msg, WPARAM wp,
                                 LPARAM lp) {
    auto* impl = (EmbeddedAdapter::Impl*)GetWindowLongPtrW(
        hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_SIZE:
        case WM_MOVE:
        case WM_SHOWWINDOW:
        case WM_ACTIVATE:
            // a32: showing/moving/activating re-applies bounds
            // and IsVisible (blank-window fix); logs only when
            // something actually mismatched.
            if (impl) impl->refreshController("window-event",
                                              false);
            return 0;
        case WM_CLOSE:
            // Hide, never destroy: the page (and call) keeps
            // running; RELAUNCH BROWSER shows it again.
            ShowWindow(hwnd, SW_HIDE);
            return 0;
        case WM_TIMER:
            if (impl) impl->tick();
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void EmbeddedAdapter::workerMain() {
    Impl impl(this);
    HRESULT co = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(co)) {
        impl.fail("COM INIT FAILED", "RELAUNCH = RETRY");
        while (!stop_)
            std::this_thread::sleep_for(
                std::chrono::milliseconds(250));
        return;
    }
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.lpfnWndProc = embeddedWndProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));  // a49
    wc.lpszClassName = L"MuseVoiceEmbeddedBrowser";
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    RegisterClassW(&wc);
    impl.hwnd = CreateWindowExW(
        0, wc.lpszClassName,
        L"SteamVR Voice Interface for Muse - sign in here",
        WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1100,
        800, nullptr, nullptr, inst, nullptr);
    if (!impl.hwnd) {
        impl.fail("WINDOW CREATE FAILED", "RELAUNCH = RETRY");
        CoUninitialize();
        while (!stop_)
            std::this_thread::sleep_for(
                std::chrono::milliseconds(250));
        return;
    }
    SetWindowLongPtrW(impl.hwnd, GWLP_USERDATA,
                      (LONG_PTR)&impl);
    if (embedded_.showWindow) impl.showWindow();
    // b4: 50 ms tick (was 250). tick() work is time-gated
    // (poll 1 s, diag 15 s, bounds 5 s, enforcement
    // 700 ms); the faster tick only lets the live-avatar
    // kick-off/result-poll pair land at ~10 fps and makes
    // call/mute enforcement react sooner. The script slot
    // still serialises everything, control first.
    SetTimer(impl.hwnd, 1, 50, nullptr);
    impl.createEnvironment();

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
        if (stop_) break;
    }
    KillTimer(impl.hwnd, 1);
    impl.shutdown();
    CoUninitialize();
}

}  // namespace muse_voice
