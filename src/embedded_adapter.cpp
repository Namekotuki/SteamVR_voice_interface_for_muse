#include "muse_voice/embedded_adapter.hpp"
#include "muse_voice/log.hpp"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include "muse_voice/json.hpp"

namespace muse_voice {
namespace {

std::string lowerCopy(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

// (originOf lives below as embeddedOriginOf, a36.)

std::string asciiUpperTruncate(const std::string& s, size_t maxLen) {
    std::string out;
    for (unsigned char c : s) {
        if (c >= 32 && c < 127)
            out += (char)std::toupper(c);
        else if (c == '\n' || c == '\t')
            out += ' ';
        if (out.size() >= maxLen) break;
    }
    return out;
}

}  // namespace

std::string unwrapExecuteScriptResult(const std::string& json) {
    std::string t = json;
    size_t a = t.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    t = t.substr(a);
    if (t == "null") return "";
    if (!t.empty() && t[0] == '{') return t;  // already an object
    Json v;
    if (!parseJson(t, v) || !v.isString()) return "";
    return v.str;
}

std::string embeddedOriginOf(const std::string& url) {
    size_t scheme = url.find("://");
    if (scheme == std::string::npos) return "";
    size_t slash = url.find('/', scheme + 3);
    return lowerCopy(url.substr(0, slash));
}

EmbeddedPermission embeddedPermissionDecision(
    int permissionKind, const std::string& uri,
    const std::string& museUrl, const std::string& micPermission) {
    // COREWEBVIEW2_PERMISSION_KIND_MICROPHONE == 1. Anything else
    // (camera, geolocation, clipboard, ...) always keeps the
    // runtime's own prompt: this app only ever needs the mic.
    if (permissionKind != 1) return EmbeddedPermission::Default;
    std::string mode = lowerCopy(micPermission);
    if (mode == "deny") return EmbeddedPermission::Deny;
    if (mode != "allow") return EmbeddedPermission::Default;
    // Auto-allow is scoped to the configured Muse origin only,
    // so a stray page in the embedded window can never inherit it.
    std::string want = embeddedOriginOf(museUrl);
    if (want.empty() || embeddedOriginOf(uri) != want)
        return EmbeddedPermission::Default;
    return EmbeddedPermission::Allow;
}

namespace {
// Wraps a probe/fetch script so its settled JSON string lands
// in window.__museVoiceResult for the host to poll.
std::string wrapEmbeddedScript(const std::string& script) {
    return "(function(){window.__museVoiceResult=null;"
           "try{Promise.resolve(" +
           script +
           ").then(function(v){window.__museVoiceResult=v;},"
           "function(e){window.__museVoiceResult=JSON.stringify("
           "{ok:false,detail:'js-error:'+e,loginLikely:false,"
           "inCall:false,mutedKnown:false,muted:false,caption:'',"
           "title:document.title,url:location.href,muteLabel:'',"
           "unmuteLabel:'',endLabel:'',buttons:''});});}"
           "catch(e){window.__museVoiceResult=JSON.stringify("
           "{ok:false,detail:'js-error:'+e,loginLikely:false,"
           "inCall:false,mutedKnown:false,muted:false,caption:'',"
           "title:'',url:location.href,muteLabel:'',unmuteLabel:'',"
           "endLabel:'',buttons:''});}"
           "return 'pending';})()";
}
}  // namespace

std::string buildEmbeddedActionJs(const std::string& action,
                                  const BrowserConfig& cfg) {
    return wrapEmbeddedScript(buildBrowserActionJs(action, cfg));
}

std::string buildEmbeddedAvatarFetchJs(const std::string& url) {
    return wrapEmbeddedScript(buildBrowserAvatarFetchJs(url));
}

std::string buildEmbeddedLiveAvatarJs(const BrowserConfig& cfg) {
    return wrapEmbeddedScript(buildBrowserLiveAvatarJs(cfg));
}

std::string buildEmbeddedChatListScanJs(
    const BrowserConfig& cfg, bool openList) {
    return wrapEmbeddedScript(
        buildChatListScanJs(cfg.chatListSelector, openList));
}

std::string buildEmbeddedCreateSideChatJs() {
    return wrapEmbeddedScript(buildCreateSideChatJs());
}

std::string buildEmbeddedChatRowClickJs(
    const std::string& name, const std::string& rowText) {
    return wrapEmbeddedScript(
        buildChatRowClickJs(name, rowText));
}

double embeddedScriptTimeoutSeconds(bool avatarFetch) {
    // Probe/click scripts settle in well under a second (the
    // click path waits 400-900 ms in-page); the avatar fetch
    // has its own 5 s in-page timeout. Budgets sit above both.
    return avatarFetch ? 8.0 : 3.0;
}

bool embeddedScriptTimedOut(double startedSeconds,
                            double nowSeconds, bool avatarFetch) {
    return nowSeconds - startedSeconds >
           embeddedScriptTimeoutSeconds(avatarFetch);
}


// --- a32 white-screen diagnosis/recovery helpers ---

std::string embeddedSanitizeUrlForLog(const std::string& url) {
    std::string out = url;
    size_t cut = out.find_first_of("?#");
    if (cut != std::string::npos) out = out.substr(0, cut);
    // Drop userinfo (scheme://user:pass@host -> scheme://host).
    size_t scheme = out.find("://");
    if (scheme != std::string::npos) {
        size_t at = out.find('@', scheme + 3);
        size_t slash = out.find('/', scheme + 3);
        if (at != std::string::npos &&
            (slash == std::string::npos || at < slash))
            out = out.substr(0, scheme + 3) + out.substr(at + 1);
    }
    if (out.size() > 160) out = out.substr(0, 160) + "...";
    return out;
}

std::string embeddedWebErrorName(int webErrorStatus) {
    // COREWEBVIEW2_WEB_ERROR_STATUS (WebView2.h), in order.
    static const char* kNames[] = {
        "UNKNOWN",
        "CERTIFICATE_COMMON_NAME_IS_INCORRECT",
        "CERTIFICATE_EXPIRED",
        "CLIENT_CERTIFICATE_CONTAINS_ERRORS",
        "CERTIFICATE_REVOKED",
        "CERTIFICATE_IS_INVALID",
        "SERVER_UNREACHABLE",
        "TIMEOUT",
        "ERROR_HTTP_INVALID_SERVER_RESPONSE",
        "CONNECTION_ABORTED",
        "CONNECTION_RESET",
        "DISCONNECTED",
        "CANNOT_CONNECT",
        "HOST_NAME_NOT_RESOLVED",
        "OPERATION_CANCELED",
        "REDIRECT_FAILED",
        "UNEXPECTED_ERROR",
        "VALID_AUTHENTICATION_CREDENTIALS_REQUIRED",
        "VALID_PROXY_AUTHENTICATION_REQUIRED",
    };
    if (webErrorStatus >= 0 &&
        webErrorStatus < (int)(sizeof(kNames) / sizeof(kNames[0])))
        return kNames[webErrorStatus];
    return "UNKNOWN(" + std::to_string(webErrorStatus) + ")";
}

namespace {
std::string htmlEscape(const std::string& s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&#39;"; break;
            default: out += c; break;
        }
    }
    return out;
}
}  // namespace

