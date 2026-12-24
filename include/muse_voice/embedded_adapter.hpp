#pragma once
#include <atomic>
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
//     hosted in our own window with our own dedicated profile.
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
    // Show the embedded window at startup (needed for first
    // sign-in). Closing it only hides it; RELAUNCH BROWSER in
    // the settings UI shows it again.
    bool showWindow = true;
    // Microphone permission for the Muse origin:
    //   prompt = WebView2 shows its permission prompt (default)
    //   allow  = auto-allow mic for the configured Muse origin
    //            only (never for other origins/kinds)
    //   deny   = always deny (voice will not work; for testing)
    std::string micPermission = "prompt";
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
// microphone, only on the configured Muse origin, and only when
// the user opted in via embedded_mic_permission = allow, is ever
// auto-allowed; everything else keeps the runtime prompt.
EmbeddedPermission embeddedPermissionDecision(
    int permissionKind, const std::string& uri,
    const std::string& museUrl, const std::string& micPermission);

// ExecuteScript does not await promises, but the shared probe
// script returns one after a click (it waits for the page to
// settle, a13). This wraps it so the settled JSON lands in
// window.__museVoiceResult, which the host polls. Pure/testable.
std::string buildEmbeddedActionJs(const std::string& action,
                                  const BrowserConfig& cfg);

// True when this build/platform can actually host the embedded
// browser (Windows + WebView2 SDK compiled in). The dashboard
// still offers EMBEDDED elsewhere so the status line can explain
// itself instead of the button silently doing nothing.
bool embeddedBrowserSupported();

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
    std::string museName() const override {
        return status().museName;
    }
    BrowserStatus status() const;

    struct Impl;  // defined in embedded_webview2.cpp

private:
    BrowserConfig browser_;
    EmbeddedConfig embedded_;
    std::thread worker_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> showRequested_{false};
    std::mutex mutex_;
    std::queue<AdapterEvent> queue_;
    BrowserStatus status_;
    std::vector<UiEvent> feedback_;
    void workerMain();
    void setStatus(const BrowserStatus& s);
    friend struct Impl;
};

}  // namespace muse_voice
