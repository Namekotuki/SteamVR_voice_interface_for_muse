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
#include <chrono>
#include <cstdio>
#include <functional>
#include <utility>
#include "muse_voice/embedded_adapter.hpp"
#include "muse_voice/naming.hpp"
#include <filesystem>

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
    wchar_t buf[MAX_PATH];
    DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring p(buf, n);
    size_t slash = p.find_last_of(L"\\/");
    return narrow(slash == std::wstring::npos
                      ? L"."
                      : p.substr(0, slash).c_str());
}

std::string defaultProfileDir() {
    // Project-name data folder (see naming.hpp). Pre-a20
    // profiles are not migrated.
    return (std::filesystem::path(appDataBaseDir()) /
            "embedded-profile")
        .string();
}

void ensureDir(const std::string& path) {
    std::string cur;
    for (size_t i = 0; i < path.size(); ++i) {
        cur += path[i];
        if (path[i] == '\\' || path[i] == '/')
            CreateDirectoryW(widen(cur).c_str(), nullptr);
    }
    CreateDirectoryW(widen(path).c_str(), nullptr);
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
struct EnvOptions : public ICoreWebView2EnvironmentOptions {
    std::atomic<long> refs{1};
    std::wstring args =
        L"--autoplay-policy=no-user-gesture-required";
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid,
                                             void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown ||
            riid == IID_ICoreWebView2EnvironmentOptions) {
            *ppv = static_cast<ICoreWebView2EnvironmentOptions*>(this);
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
    static HRESULT copyOut(const std::wstring& v, LPWSTR* out) {
        if (!out) return E_POINTER;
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
        return copyOut(L"", v);
    }
    HRESULT STDMETHODCALLTYPE put_Language(LPCWSTR) override {
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE get_TargetCompatibleBrowserVersion(
        LPWSTR* v) override { return copyOut(L"", v); }
    HRESULT STDMETHODCALLTYPE put_TargetCompatibleBrowserVersion(
        LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE get_AllowSingleSignOnUsingOSPrimaryAccount(
        BOOL* v) override { if (v) *v = FALSE; return S_OK; }
    HRESULT STDMETHODCALLTYPE put_AllowSingleSignOnUsingOSPrimaryAccount(
        BOOL) override { return S_OK; }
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
    bool scriptInFlight = false;   // ExecuteScript outstanding
    bool awaitingResult = false;   // polling window.__museVoiceResult
    std::string pendingAction;
    BrowserStatus st;
    MuteGate gate;
    int muteAttempts = 0;
    bool prevInCall = false;
    std::string lastButtonsLog;
    std::string lastCaption;
    bool speaking = false;
    std::chrono::steady_clock::time_point lastPoll =
        std::chrono::steady_clock::now() - std::chrono::seconds(10);
    std::chrono::steady_clock::time_point lastMuteEnforce =
        std::chrono::steady_clock::now() - std::chrono::seconds(10);
    std::chrono::steady_clock::time_point lastCaptionChange =
        std::chrono::steady_clock::now();

    explicit Impl(EmbeddedAdapter* adapter) : a(adapter) {
        st.browserName = "WEBVIEW2";
        st.error = "STARTING";
    }

    void log(const char* fmt, ...) {
        char buf[1024];
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        std::printf("[muse-voice][adapter:embedded] %s\n", buf);
        std::fflush(stdout);
    }

    void fail(const std::string& error, const std::string& detail) {
        st.connected = false;
        st.inCall = false;
        st.error = error;
        st.detail = detail;
        a->setStatus(st);
        log("error: %s (%s)", error.c_str(), detail.c_str());
    }

    void showWindow() {
        if (!hwnd) return;
        ShowWindow(hwnd, SW_SHOW);
        SetForegroundWindow(hwnd);
    }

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
        creating = true;
        createFailed = false;
        std::string profile = a->embedded_.profileDir.empty()
                                  ? defaultProfileDir()
                                  : a->embedded_.profileDir;
        ensureDir(profile);
        log("creating environment, profile=%s", profile.c_str());
        auto* options = new EnvOptions();
        auto* handler = makeCallback<
            ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
            HRESULT, ICoreWebView2Environment*>(
            IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler,
            [this](HRESULT hr, ICoreWebView2Environment* e) {
                if (FAILED(hr) || !e) {
                    creating = false;
                    createFailed = true;
                    char buf[64];
                    snprintf(buf, sizeof(buf),
                             "ENV CREATE FAILED %08lx",
                             (unsigned long)hr);
                    fail(buf, "RELAUNCH = RETRY");
                    return S_OK;
                }
                env = e;
                env->AddRef();
                createController();
                return S_OK;
            });
        HRESULT hr = createEnv(nullptr, widen(profile).c_str(),
                               options, handler);
        options->Release();
        handler->Release();
        if (FAILED(hr)) {
            creating = false;
            createFailed = true;
            char buf[64];
            snprintf(buf, sizeof(buf), "ENV CREATE FAILED %08lx",
                     (unsigned long)hr);
            fail(buf, "RELAUNCH = RETRY");
        }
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
        handler->Release();
        if (FAILED(hr)) {
            creating = false;
            createFailed = true;
            fail("CONTROLLER FAILED", "RELAUNCH = RETRY");
        }
    }

    void onControllerReady() {
        controller->get_CoreWebView2(&webview);
        if (!webview) {
            createFailed = true;
            fail("NO WEBVIEW", "RELAUNCH = RETRY");
            return;
        }
        resizeToWindow();
        controller->put_IsVisible(TRUE);

        ICoreWebView2Settings* settings = nullptr;
        if (SUCCEEDED(webview->get_Settings(&settings)) && settings) {
            settings->put_IsScriptEnabled(TRUE);
            settings->put_AreDefaultContextMenusEnabled(TRUE);
            settings->put_IsStatusBarEnabled(FALSE);
            settings->Release();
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
                args->get_PermissionKind(&kind);
                args->get_Uri(&uri);
                std::string uriStr = narrow(uri);
                if (uri) CoTaskMemFree(uri);
                EmbeddedPermission decision =
                    embeddedPermissionDecision(
                        (int)kind, uriStr, a->browser_.url,
                        a->embedded_.micPermission);
                log("permission kind=%d uri=%s decision=%s",
                    (int)kind, uriStr.c_str(),
                    decision == EmbeddedPermission::Allow
                        ? "allow"
                        : decision == EmbeddedPermission::Deny
                              ? "deny"
                              : "prompt");
                if (decision == EmbeddedPermission::Allow)
                    args->put_State(
                        COREWEBVIEW2_PERMISSION_STATE_ALLOW);
                else if (decision == EmbeddedPermission::Deny)
                    args->put_State(
                        COREWEBVIEW2_PERMISSION_STATE_DENY);
                // Default: leave state alone; WebView2 prompts
                // in the embedded window.
                return S_OK;
            });
        webview->add_PermissionRequested(perm, &token);
        perm->Release();

        auto* nav = makeCallback<
            ICoreWebView2NavigationCompletedEventHandler,
            ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*>(
            IID_ICoreWebView2NavigationCompletedEventHandler,
            [this](ICoreWebView2*,
                   ICoreWebView2NavigationCompletedEventArgs* args) {
                BOOL ok = FALSE;
                args->get_IsSuccess(&ok);
                log("navigation completed success=%d", ok ? 1 : 0);
                lastPoll = std::chrono::steady_clock::now() -
                           std::chrono::seconds(10);
                return S_OK;
            });
        webview->add_NavigationCompleted(nav, &token);
        nav->Release();

        auto* procFail = makeCallback<
            ICoreWebView2ProcessFailedEventHandler, ICoreWebView2*,
            ICoreWebView2ProcessFailedEventArgs*>(
            IID_ICoreWebView2ProcessFailedEventHandler,
            [this](ICoreWebView2*,
                   ICoreWebView2ProcessFailedEventArgs* args) {
                COREWEBVIEW2_PROCESS_FAILED_KIND kind{};
                args->get_ProcessFailedKind(&kind);
                log("process failed kind=%d", (int)kind);
                st.detail = "WEBVIEW PROCESS FAILED: RELAUNCH";
                a->setStatus(st);
                return S_OK;
            });
        webview->add_ProcessFailed(procFail, &token);
        procFail->Release();

        st.connected = true;
        st.pageFound = true;
        st.error.clear();
        st.detail = "EMBEDDED WINDOW: SIGN IN IF ASKED";
        a->setStatus(st);
        log("ready, navigating to %s", a->browser_.url.c_str());
        webview->Navigate(widen(a->browser_.url).c_str());
        if (a->embedded_.showWindow) showWindow();
    }

    void resizeToWindow() {
        if (!controller || !hwnd) return;
        RECT rc{};
        GetClientRect(hwnd, &rc);
        controller->put_Bounds(rc);
    }

    // --- page state / actions (shared JS with the CDP adapter) ---

    void applyPageState(const BrowserPageState& page) {
        if (page.loginLikely != st.loginLikely)
            log("%s", page.loginLikely
                          ? "login wait: sign in in the embedded "
                            "window (polling slowed, input "
                            "untouched)"
                          : "login detected: resuming control");
        st.connected = true;
        st.pageFound = true;
        st.loginLikely = page.loginLikely;
        st.inCall = page.inCall;
        st.mutedKnown = page.mutedKnown;
        st.muted = page.muted;
        st.caption = page.caption;
        st.pageTitle = page.title;
        st.buttonsDiag = page.buttons;
        if (!page.museName.empty() &&
            page.museName != st.museName)
            log("connected Muse name: %s (via %s)",
                page.museName.c_str(),
                page.museNameSource.c_str());
        if (!page.museName.empty()) {
            st.museName = page.museName;
            st.museNameSource = page.museNameSource;
        }
        if (page.detail.rfind("clicked:", 0) == 0)
            st.lastClicked = page.detail.substr(8);
        if (page.inCall && !prevInCall) {
            gate.onCallAppeared(a->browser_.pttMode == "mute",
                                a->browser_.startMuted);
            muteAttempts = 0;
            log("call UI appeared: end='%s' mute='%s' "
                "unmute='%s' muted=%d known=%d desiredMuted=%d",
                page.endLabel.c_str(), page.muteLabel.c_str(),
                page.unmuteLabel.c_str(), page.muted ? 1 : 0,
                page.mutedKnown ? 1 : 0,
                gate.desiredKnown && gate.desiredMuted ? 1 : 0);
        } else if (!page.inCall && prevInCall) {
            gate.onCallEnded();
            muteAttempts = 0;
        }
        prevInCall = page.inCall;
        if (page.inCall && !page.buttons.empty() &&
            page.buttons != lastButtonsLog) {
            lastButtonsLog = page.buttons;
            log("buttons: %s", page.buttons.c_str());
        }
        if (page.detail.rfind("not-found:", 0) == 0)
            log("%s; visible buttons: %s", page.detail.c_str(),
                page.buttons.empty() ? "(none / not in call)"
                                     : page.buttons.c_str());
        st.desiredMutedKnown = gate.desiredKnown;
        st.desiredMuted = gate.desiredMuted;
        st.error.clear();
        if (!page.inCall)
            st.detail = page.loginLikely
                            ? "SIGN IN IN THE EMBEDDED WINDOW"
                            : "EMBEDDED (WEBVIEW2)";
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
        a->setStatus(st);
    }

    bool runScript(const std::string& js, bool awaitResult) {
        if (!webview || scriptInFlight) return false;
        scriptInFlight = true;
        auto* handler = makeCallback<
            ICoreWebView2ExecuteScriptCompletedHandler, HRESULT,
            LPCWSTR>(
            IID_ICoreWebView2ExecuteScriptCompletedHandler,
            [this, awaitResult](HRESULT hr, LPCWSTR result) {
                scriptInFlight = false;
                if (FAILED(hr)) {
                    log("ExecuteScript failed %08lx",
                        (unsigned long)hr);
                    awaitingResult = false;
                    return S_OK;
                }
                std::string inner =
                    unwrapExecuteScriptResult(narrow(result));
                if (awaitResult) {
                    // Kick-off script returned; the settled page
                    // state is polled from window.__museVoiceResult.
                    awaitingResult = true;
                    return S_OK;
                }
                if (inner.empty()) return S_OK;  // not settled yet
                awaitingResult = false;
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
        pendingAction = action;
        return runScript(
            buildEmbeddedActionJs(action, a->browser_), true);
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
        st.desiredMutedKnown = gate.desiredKnown;
        st.desiredMuted = gate.desiredMuted;
        log("event %s (inCall=%d muted=%d known=%d "
            "desiredMuted=%s)",
            toString(ev), st.inCall ? 1 : 0, st.muted ? 1 : 0,
            st.mutedKnown ? 1 : 0,
            gate.desiredKnown ? (gate.desiredMuted ? "1" : "0")
                              : "-");
        switch (ev) {
            case AdapterEvent::ConversationStarted:
                if (!st.inCall) runAction("start");
                break;
            case AdapterEvent::ConversationStopped:
                if (st.inCall) runAction("end");
                break;
            case AdapterEvent::TalkStarted:
                if (a->browser_.pttMode == "mute" && !st.inCall)
                    runAction("start");
                break;
            case AdapterEvent::TalkStopped:
            case AdapterEvent::MuteOn:
            case AdapterEvent::MuteOff:
                break;  // gate enforcement in tick()
        }
        a->setStatus(st);
    }

    void tick() {
        if (a->stop_) {
            PostQuitMessage(0);
            return;
        }
        if (a->showRequested_.exchange(false)) {
            showWindow();
            if (createFailed && !webview) createEnvironment();
            else if (webview && st.loginLikely) showWindow();
        }
        if (!webview) return;  // events stay queued until ready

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
        if (awaitingResult && !scriptInFlight) {
            runScript("window.__museVoiceResult||''", false);
            return;
        }
        if (!scriptInFlight &&
            now - lastPoll >
                std::chrono::seconds(browserPollIntervalSeconds(
                    a->browser_, st.loginLikely))) {
            lastPoll = now;
            runAction("state");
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
            std::string micDetail;
            if (gate.desiredKnown && gate.desiredMuted)
                micDetail = (st.mutedKnown && st.muted)
                                ? "MIC MUTED (PTT GATE)"
                                : "MIC OPEN? MUTING...";
            else if (gate.desiredKnown)
                micDetail = (st.mutedKnown && !st.muted)
                                ? "MIC OPEN (TALK)"
                                : "MIC MUTED? UNMUTING...";
            if (!micDetail.empty() && st.detail != micDetail) {
                st.detail = micDetail;
                st.desiredMutedKnown = gate.desiredKnown;
                st.desiredMuted = gate.desiredMuted;
                a->setStatus(st);
            }
        }
    }

    void shutdown() {
        if (controller) controller->Close();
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
            if (impl) impl->resizeToWindow();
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
    SetTimer(impl.hwnd, 1, 250, nullptr);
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