std::string embeddedErrorPageHtml(const std::string& url,
                                  const std::string& reason) {
    std::string u = htmlEscape(url);
    std::string r = htmlEscape(reason);
    return "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
           "<title>SteamVR Voice Interface for Muse</title>"
           "<style>body{font-family:sans-serif;background:#101418;"
           "color:#e8eef2;padding:48px;line-height:1.6}"
           "a{color:#7fd4c1;font-size:20px}</style></head><body>"
           "<h1>Could not load the Muse page</h1>"
           "<p>The embedded browser could not load:</p>"
           "<p><code>" + u + "</code></p>"
           "<p>Reason: <code>" + r + "</code></p>"
           "<p>Check the network connection, then retry. "
           "The settings UI RELAUNCH button also retries.</p>"
           "<p><a href=\"" + u + "\">Retry</a></p>"
           "</body></html>";
}

double embeddedNavTimeoutSeconds() { return 20.0; }
int embeddedNavMaxAttempts() { return 3; }
bool embeddedNavTimedOut(double startedSeconds, double nowSeconds,
                         bool pending) {
    return pending &&
           nowSeconds - startedSeconds > embeddedNavTimeoutSeconds();
}

bool embeddedPageLooksUsable(const BrowserPageState& page) {
    return browserPageLooksUsable(page);
}

