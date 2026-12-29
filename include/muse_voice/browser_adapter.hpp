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
    // a10/a47: which browser to use. "auto" (platform
    // priority: Windows Edge>Chrome so the signed-in a8/a9
    // Edge profile carries over; Linux/SteamOS
    // Chromium>Chrome>Edge for the Steam Frame standalone),
    // or "chrome" | "edge" | "chromium" (Linux/SteamOS) to
    // pin one. An unsupported value from an old config
    // falls back to "auto" (normalizeBrowserKind). See
    // browser_launch.hpp.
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
    // App UI language ("en" | "ja"), copied from
    // Config.language by the shell (not a config-file
    // key of its own). Passed to the external browser
    // as --lang=<code> at launch so its menus/settings
    // match the app; on Linux/SteamOS the browser UI
    // otherwise follows the system locale and the
    // in-browser "Preferred languages" setting only
    // covers web content. See browserLaunchArgs.
    std::string uiLanguage = "en";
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
    // a24: avatar image of the connected Muse. When the
    // connection succeeds the top-left icon switches from the
    // generic mark to that Muse's own avatar, fetched from the
    // page (designs differ per Muse; nothing is bundled).
    // avatarSelector: element that is / contains the avatar
    // image (CSS selector), exact when set. Otherwise the probe
    // scores visible images heuristically (avatar-ish alt/class,
    // square, icon-sized, near a "talk to <name>" control) and
    // only adopts a confident match. detectAvatar=false turns
    // the whole thing off (generic mark always).
    std::string avatarSelector;
    bool detectAvatar = true;  // browser_detect_avatar
    // b2: call-audio volume percent 0-100 (Call tab /
    // call_volume_percent). The probe applies it to the
    // page's call media elements on every state poll; the
    // shell updates it live via IAdapter::setCallVolume.
    int volumePercent = 100;
    // a25: chat-log popup. chatSelector optionally points at
    // the transcript container (or one message element) when
    // the heuristic message scan misses; detectChat=false
    // stops transcript reading entirely (caption fallback in
    // the shell still applies). Messages are only read while
    // a call UI is up, never during login wait.
    std::string chatSelector;
    bool detectChat = true;  // browser_detect_chat
    // a48: element that means "Muse is typing / generating"
    // when set (exact); empty = heuristics. No positive
    // evidence = standby, never thinking by default.
    std::string thinkingSelector;
    // Chat switching: optional CSS selector for the chat
    // list (browser_chat_list_selector), tried first by
    // the discovery scan when the heuristic sidebar scan
    // finds names without ids. May point at the list
    // container or at the entry elements. Shared by the
    // embedded adapter (same BrowserConfig / probe JS).
    std::string chatListSelector;
    // Comma-separated lowercase substrings matched against button
    // aria-label / title / text (case-insensitive).
    // a13: wider pattern sets. The in-call mute control is an icon
    // button whose label varies by locale/build ("Mute microphone",
    // "マイクをミュート", "ミュートを解除", "Turn off microphone",
    // ...); a12 only knew mute/ミュート vs unmute/解除, so a label
    // like "マイクをオフ" was never found and PTT release silently
    // did nothing. Unmute patterns are matched first (see find()).
    // a34: the start control on the real page is labelled
    // just 通話 (seen in the on-device button list), which
    // the old set never matched; meanwhile bare 音声 / 終了 /
    // 解除 matched unrelated controls and message text.
    // Matching is scored (exact > prefix > mention) and
    // gated to control-shaped elements in the probe, so
    // short generic words like 通話 / call are safe here.
    // a36: find() only accepts exact/prefix matches, so
    // labels that merely contain a pattern later in the
    // string (マイクをミュート) need their own pattern here
    // instead of relying on containment -- containment is
    // what let task-list titles mentioning ミュート/通話
    // be clicked.
    std::string startPatterns =
        "start voice,voice chat,voice conversation,talk to,"
        "voice call,start call,begin call,start talking,call,talk,"
        "音声通話,通話,会話を始,会話を開始,通話を開始,"
        "音声会話,音声で話す,声で話す,話しかける";
    std::string endPatterns =
        "end call,end voice call,hang up,end conversation,"
        "leave call,stop voice,close voice,finish call,"
        "通話を終了,会話を終了,通話終了,会話終了,通話を切る,"
        "切断,退出,電話を切る";
    std::string mutePatterns =
        "mute,ミュート,消音,マイクをオフ,マイクオフ,"
        "マイクをミュート,マイクのミュート,mic off,"
        "microphone off,turn off microphone,disable microphone,"
        "マイクを切";
    std::string unmutePatterns =
        "unmute,ミュート解除,ミュートを解除,ミュートを外す,"
        "マイクのミュートを解除,マイクをオン,"
        "マイクオン,mic on,microphone on,turn on microphone,"
        "enable microphone,マイクを入";
};

