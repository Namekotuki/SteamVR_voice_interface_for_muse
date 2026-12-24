#pragma once
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <queue>
#include <string>
#include <thread>
#include <vector>
#include "muse_voice/adapter.hpp"

namespace muse_voice {

// Browser adapter (a8, login-wait fix in a9, Chromium-first
// selection in a10): drives the Muse web app in a real browser
// running in the background, instead of a (nonexistent) public API.
//
// How: launch a Chromium-family browser (Chromium / Chrome / Edge,
// see browser_launch.hpp for detection and the Steam Frame
// standalone rationale) with a DEDICATED profile and a local-only
// remote-debugging port, then talk Chrome DevTools Protocol (CDP)
// over a loopback WebSocket: Runtime.evaluate clicks the
// voice-conversation buttons and reads page state back.
//
// Why CDP over WebView2 embedding: WebView2 needs the WebView2 SDK /
// COM and is painful to cross-compile with MinGW; CDP needs only a
// socket, works with the Edge already on every Windows PC, keeps the
// login in a normal browser profile the user signs into themselves
// (this app never sees credentials), and is testable headlessly
// against a mock CDP server.
//
// Honesty notes:
//  - The Muse web DOM is not a public API. Button lookup is
//    heuristic (aria-label / text patterns) and every pattern and
//    CSS selector is configurable in the config file so a page redesign
//    can be fixed without recompiling.
//  - Login wait (a9): while the page looks like a sign-in form the
//    adapter must not interfere with typing. The probe returns
//    immediately on a cheap URL / email-input check (no button
//    scan, no innerText/getComputedStyle layout work), polling
//    drops to loginPollSeconds, and controller actions never click
//    anything on the login page. a8 scanned every button/link
//    once a second even on the login form, which could keep a
//    busy PC (VR streaming + browser) from finishing page
//    hydration, leaving the "next" button disabled after typing.
//  - Push-to-talk: the web voice UI has no hold-to-talk button we
//    can rely on, so PTT is emulated with mute toggling
//    (unmute while held, mute on release). See browser_ptt_mode.
//  - The debugging port is bound to 127.0.0.1, but any local
//    process could still drive that browser profile. That is why
//    the profile is dedicated to Muse and nothing else.

struct BrowserConfig {
    std::string url = "https://muse.ai";
    // a10: which Chromium-family browser to use.
    // "auto" (platform priority: Windows Edge>Chrome>Chromium so the
    // signed-in a8/a9 Edge profile carries over; Linux/SteamOS
    // Chromium>Chrome>Edge for the Steam Frame standalone),
    // or "chromium" | "chrome" | "edge" to pin one.
    std::string kind = "auto";
    // Explicit executable path (any Chromium-family build). Wins
    // over kind-based detection; kind then only selects the
    // profile/port unless left "auto" (inferred from the file name).
    std::string executable;
    // Legacy a8/a9 key (browser_path), kept as an alias of
    // executable so existing config files keep working.
    std::string browserPath;
    std::string profileDir;    // empty = per-kind app-data default
    int debugPort = 9333;      // base port; per-kind offset added
    // Extra launch flags, space-separated (no quoting), appended
    // before the URL. Escape hatch for SteamOS/Chromium quirks.
    std::string extraArgs;
    bool autoLaunch = true;    // launch browser if port not answering
    // a11 recovery: cap on automatic (re)launches between successful
    // connections, and the minimum gap between launches (a starting
    // browser needs time to open its debug port; relaunching into
    // the same dedicated profile meanwhile is a no-op at best).
    // Hitting the cap stops auto-recovery until the user presses
    // RELAUNCH BROWSER in the settings UI, so a browser the user
    // closed on purpose is not resurrected forever.
    int maxLaunchAttempts = 5;
    int relaunchCooldownSeconds = 20;
    // "mute": PTT hold = unmute, release = mute. "none": PTT ignored.
    std::string pttMode = "mute";
    // a13: in PTT-mute mode a freshly opened call starts muted.
    // Before a13 nothing muted the page after "start", so entering
    // the call left the mic open indefinitely ("always in dialogue"
    // on-device report) until a talk press/release cycle happened.
    bool startMuted = true;
    // State-probe cadence. While the page looks like a login form
    // the interval stretches to loginPollSeconds so the adapter
    // stays out of the way of typing (a9).
    int pollSeconds = 1;
    int loginPollSeconds = 10;
    // Optional CSS selectors; when set they win over text patterns.
    // loginSelector overrides the built-in sign-in-form detection.
    std::string startSelector, endSelector, muteSelector,
        unmuteSelector, captionSelector, loginSelector;
    // a17: element whose text is the connected Muse's name.
    // When empty, the probe tries conservative heuristics
    // ("talk to <name>" button labels, page title patterns).
    std::string nameSelector;
    bool detectName = true;  // browser_detect_name
    // Comma-separated lowercase substrings matched against button
    // aria-label / title / text (case-insensitive).
    // a13: wider pattern sets. The in-call mute control is an icon
    // button whose label varies by locale/build ("Mute microphone",
    // "マイクをミュート", "ミュートを解除", "Turn off microphone",
    // ...); a12 only knew mute/ミュート vs unmute/解除, so a label
    // like "マイクをオフ" was never found and PTT release silently
    // did nothing. Unmute patterns are matched first (see find()).
    std::string startPatterns =
        "start voice,voice chat,voice conversation,talk to,"
        "音声,会話を始,会話を開始,通話を開始,音声会話";
    std::string endPatterns =
        "end call,hang up,end conversation,leave call,stop voice,"
        "close voice,通話を終了,会話を終了,終了,切断,退出";
    std::string mutePatterns =
        "mute,ミュート,消音,マイクをオフ,マイクオフ,mic off,"
        "microphone off,turn off microphone,disable microphone,"
        "マイクを切";
    std::string unmutePatterns =
        "unmute,ミュート解除,ミュートを解除,解除,マイクをオン,"
        "マイクオン,mic on,microphone on,turn on microphone,"
        "enable microphone,マイクを入";
};

struct BrowserStatus {
    bool connected = false;    // CDP WebSocket is up
    bool browserLaunched = false;
    // a10: resolved browser actually in use ("EDGE", "CHROMIUM", ...)
    // and its CDP port, for the dashboard/desktop settings UI.
    std::string browserName;
    int debugPort = 0;
    bool pageFound = false;    // a Muse page target is attached
    bool loginLikely = false;  // page looks like a sign-in screen
    bool inCall = false;       // voice conversation UI detected
    bool mutedKnown = false;
    bool muted = false;
    // a13 diagnostics: what the adapter wants the mic to be (PTT
    // gate), the last button it actually clicked, and the visible
    // button labels the probe last saw. Shown/logged so a mute
    // button that is not being found can be identified on device
    // instead of guessed at.
    bool desiredMutedKnown = false;
    bool desiredMuted = false;
    std::string lastClicked;   // e.g. "mute:マイクをミュート"
    std::string buttonsDiag;   // "label | label | ..."
    std::string caption;       // latest aria-live text, if any
    std::string pageTitle;
    // a17: detected Muse name + where it came from
    // ("selector" | "talk-to" | "title" | ""), for the UI/logs.
    std::string museName;
    std::string museNameSource;
    std::string error;         // last error, empty when healthy
    // a11 recovery diagnostics, shown under the BROWSER: line so
    // "NOT REACHABLE" can be told apart on device: window closed /
    // process gone (port closed, relaunching), profile already in
    // use without a debug port (launched but port stays closed),
    // tab closed (port answers, no page target), CDP dropped
    // mid-session (was connected, reconnecting).
    std::string detail;        // e.g. "PORT 9333 CLOSED - RELAUNCH 2/5"
    int reconnectAttempt = 0;  // consecutive failed connect tries
    int launchAttempts = 0;    // launches since last successful connect
    int nextRetrySeconds = 0;  // countdown to next connect try, 0 = now
    // Short ASCII line for dashboard / panel, e.g. "CONNECTED IN CALL".
    std::string summary() const;
};

// Page state as reported by the in-page probe script.
struct BrowserPageState {
    bool ok = false;
    bool loginLikely = false;
    bool inCall = false;
    bool mutedKnown = false;
    bool muted = false;
    std::string caption;
    std::string title;
    std::string url;
    std::string detail;  // what the action script did / found
    // a13: labels of the buttons the probe matched / saw, for
    // on-device diagnosis of mute-button lookup failures.
    std::string muteLabel, unmuteLabel, endLabel;
    std::string buttons;  // visible button labels, "a | b | c"
    std::string museName;       // a17, see BrowserStatus
    std::string museNameSource;
};

// a13 PTT mute gate (pure, unit-tested): tracks the mic state the
// adapter wants, independent of what the page currently shows.
// The worker enforces it after every event and poll, so a call
// that opens late (start click, UI appears seconds later), a talk
// release that arrives before the call UI exists, or a mute click
// that did not register all converge to the desired state instead
// of leaving the mic open.
struct MuteGate {
    bool desiredKnown = false;
    bool desiredMuted = false;
    void onEvent(AdapterEvent ev, bool pttMuteMode, bool startMuted);
    // Call UI appeared without an app-side event (user started the
    // call in the browser window): PTT mode still starts muted.
    void onCallAppeared(bool pttMuteMode, bool startMuted);
    void onCallEnded();
};
enum class MuteAction { None, ClickMute, ClickUnmute };
// Decides the next enforcement click. attempts caps retries so a
// wrong muted-state reading cannot toggle the mic forever; a
// clicked-but-unverifiable state (mutedKnown=false after a click)
// is trusted after one attempt for the same reason.
MuteAction muteGateAction(const MuteGate& gate, bool inCall,
                          bool mutedKnown, bool muted, int attempts);

// Builds the in-page JS for one action ("start" | "end" | "mute" |
// "unmute" | "state"). The script returns a JSON string describing
// the page state after the action. Exposed for unit tests.
std::string buildBrowserActionJs(const std::string& action,
                                 const BrowserConfig& cfg);
// Parses the JSON string the probe script returns.
bool parseBrowserPageState(const std::string& json,
                           BrowserPageState& out);
// Effective state-probe interval (seconds), clamped to sane ranges.
// Login wait never polls faster than 5s, whatever the config says:
// the whole point is to leave the sign-in form alone.
int browserPollIntervalSeconds(const BrowserConfig& cfg,
                               bool loginLikely);

// a11 recovery policy (pure functions, unit-tested):
// delay before connect attempt N+1 after N consecutive failures.
// Quick at first (browser may just be starting), capped so a dead
// browser is not hammered and the UI countdown stays readable.
int browserReconnectDelaySeconds(int consecutiveFailures);
// Whether an automatic relaunch may fire now. Manual RELAUNCH
// always may (explicit user action, resets the attempt counter).
bool browserShouldRelaunch(const BrowserConfig& cfg, bool manual,
                           int launchAttempts,
                           int secondsSinceLastLaunch);
// Chromium writes <profile>/DevToolsActivePort (port on line 1)
// when remote debugging is on. Reading it finds the real port of
// an already-running browser even if it differs from the
// configured one (port mismatch / browser restarted by an update).
// Returns 0 when absent/unparsable.
int parseDevToolsActivePort(const std::string& fileContents);
// Second line of DevToolsActivePort: the browser-level WebSocket
// path ("/devtools/browser/<guid>"). a12: when the HTTP discovery
// endpoints do not answer (CDP HTTP NO REPLY on device, and the
// chrome://inspect remote-debugging server which 404s /json/*),
// this path lets us connect the browser-level WebSocket directly
// and use Target.* instead of HTTP. Empty when absent/invalid.
std::string parseDevToolsActivePortPath(const std::string& fileContents);

// a12 HTTP response framing (pure, unit-tested). The a11 client
// read until the server closed the connection and treated a recv
// timeout as total failure, discarding a complete response. If
// the browser keeps the connection alive (ignores
// "Connection: close"), every /json/list then looks like
// "CDP HTTP NO REPLY" even though the body arrived. This helper
// decides from the headers alone whether the response is complete
// (Content-Length satisfied, or chunked terminator seen) and
// extracts the decoded body.
bool parseCdpHttpResponse(const std::string& resp, int& statusCode,
                          std::string& body);
bool cdpHttpResponseComplete(const std::string& resp);

// a12 tab-proliferation guard helpers (pure, unit-tested).
// A page target is only ever adopted if it is the Muse page or a
// blank/new-tab page we may navigate; arbitrary other pages are
// never driven (and never spawn a replacement tab per retry).
bool isBlankPageUrl(const std::string& url);
bool isMusePageUrl(const std::string& url, const std::string& museUrl);

class BrowserAdapter : public IAdapter {
public:
    explicit BrowserAdapter(BrowserConfig cfg);
    ~BrowserAdapter() override;
    void onEvent(AdapterEvent ev) override;
    std::string name() const override { return "browser"; }
    void pollFeedback(std::vector<UiEvent>& out) override;
    std::string subtitleOverride() const override;
    std::string statusLine() const override;
    std::string detailLine() const override {
        return status().detail;
    }
    bool relaunchBrowser() override;
    std::string museName() const override {
        return status().museName;
    }
    BrowserStatus status() const;

private:
    void workerMain();
    void setStatus(const BrowserStatus& s);
    BrowserConfig cfg_;
    std::thread worker_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> relaunchRequested_{false};
    std::mutex mutex_;
    std::condition_variable cv_;
    std::queue<AdapterEvent> queue_;
    BrowserStatus status_;
    std::vector<UiEvent> feedback_;
};

}  // namespace muse_voice