int embeddedAutoReloadMaxAttempts() { return 3; }

double embeddedAutoReloadDelaySeconds(int attemptsAlready) {
    // 5 s first (a slow-loading healthy page gets its chance
    // and cancels the pending reload by looking usable),
    // then back off so a down server is not hammered.
    static const double kDelays[] = {5.0, 10.0, 20.0};
    int idx = std::clamp(attemptsAlready, 0, 2);
    return kDelays[idx];
}

bool embeddedAutoReloadAllowed(int attemptsAlready, bool inCall,
                               bool loginLikely) {
    return !inCall && !loginLikely &&
           attemptsAlready < embeddedAutoReloadMaxAttempts();
}

bool embeddedWebView2VersionValid(const std::string& v) {
    if (v.empty()) return false;
    bool digit = false;
    for (size_t i = 0; i < v.size(); ++i) {
        char c = v[i];
        if (c >= '0' && c <= '9') { digit = true; continue; }
        if (c == '.' && digit && i + 1 < v.size() &&
            v[i + 1] >= '0' && v[i + 1] <= '9') {
            digit = false;
            continue;
        }
        return false;
    }
    return digit;
}

std::string embeddedWebView2TargetVersion() {
#ifdef MUSE_VOICE_WEBVIEW2_TARGET_VERSION
    // The loader rejects an unparseable version with
    // E_INVALIDARG (blank embedded window, a33), so a bad
    // SDK-header extraction must fall back, not ship.
    if (embeddedWebView2VersionValid(
            MUSE_VOICE_WEBVIEW2_TARGET_VERSION))
        return MUSE_VOICE_WEBVIEW2_TARGET_VERSION;
#endif
    return "89.0.765";
}

// ------------------------------------------------------------------
// Shared adapter plumbing (all platforms). The worker thread hosts
// the WebView2 window on Windows (embedded_webview2.cpp); elsewhere
// it just reports why the embedded browser is unavailable and
// keeps the CDP adapter as the documented path, instead of
// failing silently.
// ------------------------------------------------------------------

EmbeddedAdapter::EmbeddedAdapter(BrowserConfig browser,
                                 EmbeddedConfig embedded)
    : browser_(std::move(browser)), embedded_(std::move(embedded)) {
    volumePercent_ = browser_.volumePercent;
    status_.browserName = "WEBVIEW2";
    status_.error = "STARTING";
    worker_ = std::thread(&EmbeddedAdapter::workerMain, this);
}

EmbeddedAdapter::~EmbeddedAdapter() {
    stop_ = true;
    if (worker_.joinable()) worker_.join();
}

void EmbeddedAdapter::onEvent(AdapterEvent ev) {
    std::lock_guard<std::mutex> lock(mutex_);
    queue_.push(ev);
}

bool EmbeddedAdapter::relaunchBrowser() {
    showRequested_ = true;
    logPrintf("[muse-voice][adapter:embedded] show/retry requested "
                "from settings UI\n");
    std::fflush(stdout);
    return true;
}

bool EmbeddedAdapter::reloadBrowser() {
    reloadRequested_ = true;
    logPrintf("[muse-voice][adapter:embedded] reload requested "
                "from settings UI\n");
    std::fflush(stdout);
    return true;
}

