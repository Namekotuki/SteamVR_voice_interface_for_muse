#include "muse_voice/embedded_adapter.hpp"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include "muse_voice/json.hpp"

namespace muse_voice {
namespace {

std::string lowerCopy(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

// "https://muse.ai/path" -> "https://muse.ai"
std::string originOf(const std::string& url) {
    size_t scheme = url.find("://");
    if (scheme == std::string::npos) return "";
    size_t slash = url.find('/', scheme + 3);
    return lowerCopy(url.substr(0, slash));
}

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
    std::string want = originOf(museUrl);
    if (want.empty() || originOf(uri) != want)
        return EmbeddedPermission::Default;
    return EmbeddedPermission::Allow;
}

std::string buildEmbeddedActionJs(const std::string& action,
                                  const BrowserConfig& cfg) {
    return "(function(){window.__museVoiceResult=null;"
           "try{Promise.resolve(" +
           buildBrowserActionJs(action, cfg) +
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

bool embeddedBrowserSupported() {
#if defined(_WIN32) && defined(MUSE_VOICE_HAVE_WEBVIEW2)
    return true;
#else
    return false;
#endif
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
    std::printf("[muse-voice][adapter:embedded] show/retry requested "
                "from settings UI\n");
    std::fflush(stdout);
    return true;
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
    return status().detail;
}

std::string EmbeddedAdapter::subtitleOverride() const {
    BrowserStatus s = status();
    if (!s.caption.empty() && s.inCall) {
        std::string cap = asciiUpperTruncate(s.caption, 42);
        if (!cap.empty()) return cap;
    }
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
    st.detail = "USE BROWSER (CHROMIUM) ON STEAMOS";
#endif
    std::printf("[muse-voice][adapter:embedded] %s (%s)\n",
                st.error.c_str(), st.detail.c_str());
    std::fflush(stdout);
    setStatus(st);
    while (!stop_) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            while (!queue_.empty()) queue_.pop();
        }
        showRequested_ = false;
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
}
#endif

}  // namespace muse_voice