struct BrowserStatus {
    bool connected = false;    // CDP WebSocket is up
    bool browserLaunched = false;
    // a10: resolved browser actually in use ("EDGE", "CHROMIUM", ...)
    // for the dashboard/desktop settings UI.
    std::string browserName;
    bool pageFound = false;    // a Muse page target is attached
    bool loginLikely = false;  // page looks like a sign-in screen
    bool inCall = false;       // voice conversation UI detected
    bool mutedKnown = false;
    bool muted = false;
    bool outputMutedKnown = false;  // a39, see BrowserPageState
    bool outputMuted = false;
    // a44: a start/end transition the user asked for is still
    // converging (CallGate), so the shell keeps showing the
    // desired state instead of the page state. The desired
    // mic/call states themselves stay worker-private; they are
    // in the diagnostic log lines.
    bool callTransitionPending = false;
    std::string caption;       // latest aria-live text, if any
    // a25: chat transcript tail + diagnostics (see IAdapter).
    std::vector<ChatMessage> chatMessages;
    std::string chatDiag;  // "CHAT: 3 MSG (DOM)" etc.
    // a17: detected Muse name, for the UI. Where it came
    // from ("selector" | "talk-to" | "title") is log-only
    // (BrowserPageState::museNameSource).
    std::string museName;
    // a48: page shows a typing/generating indicator.
    bool thinking = false;
    // a24: fetched avatar image (null until fetched / on
    // failure), where the candidate came from, and a short
    // diagnostics line. The image URL itself is deliberately
    // not kept here (it may be signed); the worker tracks it
    // privately only to notice changes.
    AvatarImagePtr avatar;
    // b2: live (animated) call-screen avatar frame, captured
    // ~4x/s while a call is up for the chat-log overlay's
    // left column only. Null when not in a call / capture
    // fails; the shell then shows the still avatar. Never
    // cached, never used for panel/dashboard icons.
    AvatarImagePtr liveAvatar;
    bool avatarProvisional = false;  // b1: fetched pre-name
    // b3: suspected default picture + short reason
    // ("default-hint" / "flat-generic" / "same-as-early").
    bool avatarSuspectDefault = false;
    std::string avatarSuspectReason;
    // Bounded acceptance settled a suspect picture (see
    // AvatarAcceptanceTracker): no longer re-checked, but
    // a differing cached avatar still wins over it.
    bool avatarAcceptedSuspect = false;
    std::string avatarDiag;    // "AVATAR: OK (IMG)" etc.
    std::string error;         // last error, empty when healthy
    // a11 recovery diagnostics, shown under the BROWSER: line so
    // "NOT REACHABLE" can be told apart on device: window closed /
    // process gone (port closed, relaunching), profile already in
    // use without a debug port (launched but port stays closed),
    // tab closed (port answers, no page target), CDP dropped
    // mid-session (was connected, reconnecting).
    std::string detail;        // e.g. "PORT 9333 CLOSED - RELAUNCH 2/5"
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
    std::string startLabel, muteLabel, unmuteLabel, endLabel;
    std::string buttons;  // visible button labels, "a | b | c"
    std::string museName;       // a17, see BrowserStatus
    std::string museNameSource;
    // a24: avatar candidate found by the probe. avatarUrl is
    // only used to fetch the pixels and to notice changes; it
    // is never logged in full or shown in the UI.
    std::string avatarUrl;
    std::string avatarSource;
    std::string avatarDiag;  // probe-side note, e.g. "imgs=12 best=40"
    // a25: chat messages found by the probe (tail, oldest
    // first) and where they came from ("selector"|"dom"|"").
    std::vector<ChatMessage> chatMessages;
    std::string chatSource;
    // a46: role breakdown from the probe, counts + which
    // signals fired ("roles u=2 m=3 ?=1 [geometry:2,...]").
    // No message text.
    std::string chatRoleDiag;
    // a38: page-side audio output diagnostics (media elements /
    // AudioContexts: muted, volume, paused, state), so "the
    // Muse's voice is not audible" can be told apart from the
    // log: element muted/suspended vs playing-but-routed to
    // another output device.
    std::string audioDiag;
    // a39: call-audio output mute toggle (通話音声をミュート),
    // distinct from the mic mute. a38's mic-mute retry could
    // click it and silence the Muse's voice; the probe now
    // excludes it from mic lookup and reports its state so
    // the worker can unmute a muted output.
    bool outputMutedKnown = false;
    bool outputMuted = false;
    // a44: page-level error the probe can see ("" normally,
    // "timed-out" / "http-error" / "page-error" when the page
    // shows an error instead of the app and no call controls
    // exist). Code only, never page text. The embedded
    // adapter auto-reloads on this (bounded, never in a call).
    std::string pageError;
    // a48: typing/generating evidence (see BrowserStatus).
    bool thinking = false;
    std::string thinkingDiag;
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
// Log-only label for the mic-gate state ("MIC OPEN (TALK)" /
// "MIC MUTED (PTT GATE)" / converging variants), "" when the
// gate has no desired state. This used to be published as the
// settings detail line, where it read as unexplained debug
// text under the Browser tab note; the wrist panel talk box
// and the Call tab mic row already show the mic state in the
// UI language, so the label now only reaches muse-voice.log
// (on transitions) for bug-report triage.
const char* micGateStateLabel(const MuteGate& gate,
                              bool mutedKnown, bool muted);
// True for the mic-gate debug labels above.
bool isMicGateDebugDetail(const std::string& detail);
// Detail line as shown in the settings UI: mic-gate debug
// labels and the normal-state "EMBEDDED (WEBVIEW2)" label
// are dropped, everything else (connection errors,
// login/recovery guidance, page timeout) passes through.
// Display localization happens in localizeLine.
std::string settingsDetailLine(const std::string& detail);

// a38 call gate (pure, unit-tested): the desired call state,
// enforced with retries like the mute gate. Before a38 a
// start/end press fired exactly one click attempt, and in the
// embedded adapter that attempt was silently dropped whenever
// a script was already in flight (state poll, mute enforcement)
// -- on device the end button then did nothing, and because
// the app-side toggle had already flipped, the next press
// meant "start" again. Now the press records the desired
// state and the worker converges the page to it: queued while
// the script slot is busy, retried when the click did not take
// (not-found during a UI transition, clicked but still in
// call), capped so a wrong inCall reading cannot click
// forever. Reaching the desired state clears the gate, so a
// call started/ended directly in the browser window is never
// fought.
struct CallGate {
    bool desiredKnown = false;
    bool desiredInCall = false;
    int attempts = 0;  // clicks dispatched for this request
    // a44: rapid start/end flips. A click dispatched for the
    // previous desire may still land after the user flips
    // (a43 log: start click dispatched, user pressed end
    // before the call UI appeared, the start click's own
    // result still read inCall=0 -- which matched the new
    // desire and cleared the gate -- then the call actually
    // opened and nothing ever ended it, while the UI already
    // showed "ended"). While transitionGuard is set, a page
    // reading that merely matches the new desire does NOT
    // clear the gate: it may be the stale pre-transition
    // state. The guard lifts when the opposite state is
    // observed (enforcement then clicks towards the desire),
    // when the opposite click reports not-found (nothing was
    // clicked), or after guardPollsLeft matching readings
    // (the click evidently never landed).
    bool transitionGuard = false;
    int guardPollsLeft = 0;
    // Last click actually dispatched (either desire), so a
    // flip after it landed-but-not-yet-visible still guards.
    bool lastDispatchedKnown = false;
    bool lastDispatchedInCall = false;
    // a47: once inCall=1 has been observed after a start
    // click was dispatched for this request, never click
    // start again for it -- a later poll flickering back to
    // inCall=0 (call UI transition) used to re-click the
    // start control. Cleared by the next want().
    bool startObservedInCall = false;
    int startObservedPollsLeft = 0;  // inCall=0 readings tolerated
    void want(bool inCall);
    void noteDispatched(bool inCall);
    // The dispatched click found no button: nothing will land.
    void noteNotFound(bool inCall);
    // Page state observed: clear once the page matches
    // (subject to the transition guard above).
    void onPageState(bool inCall);
    // True while enforcement is still converging the page to
    // the desire (UI keeps showing the desire); false once
    // the page state is the truth to display.
    bool transitionPending(bool pageInCall) const;
};
enum class CallAction { None, ClickStart, ClickEnd };
CallAction callGateAction(const CallGate& gate, bool inCall,
                          bool loginLikely);

// Builds the in-page JS for one action ("start" | "end" | "mute" |
// "unmute" | "state" | "state-rescan"). The script returns a JSON
// string describing the page state after the action.
// "state-rescan" is "state" with the avatar-scan cache dropped
// first (a49, see browserPageLooksUsable). Exposed for tests.
std::string buildBrowserActionJs(const std::string& action,
                                 const BrowserConfig& cfg);
// Parses the JSON string the probe script returns.
bool parseBrowserPageState(const std::string& json,
                           BrowserPageState& out);
// True when a page reading actually looks like the app (call
// controls / buttons present, no page error), as opposed to a
// loading or error page. a44 embedded auto-reload keyed on
// this; a49 both adapters also use the not-usable -> usable
// edge to drop the avatar-scan cache and rescan immediately:
// the avatar element often exists only on the first screen,
// and a miss cached during loading (imgs=0) otherwise blocks
// the scan for 5 s, by which time that screen is gone.
bool browserPageLooksUsable(const BrowserPageState& page);
// External-browser counterpart of the embedded a44 auto-reload:
// a timed-out / error page (probe pageError set, no call
// controls) is re-navigated a bounded number of times with
// backoff, never during a call or sign-in. Before this the
// CDP adapter only reconnected the debug socket, so a
// Chromium error page (ERR_TIMED_OUT etc.) sat there until
// the user reloaded by hand (standalone b14 report).
int browserPageAutoReloadMaxAttempts();
double browserPageAutoReloadDelaySeconds(int attemptsAlready);
bool browserPageAutoReloadAllowed(int attemptsAlready, bool inCall,
                                  bool loginLikely);
// CDP endpoint listening but timing out for a sustained
// period: restart the dedicated-profile browser instead of
// retrying the stuck endpoint forever. Bounded attempts.
bool browserCdpStuckRestartDue(int consecutiveStuckFailures,
                               int secondsSinceFirstStuck,
                               int restartAttempts);
// a24: builds the in-page JS that loads the avatar image URL
// and renders it (center-cropped, 128x128) to raw RGBA,
// returned as a JSON string for parseAvatarFetchResult. Doing
// the decode in the page means any format the browser can show
// (PNG/JPEG/WebP/SVG/...) works with no image decoder in the
// app. Tries fetch()+createImageBitmap first (same-origin /
// CORS-enabled), then an <img> load (CORS, then plain; a plain
// cross-origin load may taint the canvas, which is reported
// as an error instead of silently showing nothing).
std::string buildBrowserAvatarFetchJs(const std::string& url);
// b2: builds the in-page JS that captures ONE frame of the
// call screen's moving avatar (video / canvas / animated
// img element, portrait 144x192 raw RGBA, same JSON shape
// as the avatar fetch). Synchronous and cheap; the workers
// run it about 10x/s while a call is up (b4; the b2/b3
// 250 ms gate plus the embedded result-poll tick landed
// near 2 fps on device, which read as a still picture)
// and only for the chat-log overlay column. Failure (no
// such element, tainted canvas) returns {ok:false} and
// the shell falls back to the still avatar.
std::string buildBrowserLiveAvatarJs(const BrowserConfig& cfg);
// b4: live-frame capture interval (ms) and due check.
// ~10 fps: motion reads clearly, and one 144x192 canvas
// read per interval stays well under call/mute control,
// which always wins the script slot first.
int liveAvatarIntervalMs();
bool liveAvatarDue(int msSinceLastCapture);
// a24 avatar fetch policy (pure, unit-tested): whether a fetch
// may start now for the wanted URL, given what was already
// fetched/tried. Retries are capped and spaced so a broken or
// CORS-blocked avatar cannot spin the page; a changed URL
// (different Muse / new avatar) always re-arms.
bool avatarFetchDue(const std::string& wantedUrl,
                    const std::string& fetchedUrl,
                    const std::string& triedUrl, int attempts,
                    int secondsSinceLastTry);
// a48: seconds to wait before retry attempt N+1 for a
// still-missing avatar. Quick at first, then a long
// interval forever: the candidate often only appears (or
// becomes fetchable) once more of the page renders, so
// giving up after a few tries left the generic mark up.
int avatarRetryDelaySeconds(int attempts);
// b1: fetch stage label for logs/diag. "early" = first
// screen, name not known yet (may be a default avatar);
// "named" = after the name was detected on the chat page.
const char* avatarStageLabel(bool nameKnown);
// b3: periodic avatar verification. Even a named-stage
// fetch is re-checked (the page can swap the default
// picture for the real one without the candidate URL
// changing, which is how b2 stayed on the default):
// suspect fetches verify soon, accepted ones rarely.
// Pure for tests.
int avatarVerifyDelaySeconds(bool suspectDefault);
bool avatarVerifyDue(bool nameKnown, bool provisional,
                     bool haveAvatar, bool suspectDefault,
                     int secondsSinceFetch);
// Still avatar missing entirely (candidate scan found no
// usable URL/element): rescan at the suspect cadence so a
// late-rendering avatar element is picked up without a
// call. The shell keeps any cached / live-frame-recovered
// icon meanwhile; generic mark only when nothing is held.
bool avatarMissingRescanDue(bool nameKnown, bool haveAvatar,
                            int secondsSinceFetch);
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
        std::lock_guard<std::mutex> lock(mutex_);
        return settingsDetailLine(status_.detail);
    }
    bool relaunchBrowser() override;
    bool requestAvatarRefetch() override;
    std::string museName() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return status_.museName;
    }
    AvatarImagePtr museAvatar() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return status_.avatar;
    }
    AvatarImagePtr liveAvatar() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return status_.inCall ? status_.liveAvatar : nullptr;
    }
    void setCallVolume(int percent) override {
        volumePercent_ = percent < 0 ? 0
                         : percent > 100 ? 100 : percent;
    }
    void setUiLanguage(const std::string& code) override {
        uiLanguageJapanese_ = code == "ja";
    }
    bool museAvatarProvisional() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return status_.avatarProvisional;
    }
    bool museAvatarSuspectDefault() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return status_.avatarSuspectDefault;
    }
    bool museAvatarAcceptedSuspect() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return status_.avatarAcceptedSuspect;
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
        std::lock_guard<std::mutex> lock(mutex_);
        return status_.thinking;
    }
    std::string avatarDiag() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return status_.avatarDiag;
    }
    std::vector<ChatMessage> chatMessages() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return status_.chatMessages;
    }
    std::string chatDiag() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return status_.chatDiag;
    }
    std::string captionText() const override {
        std::lock_guard<std::mutex> lock(mutex_);
        return status_.inCall ? status_.caption : std::string();
    }
    bool pageCallState(bool& inCall,
                       bool& transitionPending) const override {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!status_.connected || !status_.pageFound ||
            status_.loginLikely)
            return false;
        inCall = status_.inCall;
        transitionPending = status_.callTransitionPending;
        return true;
    }
    // Chat switching (see IAdapter / chat_switch.hpp). The
    // control bridge queues commands for the worker and
    // publishes entries/current/status back.
    void setChatSwitching(bool enabled,
                          const std::string& selectedId) override {
        chatControl_.setSwitching(enabled, selectedId);
        cv_.notify_all();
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
        bool ok = chatControl_.requestSwitch(id);
        if (ok) cv_.notify_all();
        return ok;
    }
    void setChatSwitching(
        bool enabled, const std::string& selectedId,
        const std::map<std::string, std::string>& knownIds)
        override {
        chatControl_.setSwitching(enabled, selectedId, knownIds);
        cv_.notify_all();
    }
    bool requestChatSwitchEntry(const ChatEntry& entry) override {
        bool ok = chatControl_.requestSwitchEntry(entry);
        if (ok) cv_.notify_all();
        return ok;
    }
    std::map<std::string, std::string> chatKnownIds()
        const override {
        return chatControl_.knownIds();
    }
    bool requestCreateSideChat() override;
    void requestChatListRescan() override {
        chatControl_.requestRescan();
        cv_.notify_all();
    }
    std::string chatSwitchStatus() const override {
        return chatControl_.status();
    }
    bool consumeChatSwitchFallback(
        std::string& failedId) override {
        return chatControl_.consumeFallback(failedId);
    }
    BrowserStatus status() const;

private:
    void workerMain();
    void setStatus(const BrowserStatus& s);
    BrowserConfig cfg_;
    std::thread worker_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> relaunchRequested_{false};
    std::atomic<bool> avatarRefetchRequested_{false};  // b4
    std::atomic<int> volumePercent_{100};  // b2, see cfg_
    // Live UI language for the next browser launch
    // (--lang); see IAdapter::setUiLanguage. The worker
    // copies it into cfg_ right before launching.
    std::atomic<bool> uiLanguageJapanese_{false};
    mutable std::mutex mutex_;  // const getters lock it directly
    std::condition_variable cv_;
    std::queue<AdapterEvent> queue_;
    BrowserStatus status_;
    std::vector<UiEvent> feedback_;
    ChatSwitchControl chatControl_;
    // Bounded suspect-avatar acceptance; shell restores /
    // persists it, the worker evaluates fetches with it.
    mutable std::mutex avatarAcceptMutex_;
    AvatarAcceptanceTracker avatarAccept_;
};

}  // namespace muse_voice