bool EmbeddedAdapter::requestCreateSideChat() {
    // Same refusals as the CDP adapter (see there): never
    // click around the page during a call.
    if (!chatControl_.requestedEnabled()) {
        chatControl_.holdStatus("CHAT-CREATE: REFUSED (DISABLED)");
        return false;
    }
    BrowserStatus s = status();
    if (s.inCall) {
        chatControl_.holdStatus("CHAT-CREATE: REFUSED (IN CALL)");
        logPrintf("[muse-voice][adapter:embedded] create side "
                    "chat refused: call in progress\n");
        std::fflush(stdout);
        return false;
    }
    if (!s.connected || s.loginLikely) {
        chatControl_.holdStatus(
            "CHAT-CREATE: REFUSED (NOT CONNECTED)");
        return false;
    }
    chatControl_.requestCreate();
    return true;
}

bool EmbeddedAdapter::requestAvatarRefetch() {
    avatarRefetchRequested_ = true;
    logPrintf("[muse-voice][adapter:embedded] avatar "
                "re-fetch requested from settings UI\n");
    std::fflush(stdout);
    return true;
}

void EmbeddedAdapter::setHostWindow(uintptr_t parentHwnd, int x, int y,
                                    int w, int h, bool visible) {
    std::lock_guard<std::mutex> lock(mutex_);
    HostRequest next{parentHwnd, x, y, w, h, visible};
    if (next.parentHwnd == hostRequest_.parentHwnd &&
        next.x == hostRequest_.x && next.y == hostRequest_.y &&
        next.w == hostRequest_.w && next.h == hostRequest_.h &&
        next.visible == hostRequest_.visible)
        return;
    hostRequest_ = next;
    ++hostSeq_;
}

void EmbeddedAdapter::pollFeedback(std::vector<UiEvent>& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    out.insert(out.end(), feedback_.begin(), feedback_.end());
    feedback_.clear();
}

BrowserStatus EmbeddedAdapter::status() const {
    std::lock_guard<std::mutex> lock(
        const_cast<std::mutex&>(mutex_));
    return status_;
}

void EmbeddedAdapter::setStatus(const BrowserStatus& s) {
    std::lock_guard<std::mutex> lock(mutex_);
    status_ = s;
}

std::string EmbeddedAdapter::statusLine() const {
    return status().summary();
}

std::string EmbeddedAdapter::detailLine() const {
    return settingsDetailLine(status().detail);
}

std::string EmbeddedAdapter::subtitleOverride() const {
    BrowserStatus s = status();
    // a39: centre line is state only; no live caption here
    // (see BrowserAdapter::subtitleOverride). Captions still
    // feed the chat-log popup.
    if (s.loginLikely) return "LOGIN WAIT: SIGN IN IN APP WINDOW";
    if (!s.connected)
        return "EMBEDDED: " + asciiUpperTruncate(s.summary(), 32);
    return "";
}

#if !(defined(_WIN32) && defined(MUSE_VOICE_HAVE_WEBVIEW2))
void EmbeddedAdapter::workerMain() {
    BrowserStatus st;
    st.browserName = "WEBVIEW2";
#ifdef _WIN32
    st.error = "WEBVIEW2 NOT BUILT IN";
    st.detail = "USE BROWSER ADAPTER OR REBUILD WITH WEBVIEW2";
#else
    // Steam Frame standalone (Linux/SteamOS): WebView2 does not
    // exist here. The CDP adapter driving Chromium is the path
    // today; CEF is the documented embedded candidate
    // (docs/embedded-browser.md).
    st.error = "EMBEDDED: WINDOWS ONLY";
    st.detail = "USE EXTERNAL BROWSER";
#endif
    logPrintf("[muse-voice][adapter:embedded] %s (%s)\n",
                st.error.c_str(), st.detail.c_str());
    std::fflush(stdout);
    setStatus(st);
    while (!stop_) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            while (!queue_.empty()) queue_.pop();
        }
        if (!chatControl_.drainCommands().empty())
            chatControl_.holdStatus(
                "CHAT-SWITCH: EMBEDDED UNAVAILABLE");
        showRequested_ = false;
        reloadRequested_ = false;
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
}
#endif

}  // namespace muse_voice
