#include "muse_voice/browser_adapter.hpp"
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include "muse_voice/browser_launch.hpp"
#include "muse_voice/json.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace muse_voice {

std::string BrowserStatus::summary() const {
    if (!error.empty() && !connected) return "ERROR: " + error;
    if (!connected)
        return browserLaunched ? "BROWSER STARTING..."
                               : "NOT CONNECTED (RETRYING)";
    if (loginLikely) return "LOGIN WAIT IN BROWSER";
    if (inCall) return mutedKnown && muted ? "IN CALL (MUTED)" : "IN CALL";
    return "CONNECTED - READY";
}

// ------------------------------------------------------------------
// In-page probe / action script.
//
// The Muse web DOM is not a stable API, so lookup is: configured CSS
// selector first, then visible button whose aria-label/title/text
// contains one of the configured patterns. Unmute patterns are
// checked before mute patterns ("unmute" contains "mute"), and the
// mute button is only searched among non-unmute buttons.
//
// a9 login-wait rules (the a8 probe ran this full scan every second
// even on the sign-in form, and the user found the email form's
// "next" button never enabled after typing):
//  - A cheap login check (URL hint or an email/password input)
//    runs first. On a login page the probe returns immediately:
//    no button scan, no layout reads, no DOM writes, no focus
//    changes, so typing/hydration proceed exactly as in a plain
//    browser tab.
//  - Actions (start/end/mute/unmute) never click on a login page.
//  - The regular scan avoids innerText and getComputedStyle, both
//    of which force layout/style work on the page main thread;
//    textContent and getClientRects are enough for label matching.
// ------------------------------------------------------------------
static std::vector<std::string> splitPatterns(const std::string& csv) {
    std::vector<std::string> out;
    size_t pos = 0;
    while (pos <= csv.size()) {
        size_t comma = csv.find(',', pos);
        std::string tok = csv.substr(
            pos, comma == std::string::npos ? std::string::npos
                                            : comma - pos);
        size_t a = tok.find_first_not_of(" \t");
        size_t b = tok.find_last_not_of(" \t");
        if (a != std::string::npos) out.push_back(tok.substr(a, b - a + 1));
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    return out;
}

static std::string jsStringArray(const std::string& csv) {
    std::string out = "[";
    bool first = true;
    for (const std::string& p : splitPatterns(csv)) {
        if (!first) out += ",";
        first = false;
        out += jsonEscape(p);
    }
    return out + "]";
}

std::string buildBrowserActionJs(const std::string& action,
                                 const BrowserConfig& cfg) {
    std::string js = "(function(){";
    js += "var ACTION=" + jsonEscape(action) + ";";
    js += "var SEL={start:" + jsonEscape(cfg.startSelector) +
          ",end:" + jsonEscape(cfg.endSelector) +
          ",mute:" + jsonEscape(cfg.muteSelector) +
          ",unmute:" + jsonEscape(cfg.unmuteSelector) +
          ",caption:" + jsonEscape(cfg.captionSelector) +
          ",name:" + jsonEscape(cfg.nameSelector) +
          ",detectName:" + (cfg.detectName ? "true" : "false") +
          ",login:" + jsonEscape(cfg.loginSelector) + "};";
    js += "var PAT={start:" + jsStringArray(cfg.startPatterns) +
          ",end:" + jsStringArray(cfg.endPatterns) +
          ",mute:" + jsStringArray(cfg.mutePatterns) +
          ",unmute:" + jsStringArray(cfg.unmutePatterns) + "};";
    js += R"JS(
function label(el){
  // Combine every label source: icon buttons often carry the real
  // name only in aria-label while textContent is empty (or the
  // reverse). textContent, not innerText (forces layout).
  var parts=[];
  if(el.getAttribute){
    var a=el.getAttribute('aria-label'); if(a) parts.push(a);
  }
  if(el.title) parts.push(el.title);
  if(el.textContent) parts.push(el.textContent);
  return parts.join(' ').replace(/\s+/g,' ').trim().toLowerCase();
}
function visible(el){
  if(!el||el.disabled) return false;
  // getClientRects is empty for display:none; no getComputedStyle.
  return el.getClientRects&&el.getClientRects().length>0;
}
function loginForm(){
  // Cheap sign-in detection, safe to run while the user is typing:
  // one URL check and at most one querySelector, no layout reads.
  var url=location.href.toLowerCase();
  if(url.indexOf('login')>=0||url.indexOf('sign-in')>=0||
     url.indexOf('signin')>=0||url.indexOf('/auth')>=0) return true;
  var sel=SEL.login||
    'input[type="email"],input[type="password"],'+
    'input[autocomplete="email"],input[autocomplete="username"]';
  try{
    var el=document.querySelector(sel);
    // Must be actually shown: a hidden leftover input in a logged-in
    // page must not pin the adapter in login wait forever.
    return !!el&&el.getClientRects&&el.getClientRects().length>0;
  }catch(e){ return false; }
}
function loginState(detail){
  return JSON.stringify({
    ok:true,detail:detail,loginLikely:true,inCall:false,
    mutedKnown:false,muted:false,caption:'',
    title:document.title,url:location.href,
    muteLabel:'',unmuteLabel:'',endLabel:'',buttons:'',
    museName:'',museNameSource:''});
}
var _buttons=null;
function buttons(){
  // One scan per probe evaluation, shared by end/mute/unmute lookup.
  if(!_buttons)
    _buttons=Array.prototype.slice.call(
      document.querySelectorAll('button,[role="button"],a'))
      .filter(visible);
  return _buttons;
}
function matches(el,pats){
  var l=label(el);
  for(var i=0;i<pats.length;i++)
    if(pats[i]&&l.indexOf(pats[i].toLowerCase())>=0) return true;
  return false;
}
function find(kind){
  if(SEL[kind]){
    try{
      var el=document.querySelector(SEL[kind]);
      if(el&&visible(el)) return el;
    }catch(e){}
  }
  // Shortest matching label wins: the most specific button, not a
  // container whose text merely mentions the word. Cross-kind
  // exclusions stop "start" matching the end-call button (and
  // "mute" matching the unmute button, which contains "mute").
  var best=null,bestLen=1e9,bs=buttons();
  for(var i=0;i<bs.length;i++){
    if(kind==='mute'&&matches(bs[i],PAT.unmute)) continue;
    if(kind==='start'&&matches(bs[i],PAT.end)) continue;
    if(kind==='end'&&matches(bs[i],PAT.start)) continue;
    if(!matches(bs[i],PAT[kind])) continue;
    var len=label(bs[i]).length;
    if(len<bestLen){ best=bs[i]; bestLen=len; }
  }
  if(!best&&kind==='unmute'){
    // Single toggle button whose label never changes ("Mute
    // microphone" + aria-pressed=true while muted): it is the
    // unmute control even though no unmute pattern matches.
    for(var j=0;j<bs.length;j++){
      if(!matches(bs[j],PAT.mute)||matches(bs[j],PAT.unmute))
        continue;
      var ap=bs[j].getAttribute&&bs[j].getAttribute('aria-pressed');
      var ac=bs[j].getAttribute&&bs[j].getAttribute('aria-checked');
      if(ap==='true'||ac==='true') return bs[j];
    }
  }
  return best;
}
function pressed(el){
  // Toggle-button state, when the page exposes it. Returns
  // true/false, or null when there is no readable state.
  if(!el||!el.getAttribute) return null;
  var v=el.getAttribute('aria-pressed');
  if(v==='true') return true;
  if(v==='false') return false;
  v=el.getAttribute('aria-checked');
  if(v==='true') return true;
  if(v==='false') return false;
  v=(el.getAttribute('data-state')||'').toLowerCase();
  if(v==='on'||v==='active'||v==='pressed') return true;
  if(v==='off'||v==='inactive') return false;
  return null;
}
function captionText(){
  if(SEL.caption){
    try{
      var el=document.querySelector(SEL.caption);
      if(el) return (el.textContent||'').trim().slice(-160);
    }catch(e){}
  }
  var live=document.querySelectorAll('[aria-live="polite"],[aria-live="assertive"]');
  var best='';
  for(var i=0;i<live.length;i++){
    var t=(live[i].textContent||'').trim();
    if(t.length>best.length) best=t;
  }
  return best.slice(-160);
}
function buttonLabels(){
  // a13 diagnostics: what the probe can actually see, so a mute
  // button that is not being found can be identified from the log
  // instead of guessed at. Labels only, capped.
  var out=[],bs=buttons();
  for(var i=0;i<bs.length&&out.length<24;i++){
    var l=label(bs[i]).slice(0,40);
    if(l) out.push(l);
  }
  return out.join(' | ');
}
function cleanName(s){
  s=(s||'').replace(/\s+/g,' ').trim();
  if(!s||s.length>40) return '';
  var low=s.toLowerCase();
  if(low.indexOf('://')>=0||low.indexOf('@')>=0) return '';
  var generic=['muse','meta ai','meta','assistant','ai','sign in',
    'log in','login','settings','new chat','home','menu','search',
    'voice','call','mute','unmute','start','end','back','close'];
  if(generic.indexOf(low)>=0) return '';
  return s;
}
function museName(){
  // a17: who is on the other end? The Muse web DOM is not an
  // API, so this is deliberately conservative, in order:
  //  1. configured selector (browser_name_selector) - exact.
  //  2. a "talk to <name>" / "chat with <name>" control label.
  //  3. page title "<name> | Muse" style patterns.
  // Anything else reports no name and the UI falls back to
  // "Muse" (or display_name from the config file). No storage, cookies
  // or account data are read; only visible labels/title.
  if(!SEL.detectName) return ['',''];
  if(SEL.name){
    try{
      var el=document.querySelector(SEL.name);
      var t=el?cleanName(el.getAttribute&&
        (el.getAttribute('aria-label')||'')||el.textContent):'';
      if(t) return [t,'selector'];
    }catch(e){}
  }
  var bs=buttons();
  for(var i=0;i<bs.length;i++){
    var l=label(bs[i]);
    var m=l.match(/^(?:talk to|talk with|chat with|call)\s+(.+)$/);
    if(m){
      // label() lowercases; recover original casing from the
      // element's own label sources when possible.
      var raw=((bs[i].getAttribute&&
        bs[i].getAttribute('aria-label'))||bs[i].title||
        bs[i].textContent||'').replace(/\s+/g,' ').trim();
      var rm=raw.match(/^(?:talk to|talk with|chat with|call)\s+(.+)$/i);
      var name=cleanName(rm?rm[1]:m[1]);
      // Strip trailing action words ("MyMuse now", "MyMuse - voice").
      name=name.replace(/\s+(now|voice|chat|call)$/i,'');
      name=cleanName(name);
      if(name&&name.split(' ').length<=3) return [name,'talk-to'];
    }
  }
  var title=(document.title||'').replace(/\s+/g,' ').trim();
  var seps=[' | ',' - ',' \u2013 ',' \u2014 ',': '];
  for(var j=0;j<seps.length;j++){
    var pos=title.lastIndexOf(seps[j]);
    if(pos<0) continue;
    var tail=title.slice(pos+seps[j].length).toLowerCase();
    if(tail!=='muse'&&tail!=='meta ai') continue;
    var head=title.slice(0,pos);
    var hm=head.match(/^(?:chat with|talk to|talk with|call)\s+(.+)$/i);
    var cand=cleanName(hm?hm[1]:head);
    // A bare multi-word head is usually a chat title, not a name.
    if(cand&&(hm||cand.indexOf(' ')<0)&&cand.length<=24)
      return [cand,'title'];
    return ['',''];
  }
  var tm=title.match(/^(?:chat with|talk to|talk with)\s+(.+)$/i);
  if(tm){
    var tn=cleanName(tm[1]);
    if(tn&&tn.length<=24) return [tn,'title'];
  }
  return ['',''];
}
function state(detail){
  var end=find('end'),mute=find('mute'),unmute=find('unmute');
  var inCall=!!(end||mute||unmute);
  var mutedKnown=!!(mute||unmute),muted=!!unmute;
  // A single toggle button keeps the "mute" label and flips
  // aria-pressed instead of becoming an "unmute" button.
  var p=pressed(mute);
  if(p!==null){ mutedKnown=true; muted=p; }
  var mn=museName();
  return JSON.stringify({
    ok:true,detail:detail||'',loginLikely:false,
    inCall:inCall,mutedKnown:mutedKnown,muted:muted,
    caption:inCall?captionText():'',title:document.title,
    url:location.href,
    muteLabel:mute?label(mute).slice(0,60):'',
    unmuteLabel:unmute?label(unmute).slice(0,60):'',
    endLabel:end?label(end).slice(0,60):'',
    buttons:inCall?buttonLabels():'',
    museName:mn[0],museNameSource:mn[1]});
}
// Login wait: report and get out of the way. Never scan, never
// click, never touch focus while the user signs in.
if(loginForm()){
  return loginState(ACTION==='state'?'login-wait'
                                     :'login-wait:ignored-'+ACTION);
}
if(ACTION==='state') return state('state');
var target=find(ACTION);
if(!target) return state('not-found:'+ACTION);
var clickedLabel=label(target).slice(0,60);
target.click();
// The page updates asynchronously (React): reading state in the
// same tick reports the pre-click mute state, which made the
// worker believe a mute click had not happened (and vice versa).
// Wait briefly, then report the settled state. evaluate() is
// called with awaitPromise, so returning a promise is fine.
return new Promise(function(resolve){
  setTimeout(function(){
    resolve(state('clicked:'+ACTION+':'+clickedLabel));
  },ACTION==='start'?900:400);
});
})()
)JS";
    return js;
}

bool parseBrowserPageState(const std::string& json,
                           BrowserPageState& out) {
    Json root;
    if (!parseJson(json, root) || !root.isObject()) return false;
    out = BrowserPageState{};
    out.ok = root["ok"].asBool(false);
    out.loginLikely = root["loginLikely"].asBool(false);
    out.inCall = root["inCall"].asBool(false);
    out.mutedKnown = root["mutedKnown"].asBool(false);
    out.muted = root["muted"].asBool(false);
    out.caption = root["caption"].asString();
    out.title = root["title"].asString();
    out.url = root["url"].asString();
    out.detail = root["detail"].asString();
    out.muteLabel = root["muteLabel"].asString();
    out.unmuteLabel = root["unmuteLabel"].asString();
    out.endLabel = root["endLabel"].asString();
    out.buttons = root["buttons"].asString();
    out.museName = root["museName"].asString();
    out.museNameSource = root["museNameSource"].asString();
    return true;
}

int browserPollIntervalSeconds(const BrowserConfig& cfg,
                               bool loginLikely) {
    if (loginLikely)
        return std::clamp(cfg.loginPollSeconds, 5, 60);
    return std::clamp(cfg.pollSeconds, 1, 30);
}

void MuteGate::onEvent(AdapterEvent ev, bool pttMuteMode,
                       bool startMuted) {
    switch (ev) {
        case AdapterEvent::ConversationStarted:
            // a13: a fresh call starts muted in PTT mode. a12 left
            // the mic open here, so merely entering the call put
            // the user in permanent dialogue until a talk
            // press/release cycle happened to mute it.
            if (pttMuteMode && startMuted) {
                desiredKnown = true;
                desiredMuted = true;
            }
            break;
        case AdapterEvent::TalkStarted:
            if (pttMuteMode) {
                desiredKnown = true;
                desiredMuted = false;
            }
            break;
        case AdapterEvent::TalkStopped:
            if (pttMuteMode) {
                desiredKnown = true;
                desiredMuted = true;
            }
            break;
        case AdapterEvent::MuteOn:
            desiredKnown = true;
            desiredMuted = true;
            break;
        case AdapterEvent::MuteOff:
            desiredKnown = true;
            desiredMuted = false;
            break;
        case AdapterEvent::ConversationStopped:
            desiredKnown = false;
            break;
    }
}

void MuteGate::onCallAppeared(bool pttMuteMode, bool startMuted) {
    if (!desiredKnown && pttMuteMode && startMuted) {
        desiredKnown = true;
        desiredMuted = true;
    }
}

void MuteGate::onCallEnded() { desiredKnown = false; }

MuteAction muteGateAction(const MuteGate& gate, bool inCall,
                          bool mutedKnown, bool muted, int attempts) {
    if (!gate.desiredKnown || !inCall) return MuteAction::None;
    if (mutedKnown && muted == gate.desiredMuted)
        return MuteAction::None;  // already in the desired state
    // Retry cap: if the muted-state reading is wrong, repeated
    // clicks would toggle the mic back and forth forever. Three
    // verified attempts (state readable but still wrong) or one
    // unverifiable attempt (clicked, state unreadable) is enough;
    // the button-label log then shows what to fix in the config file.
    int cap = mutedKnown ? 3 : 1;
    if (attempts >= cap) return MuteAction::None;
    return gate.desiredMuted ? MuteAction::ClickMute
                             : MuteAction::ClickUnmute;
}

int browserReconnectDelaySeconds(int consecutiveFailures) {
    // 2, 4, 8, 15, then capped at 30s: fast while a just-launched
    // browser is still opening its port, gentle once it is clear
    // something is actually wrong.
    static const int kDelays[] = {2, 4, 8, 15, 30};
    int idx = std::clamp(consecutiveFailures, 0, 4);
    return kDelays[idx];
}

bool browserShouldRelaunch(const BrowserConfig& cfg, bool manual,
                           int launchAttempts,
                           int secondsSinceLastLaunch) {
    if (manual) return true;  // explicit user action, always allowed
    if (!cfg.autoLaunch) return false;
    if (launchAttempts >= std::clamp(cfg.maxLaunchAttempts, 0, 20))
        return false;
    // First launch may fire immediately; later ones wait out the
    // cooldown so a slow-starting browser is not relaunched into
    // its own profile lock.
    if (launchAttempts > 0 &&
        secondsSinceLastLaunch <
            std::clamp(cfg.relaunchCooldownSeconds, 5, 300))
        return false;
    return true;
}

int parseDevToolsActivePort(const std::string& fileContents) {
    // Format: "<port>\n/devtools/browser/<guid>\n"
    if (fileContents.empty()) return 0;
    char* end = nullptr;
    long port = std::strtol(fileContents.c_str(), &end, 10);
    if (end == fileContents.c_str() || port <= 0 || port > 65535)
        return 0;
    return (int)port;
}

std::string parseDevToolsActivePortPath(
    const std::string& fileContents) {
    size_t nl = fileContents.find('\n');
    if (nl == std::string::npos) return "";
    std::string path = fileContents.substr(nl + 1);
    size_t a = path.find_first_not_of(" \t\r\n");
    size_t b = path.find_last_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    path = path.substr(a, b - a + 1);
    // Only ever a loopback devtools path; refuse anything else so
    // a stale/foreign file cannot point us at an arbitrary URL.
    if (path.rfind("/devtools/", 0) != 0) return "";
    if (path.find_first_of(" \t\r\n\"'") != std::string::npos)
        return "";
    return path;
}

namespace {
std::string lowerCopy(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return std::tolower(c); });
    return s;
}
// Header value (lowercased name match), "" when absent.
std::string httpHeaderValue(const std::string& headersLower,
                            const std::string& name) {
    size_t pos = headersLower.find("\r\n" + name + ":");
    if (pos == std::string::npos) return "";
    pos += name.size() + 3;
    size_t eol = headersLower.find("\r\n", pos);
    std::string v = headersLower.substr(
        pos, eol == std::string::npos ? std::string::npos : eol - pos);
    size_t a = v.find_first_not_of(" \t");
    size_t b = v.find_last_not_of(" \t\r");
    return a == std::string::npos ? "" : v.substr(a, b - a + 1);
}
}  // namespace

bool parseCdpHttpResponse(const std::string& resp, int& statusCode,
                          std::string& body) {
    statusCode = 0;
    body.clear();
    size_t split = resp.find("\r\n\r\n");
    if (split == std::string::npos) return false;
    // Status line: "HTTP/1.1 200 OK"
    size_t sp = resp.find(' ');
    if (sp == std::string::npos || sp + 4 > resp.size()) return false;
    statusCode = std::atoi(resp.substr(sp + 1, 3).c_str());
    if (statusCode <= 0) return false;
    std::string headers = lowerCopy(resp.substr(0, split));
    std::string raw = resp.substr(split + 4);
    if (headers.find("transfer-encoding:") != std::string::npos &&
        headers.find("chunked") != std::string::npos) {
        std::string decoded;
        size_t pos = 0;
        while (pos < raw.size()) {
            size_t eol = raw.find("\r\n", pos);
            if (eol == std::string::npos) return false;  // incomplete
            long chunk =
                std::strtol(raw.substr(pos, eol - pos).c_str(),
                            nullptr, 16);
            if (chunk < 0) return false;
            if (chunk == 0) {
                body = decoded;
                return true;  // terminator seen: complete
            }
            if (eol + 2 + (size_t)chunk + 2 > raw.size())
                return false;  // incomplete
            decoded.append(raw, eol + 2, (size_t)chunk);
            pos = eol + 2 + (size_t)chunk + 2;
        }
        return false;  // no terminator yet
    }
    std::string len = httpHeaderValue(headers, "content-length");
    if (!len.empty()) {
        long want = std::strtol(len.c_str(), nullptr, 10);
        if (want < 0 || raw.size() < (size_t)want)
            return false;  // incomplete
        body = raw.substr(0, (size_t)want);
        return true;
    }
    // No length and not chunked: body is delimited by close, so
    // completeness cannot be proven from the bytes alone. The
    // caller treats a clean close as complete via this path only
    // when it knows the socket closed.
    body = raw;
    return false;
}

bool cdpHttpResponseComplete(const std::string& resp) {
    int status = 0;
    std::string body;
    return parseCdpHttpResponse(resp, status, body);
}

bool isBlankPageUrl(const std::string& url) {
    std::string u = lowerCopy(url);
    return u.empty() || u == "about:blank" ||
           u.rfind("about:newtab", 0) == 0 ||
           u.rfind("edge://newtab", 0) == 0 ||
           u.rfind("chrome://newtab", 0) == 0 ||
           u.rfind("chrome://new-tab-page", 0) == 0 ||
           u.rfind("edge://new-tab-page", 0) == 0;
}

bool isMusePageUrl(const std::string& url,
                   const std::string& museUrl) {
    std::string host = lowerCopy(museUrl);
    size_t scheme = host.find("://");
    if (scheme != std::string::npos) host = host.substr(scheme + 3);
    size_t slash = host.find('/');
    if (slash != std::string::npos) host = host.substr(0, slash);
    return !host.empty() &&
           lowerCopy(url).find(host) != std::string::npos;
}

namespace {

// ---------------------------------------------------------------
// Minimal loopback TCP + HTTP + WebSocket client (CDP transport).
// Only ever connects to 127.0.0.1:<debugPort>.
// ---------------------------------------------------------------
#ifdef _WIN32
using Socket = SOCKET;
const Socket kBadSocket = INVALID_SOCKET;
void closeSocket(Socket s) { if (s != kBadSocket) closesocket(s); }
#else
using Socket = int;
const Socket kBadSocket = -1;
void closeSocket(Socket s) { if (s >= 0) ::close(s); }
#endif

bool ensureSockets() {
#ifdef _WIN32
    static bool ok = [] {
        WSADATA wsa;
        return WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
    }();
    return ok;
#else
    return true;
#endif
}

Socket connectLoopback(int port, int timeoutMs) {
    if (!ensureSockets()) return kBadSocket;
    // Try IPv4 127.0.0.1 first (what we launch with), then IPv6
    // ::1: a browser started by hand with a bare
    // --remote-debugging-port may bind only one family depending
    // on how "localhost" resolved, and that must not look like
    // "browser not reachable".
    for (int family = 0; family < 2; ++family) {
        Socket s = ::socket(family == 0 ? AF_INET : AF_INET6,
                            SOCK_STREAM, IPPROTO_TCP);
        if (s == kBadSocket) continue;
#ifdef _WIN32
        DWORD tv = (DWORD)timeoutMs;
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv,
                   sizeof(tv));
        setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&tv,
                   sizeof(tv));
#else
        timeval tv{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#endif
        bool ok = false;
        if (family == 0) {
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_port = htons((uint16_t)port);
            addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            ok = ::connect(s, (sockaddr*)&addr, sizeof(addr)) == 0;
        } else {
            sockaddr_in6 addr{};
            addr.sin6_family = AF_INET6;
            addr.sin6_port = htons((uint16_t)port);
            addr.sin6_addr = in6addr_loopback;
            ok = ::connect(s, (sockaddr*)&addr, sizeof(addr)) == 0;
        }
        if (ok) return s;
        closeSocket(s);
    }
    return kBadSocket;
}

bool sendAll(Socket s, const std::string& data) {
    size_t sent = 0;
    while (sent < data.size()) {
        int n = ::send(s, data.data() + sent,
                       (int)(data.size() - sent), 0);
        if (n <= 0) return false;
        sent += (size_t)n;
    }
    return true;
}

bool recvExact(Socket s, char* buf, size_t len) {
    size_t got = 0;
    while (got < len) {
        int n = ::recv(s, buf + got, (int)(len - got), 0);
        if (n <= 0) return false;
        got += (size_t)n;
    }
    return true;
}

// One HTTP request to the CDP discovery endpoints; returns body.
// failReason distinguishes "nothing listening" (browser closed /
// started without a debug port) from "something answered but it
// was not CDP" (wrong port, proxy, ...): a11 diagnostics.
int lastSocketError() {
#ifdef _WIN32
    return WSAGetLastError();
#else
    return errno;
#endif
}
bool socketErrorIsTimeout(int e) {
#ifdef _WIN32
    return e == WSAETIMEDOUT || e == WSAEWOULDBLOCK;
#else
    return e == EAGAIN || e == EWOULDBLOCK || e == ETIMEDOUT;
#endif
}

// One HTTP request to the CDP discovery endpoints; returns body.
// failReason distinguishes the failure stage for diagnostics:
//   PORT CLOSED        nothing listening (browser closed, or
//                      running without a debug port)
//   CDP HTTP TIMEOUT   TCP accepted but no complete reply in
//                      time (a12: previously lumped into NO REPLY,
//                      and a complete keep-alive response was
//                      discarded when the close never came)
//   CDP HTTP RESET     connection reset mid-reply
//   CDP HTTP EMPTY     server closed without sending anything
//   CDP HTTP <code>    non-200 status (e.g. 404 from the
//                      chrome://inspect remote-debugging server,
//                      which does not serve /json/*)
//   CDP HTTP BAD REPLY unparsable response
bool httpRequest(int port, const std::string& method,
                 const std::string& path, std::string& body,
                 std::string* failReason = nullptr) {
    Socket s = connectLoopback(port, 3000);
    if (s == kBadSocket) {
        if (failReason) *failReason = "PORT CLOSED";
        return false;
    }
    // Host must be an IP or localhost or Chromium's DevTools HTTP
    // handler rejects the request (DNS-rebinding guard).
    std::string req = method + " " + path + " HTTP/1.1\r\n" +
                      "Host: 127.0.0.1:" + std::to_string(port) + "\r\n" +
                      "Accept: application/json\r\n" +
                      "Connection: close\r\nContent-Length: 0\r\n\r\n";
    if (!sendAll(s, req)) {
        int e = lastSocketError();
        std::printf("[muse-voice][adapter:browser] http %s 127.0.0.1:%d%s "
                    "send failed err=%d\n",
                    method.c_str(), port, path.c_str(), e);
        std::fflush(stdout);
        closeSocket(s);
        if (failReason) *failReason = "CDP HTTP RESET";
        return false;
    }
    std::string resp;
    bool closedCleanly = false;
    int recvError = 0;
    char buf[8192];
    while (true) {
        // Stop as soon as framing says the response is complete;
        // do not wait for a close that may never come.
        if (cdpHttpResponseComplete(resp)) break;
        int n = ::recv(s, buf, sizeof(buf), 0);
        if (n < 0) { recvError = lastSocketError(); break; }
        if (n == 0) { closedCleanly = true; break; }
        resp.append(buf, (size_t)n);
        if (resp.size() > (1u << 20)) break;
    }
    closeSocket(s);
    int status = 0;
    std::string parsedBody;
    bool complete = parseCdpHttpResponse(resp, status, parsedBody);
    if (!complete && closedCleanly && status > 0) {
        // Close-delimited body (no length, not chunked): a clean
        // close is the terminator parseCdpHttpResponse cannot see.
        complete = true;
    }
    if (!complete) {
        const char* reason = "CDP HTTP BAD REPLY";
        if (resp.empty() && closedCleanly)
            reason = "CDP HTTP EMPTY";
        else if (recvError && socketErrorIsTimeout(recvError))
            reason = "CDP HTTP TIMEOUT";
        else if (recvError)
            reason = "CDP HTTP RESET";
        std::printf("[muse-voice][adapter:browser] http %s 127.0.0.1:%d%s "
                    "failed: %s (recv err=%d, %zu bytes received, "
                    "closed=%d)\n",
                    method.c_str(), port, path.c_str(), reason,
                    recvError, resp.size(), closedCleanly ? 1 : 0);
        std::fflush(stdout);
        if (failReason) *failReason = reason;
        return false;
    }
    if (status != 200 && status != 201) {
        std::printf("[muse-voice][adapter:browser] http %s 127.0.0.1:%d%s "
                    "-> HTTP %d\n",
                    method.c_str(), port, path.c_str(), status);
        std::fflush(stdout);
        if (failReason)
            *failReason = "CDP HTTP " + std::to_string(status);
        return false;
    }
    body = parsedBody;
    return true;
}

std::string urlEncode(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' ||
            c == '~')
            out += (char)c;
        else {
            char buf[4];
            std::snprintf(buf, sizeof(buf), "%%%02X", c);
            out += buf;
        }
    }
    return out;
}

// SHA-1 + base64 for the WebSocket handshake (RFC 6455).
std::string sha1(const std::string& input) {
    uint32_t h[5] = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476,
                     0xC3D2E1F0};
    std::string msg = input;
    uint64_t bits = (uint64_t)msg.size() * 8;
    msg += (char)0x80;
    while (msg.size() % 64 != 56) msg += '\0';
    for (int i = 7; i >= 0; --i) msg += (char)(bits >> (i * 8));
    auto rol = [](uint32_t v, int n) { return (v << n) | (v >> (32 - n)); };
    for (size_t off = 0; off < msg.size(); off += 64) {
        uint32_t w[80];
        for (int i = 0; i < 16; ++i)
            w[i] = ((uint32_t)(uint8_t)msg[off + i * 4] << 24) |
                   ((uint32_t)(uint8_t)msg[off + i * 4 + 1] << 16) |
                   ((uint32_t)(uint8_t)msg[off + i * 4 + 2] << 8) |
                   (uint32_t)(uint8_t)msg[off + i * 4 + 3];
        for (int i = 16; i < 80; ++i)
            w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            uint32_t f, k;
            if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDC; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6; }
            uint32_t tmp = rol(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rol(b, 30); b = a; a = tmp;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    std::string out;
    for (uint32_t v : h)
        for (int i = 3; i >= 0; --i) out += (char)(v >> (i * 8));
    return out;
}

std::string base64(const std::string& in) {
    static const char* tbl =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < in.size(); i += 3) {
        int n = (int)std::min<size_t>(3, in.size() - i);
        uint32_t v = 0;
        for (int j = 0; j < n; ++j)
            v = (v << 8) | (uint8_t)in[i + j];
        v <<= (3 - n) * 8;
        out += tbl[(v >> 18) & 63];
        out += tbl[(v >> 12) & 63];
        out += n > 1 ? tbl[(v >> 6) & 63] : '=';
        out += n > 2 ? tbl[v & 63] : '=';
    }
    return out;
}

class WebSocket {
public:
    ~WebSocket() { close(); }
    bool connect(int port, const std::string& path) {
        close();
        sock_ = connectLoopback(port, 5000);
        if (sock_ == kBadSocket) return false;
        std::string key = base64("steamvr-voice-interface-for-muse");
        std::string req =
            "GET " + path + " HTTP/1.1\r\nHost: 127.0.0.1:" +
            std::to_string(port) +
            "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
            "Sec-WebSocket-Key: " + key +
            "\r\nSec-WebSocket-Version: 13\r\n\r\n";
        if (!sendAll(sock_, req)) { close(); return false; }
        std::string resp;
        char buf[4096];
        while (resp.find("\r\n\r\n") == std::string::npos) {
            int n = ::recv(sock_, buf, sizeof(buf), 0);
            if (n <= 0) { close(); return false; }
            resp.append(buf, (size_t)n);
            if (resp.size() > 65536) { close(); return false; }
        }
        if (resp.find(" 101") == std::string::npos) {
            close();
            return false;
        }
        std::string accept =
            base64(sha1(key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"));
        if (resp.find(accept) == std::string::npos) {
            close();
            return false;
        }
        // Bytes after the header belong to the first frame.
        leftover_ = resp.substr(resp.find("\r\n\r\n") + 4);
        return true;
    }
    bool sendText(const std::string& text) {
        if (sock_ == kBadSocket) return false;
        std::string frame;
        frame += (char)0x81;  // FIN + text
        uint8_t mask[4] = {0x4B, 0x6C, 0x65, 0x69};  // fixed mask ok
        size_t len = text.size();
        if (len < 126) {
            frame += (char)(0x80 | len);
        } else if (len <= 0xFFFF) {
            frame += (char)(0x80 | 126);
            frame += (char)(len >> 8);
            frame += (char)len;
        } else {
            frame += (char)(0x80 | 127);
            for (int i = 7; i >= 0; --i) frame += (char)(len >> (i * 8));
        }
        frame.append((const char*)mask, 4);
        for (size_t i = 0; i < len; ++i)
            frame += (char)(text[i] ^ mask[i % 4]);
        return sendAll(sock_, frame);
    }
    // Receives one complete text message; handles ping/close/fragment.
    bool recvText(std::string& out) {
        std::string assembled;
        while (true) {
            uint8_t head[2];
            if (!readBytes((char*)head, 2)) return false;
            bool fin = (head[0] & 0x80) != 0;
            int opcode = head[0] & 0x0F;
            bool masked = (head[1] & 0x80) != 0;
            uint64_t len = head[1] & 0x7F;
            if (len == 126) {
                uint8_t ext[2];
                if (!readBytes((char*)ext, 2)) return false;
                len = ((uint64_t)ext[0] << 8) | ext[1];
            } else if (len == 127) {
                uint8_t ext[8];
                if (!readBytes((char*)ext, 8)) return false;
                len = 0;
                for (uint8_t b : ext) len = (len << 8) | b;
            }
            if (len > (16u << 20)) return false;
            uint8_t mask[4] = {0, 0, 0, 0};
            if (masked && !readBytes((char*)mask, 4)) return false;
            std::string payload((size_t)len, '\0');
            if (len && !readBytes(payload.data(), (size_t)len))
                return false;
            if (masked)
                for (size_t i = 0; i < payload.size(); ++i)
                    payload[i] ^= mask[i % 4];
            if (opcode == 0x9) {  // ping -> pong
                std::string pong;
                pong += (char)0x8A;
                pong += (char)(0x80 | payload.size());
                uint8_t m[4] = {1, 2, 3, 4};
                pong.append((const char*)m, 4);
                for (size_t i = 0; i < payload.size(); ++i)
                    pong += (char)(payload[i] ^ m[i % 4]);
                if (!sendAll(sock_, pong)) return false;
                continue;
            }
            if (opcode == 0x8) return false;  // close
            assembled += payload;
            if (fin) {
                out = assembled;
                return true;
            }
        }
    }
    void close() {
        if (sock_ != kBadSocket) closeSocket(sock_);
        sock_ = kBadSocket;
        leftover_.clear();
    }
    bool isOpen() const { return sock_ != kBadSocket; }

private:
    bool readBytes(char* buf, size_t len) {
        size_t got = 0;
        if (!leftover_.empty()) {
            size_t take = std::min(len, leftover_.size());
            std::memcpy(buf, leftover_.data(), take);
            leftover_.erase(0, take);
            got = take;
        }
        return got == len || recvExact(sock_, buf + got, len - got);
    }
    Socket sock_ = kBadSocket;
    std::string leftover_;
};

// ---------------------------------------------------------------
// CDP session: find (or open) the Muse page target, evaluate JS.
// ---------------------------------------------------------------
struct CdpClient {
    WebSocket ws;
    int nextId = 1;
    // Set when attached via the browser-level WebSocket
    // (Target.attachToTarget flatten mode); page commands then
    // carry this sessionId. Empty for direct page WebSockets.
    std::string sessionId;
    // a12 tab-proliferation guard: /json/new (and Target.createTarget)
    // at most once per minute per port. If creating a tab worked
    // but the WebSocket then failed, the next /json/list finds
    // that same Muse tab; creating another one per retry is how
    // muse.ai tabs piled up on device.
    std::chrono::steady_clock::time_point lastNewTabAt{};
    int lastNewTabPort = 0;

    bool mayCreateTab(int port) {
        auto now = std::chrono::steady_clock::now();
        if (port == lastNewTabPort &&
            now - lastNewTabAt < std::chrono::seconds(60))
            return false;
        lastNewTabAt = now;
        lastNewTabPort = port;
        return true;
    }

    // Generic CDP call; resultJson receives the "result" object
    // re-serialized via the Json tree (callers read fields from
    // the parsed root instead when they need structure).
    bool call(const std::string& method, const std::string& paramsJson,
              Json& root, std::string& error) {
        int id = nextId++;
        std::string msg = "{\"id\":" + std::to_string(id);
        if (!sessionId.empty())
            msg += ",\"sessionId\":" + jsonEscape(sessionId);
        msg += ",\"method\":" + jsonEscape(method) +
               ",\"params\":" + paramsJson + "}";
        if (!ws.sendText(msg)) {
            error = "CDP SEND FAILED";
            return false;
        }
        for (int i = 0; i < 128; ++i) {
            std::string resp;
            if (!ws.recvText(resp)) {
                error = "CDP RECV FAILED";
                return false;
            }
            if (!parseJson(resp, root)) continue;
            if ((int)root["id"].asNumber(-1) != id) continue;  // event
            if (root["error"].isObject()) {
                error = "CDP ERROR: " +
                        root["error"]["message"].asString();
                return false;
            }
            return true;
        }
        error = "CDP TIMEOUT";
        return false;
    }

    bool navigateTo(const std::string& url) {
        Json root;
        std::string error;
        bool ok = call("Page.navigate",
                       "{\"url\":" + jsonEscape(url) + "}", root,
                       error);
        std::printf("[muse-voice][adapter:browser] Page.navigate %s: %s\n",
                    url.c_str(), ok ? "ok" : error.c_str());
        std::fflush(stdout);
        return ok;
    }

    bool attach(int port, const std::string& url, std::string& error) {
        sessionId.clear();
        std::string body, failReason;
        if (!httpRequest(port, "GET", "/json/list", body, &failReason)) {
            // "PORT CLOSED" = browser not running, or running
            // without a debug port (profile held by a process
            // started by hand / after an update restart).
            error = failReason.empty() ? "BROWSER NOT REACHABLE"
                                       : failReason;
            return false;
        }
        Json targets;
        if (!parseJson(body, targets) || !targets.isArray()) {
            error = "BAD TARGET LIST";
            return false;
        }
        bool blank = false;
        std::string wsUrl = pickTarget(targets, url, &blank);
        if (wsUrl.empty() && mayCreateTab(port)) {
            // Exactly one new tab, rate-limited by mayCreateTab.
            std::string created;
            if (httpRequest(port, "PUT",
                            "/json/new?" + urlEncode(url), created)) {
                Json t;
                if (parseJson(created, t))
                    wsUrl = t["webSocketDebuggerUrl"].asString();
            }
            std::printf("[muse-voice][adapter:browser] /json/new on "
                        "port %d: %s\n",
                        port, wsUrl.empty() ? "failed" : "tab created");
            std::fflush(stdout);
        }
        if (wsUrl.empty()) {
            // Port answers but no usable page tab (tab/window
            // closed while the browser process stayed alive, or
            // the new-tab guard is holding retries back).
            error = "NO PAGE TAB";
            return false;
        }
        std::string path = wsPath(wsUrl);
        if (path.empty() || !ws.connect(port, path)) {
            error = "CDP WS FAILED";
            return false;
        }
        if (blank) navigateTo(url);  // reuse blank/NTP tab, no new tab
        return true;
    }

    // a12 alternative transport: connect the browser-level
    // WebSocket from DevToolsActivePort directly, bypassing the
    // HTTP discovery endpoints. Needed when /json/* does not
    // answer (CDP HTTP TIMEOUT on device) and for the
    // chrome://inspect remote-debugging server (Chrome/Edge 144+),
    // which 404s /json/* and may show an Allow prompt in the
    // browser before the handshake completes.
    bool attachViaBrowserWs(int port, const std::string& wsPathArg,
                            const std::string& url,
                            std::string& error) {
        sessionId.clear();
        if (!ws.connect(port, wsPathArg)) {
            error = "CDP WS FAILED";
            std::printf("[muse-voice][adapter:browser] browser-level WS "
                        "connect to 127.0.0.1:%d%s failed (if the "
                        "browser shows an Allow prompt for remote "
                        "debugging, approve it)\n",
                        port, wsPathArg.c_str());
            std::fflush(stdout);
            return false;
        }
        Json root;
        if (!call("Target.getTargets", "{}", root, error)) {
            ws.close();
            return false;
        }
        const Json& infos = root["result"]["targetInfos"];
        std::string museId, blankId;
        if (infos.isArray()) {
            for (const Json& t : infos.array) {
                if (t["type"].asString() != "page") continue;
                std::string id = t["targetId"].asString();
                if (id.empty()) continue;
                if (isMusePageUrl(t["url"].asString(), url)) {
                    museId = id;
                    break;
                }
                if (blankId.empty() &&
                    isBlankPageUrl(t["url"].asString()))
                    blankId = id;
            }
        }
        std::string targetId = !museId.empty() ? museId : blankId;
        bool blank = museId.empty() && !blankId.empty();
        if (targetId.empty()) {
            if (!mayCreateTab(port)) {
                error = "NO PAGE TAB";
                ws.close();
                return false;
            }
            Json created;
            if (!call("Target.createTarget",
                      "{\"url\":" + jsonEscape(url) + "}", created,
                      error)) {
                ws.close();
                return false;
            }
            targetId = created["result"]["targetId"].asString();
            std::printf("[muse-voice][adapter:browser] "
                        "Target.createTarget: %s\n",
                        targetId.empty() ? "failed" : "tab created");
            std::fflush(stdout);
            if (targetId.empty()) {
                error = "NO PAGE TAB";
                ws.close();
                return false;
            }
        }
        Json attached;
        if (!call("Target.attachToTarget",
                  "{\"targetId\":" + jsonEscape(targetId) +
                      ",\"flatten\":true}",
                  attached, error)) {
            ws.close();
            return false;
        }
        sessionId = attached["result"]["sessionId"].asString();
        if (sessionId.empty()) {
            error = "CDP ATTACH FAILED";
            ws.close();
            return false;
        }
        if (blank) navigateTo(url);
        std::printf("[muse-voice][adapter:browser] attached via "
                    "browser-level WS on port %d (session %s)\n",
                    port, sessionId.c_str());
        std::fflush(stdout);
        return true;
    }

    // a11: is a Muse page already debuggable on this port? Used
    // to find an existing browser whose port differs from the
    // configured one before launching another instance.
    static bool probeMusePage(int port, const std::string& url) {
        std::string body;
        if (!httpRequest(port, "GET", "/json/list", body))
            return false;
        Json targets;
        if (!parseJson(body, targets) || !targets.isArray())
            return false;
        for (const Json& t : targets.array) {
            if (t["type"].asString() != "page") continue;
            if (t["webSocketDebuggerUrl"].asString().empty()) continue;
            if (isMusePageUrl(t["url"].asString(), url)) return true;
        }
        return false;
    }

    // Muse page first, then a blank/new-tab page (navigated by
    // the caller). Arbitrary other pages are never adopted:
    // driving some unrelated tab, or spawning a fresh Muse tab
    // next to it on every retry, are both wrong.
    static std::string pickTarget(const Json& targets,
                                  const std::string& url,
                                  bool* blankOut = nullptr) {
        std::string blankWs;
        for (const Json& t : targets.array) {
            if (t["type"].asString() != "page") continue;
            std::string wsUrl = t["webSocketDebuggerUrl"].asString();
            if (wsUrl.empty()) continue;
            if (isMusePageUrl(t["url"].asString(), url)) {
                if (blankOut) *blankOut = false;
                return wsUrl;
            }
            if (blankWs.empty() && isBlankPageUrl(t["url"].asString()))
                blankWs = wsUrl;
        }
        if (blankOut) *blankOut = !blankWs.empty();
        return blankWs;
    }

    static std::string wsPath(const std::string& wsUrl) {
        size_t scheme = wsUrl.find("://");
        if (scheme == std::string::npos) return "";
        size_t slash = wsUrl.find('/', scheme + 3);
        return slash == std::string::npos ? "/" : wsUrl.substr(slash);
    }

    // Runtime.evaluate; returns the string result via `value`.
    bool evaluate(const std::string& js, std::string& value,
                  std::string& error) {
        Json root;
        if (!call("Runtime.evaluate",
                  "{\"expression\":" + jsonEscape(js) +
                      ",\"returnByValue\":true,\"awaitPromise\":true}",
                  root, error))
            return false;
        const Json& result = root["result"]["result"];
        if (!root["result"]["exceptionDetails"].isObject() &&
            result["type"].asString() == "string") {
            value = result["value"].asString();
            return true;
        }
        error = "PAGE EVAL ERROR";
        return false;
    }
};

std::string asciiUpperTruncate(const std::string& s, size_t maxLen) {
    std::string out;
    for (unsigned char c : s) {
        if (c >= 32 && c < 127)
            out += (char)std::toupper(c);
        else if (c == '\n' || c == '\t')
            out += ' ';
        // Non-ASCII bytes are dropped: panel font is ASCII-only.
        if (out.size() >= maxLen) break;
    }
    return out;
}

}  // namespace

// ---------------------------------------------------------------
// BrowserAdapter: worker thread owns the CDP session; onEvent only
// enqueues so the render/input loop never blocks on the browser.
// ---------------------------------------------------------------
BrowserAdapter::BrowserAdapter(BrowserConfig cfg) : cfg_(std::move(cfg)) {
    status_.error = "STARTING";
    worker_ = std::thread(&BrowserAdapter::workerMain, this);
}

BrowserAdapter::~BrowserAdapter() {
    stop_ = true;
    cv_.notify_all();
    if (worker_.joinable()) worker_.join();
}

void BrowserAdapter::onEvent(AdapterEvent ev) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        queue_.push(ev);
    }
    cv_.notify_all();
}

bool BrowserAdapter::relaunchBrowser() {
    // Queued to the worker: resets the auto-relaunch budget and
    // forces an immediate launch attempt (escalating to the
    // recovery profile if the normal one stays unreachable).
    relaunchRequested_ = true;
    cv_.notify_all();
    std::printf("[muse-voice][adapter:browser] manual relaunch "
                "requested from settings UI\n");
    std::fflush(stdout);
    return true;
}

void BrowserAdapter::pollFeedback(std::vector<UiEvent>& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    out.insert(out.end(), feedback_.begin(), feedback_.end());
    feedback_.clear();
}

BrowserStatus BrowserAdapter::status() const {
    std::lock_guard<std::mutex> lock(
        const_cast<std::mutex&>(mutex_));
    return status_;
}

void BrowserAdapter::setStatus(const BrowserStatus& s) {
    std::lock_guard<std::mutex> lock(mutex_);
    status_ = s;
}

std::string BrowserAdapter::statusLine() const {
    return status().summary();
}

std::string BrowserAdapter::subtitleOverride() const {
    BrowserStatus s = status();
    if (!s.caption.empty() && s.inCall) {
        std::string cap = asciiUpperTruncate(s.caption, 42);
        if (!cap.empty()) return cap;
    }
    if (s.loginLikely) return "LOGIN WAIT: SIGN IN IN BROWSER";
    if (!s.connected)
        return "BROWSER: " + asciiUpperTruncate(s.summary(), 34);
    return "";
}

void BrowserAdapter::workerMain() {
    CdpClient cdp;
    BrowserStatus st;
    // a10: resolve the Chromium-family browser once (kind, profile,
    // per-kind CDP port). Switching kind in the settings UI
    // recreates this adapter, so resolution never goes stale.
    ResolvedBrowser browser = resolveBrowser(cfg_);
    st.browserName = browser.label();
    st.debugPort = browser.debugPort;
    if (!browser.found())
        st.error = browser.label() + " NOT FOUND";
    std::printf("[muse-voice][adapter:browser] kind=%s resolved=%s "
                "exe=%s profile=%s port=%d\n",
                cfg_.kind.c_str(), browser.label().c_str(),
                browser.found() ? browser.executable.c_str() : "(none)",
                browser.profileDir.c_str(), browser.debugPort);
    std::fflush(stdout);
    setStatus(st);
    // a11 recovery state. a10 launched the browser exactly once:
    // if that window was later closed, or the profile ended up
    // held by a process started without a debug port (taskbar
    // reopen, Edge update restart, startup boost), the adapter
    // retried the dead port forever and only ever said
    // "BROWSER NOT REACHABLE". Now: reconnect with backoff,
    // relaunch with a cooldown and an attempt cap, discover an
    // already-running browser's real port, and finally escalate
    // to a recovery profile/port (fresh sign-in) with guidance.
    bool everConnected = false;
    bool usingRecoveryProfile = false;
    int launchAttempts = 0;
    int connectFailures = 0;
    auto lastLaunch = std::chrono::steady_clock::now() -
                      std::chrono::seconds(3600);
    auto nextConnectTry = std::chrono::steady_clock::now();
    auto lastPoll = std::chrono::steady_clock::now() -
                    std::chrono::seconds(10);
    std::string lastCaption;
    auto lastCaptionChange = std::chrono::steady_clock::now();
    bool speaking = false;
    // a13 PTT mute gate + enforcement bookkeeping.
    MuteGate gate;
    int muteAttempts = 0;
    auto lastMuteEnforce = std::chrono::steady_clock::now() -
                           std::chrono::seconds(10);
    bool prevInCall = false;
    std::string lastButtonsLog;

    auto applyPageState = [&](const BrowserPageState& page,
                              const std::string& detail) {
        if (page.loginLikely != st.loginLikely) {
            std::printf("[muse-voice][adapter:browser] %s\n",
                        page.loginLikely
                            ? "login wait: sign in in the browser "
                              "window (polling slowed, input "
                              "untouched)"
                            : "login detected: resuming normal "
                              "polling and button control");
            std::fflush(stdout);
        }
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
            page.museName != st.museName) {
            std::printf("[muse-voice][adapter:browser] connected "
                        "Muse name: %s (via %s)\n",
                        page.museName.c_str(),
                        page.museNameSource.c_str());
            std::fflush(stdout);
        }
        if (!page.museName.empty()) {
            st.museName = page.museName;
            st.museNameSource = page.museNameSource;
        }
        if (page.detail.rfind("clicked:", 0) == 0)
            st.lastClicked = page.detail.substr(8);
        // a13: call UI appearing/disappearing drives the gate even
        // when the user clicked in the browser window directly.
        if (page.inCall && !prevInCall) {
            gate.onCallAppeared(cfg_.pttMode == "mute",
                                cfg_.startMuted);
            muteAttempts = 0;
            std::printf("[muse-voice][adapter:browser] call UI "
                        "appeared: end='%s' mute='%s' "
                        "unmute='%s' muted=%d known=%d "
                        "desiredMuted=%d\n",
                        page.endLabel.c_str(),
                        page.muteLabel.c_str(),
                        page.unmuteLabel.c_str(),
                        page.muted ? 1 : 0,
                        page.mutedKnown ? 1 : 0,
                        gate.desiredKnown && gate.desiredMuted
                            ? 1 : 0);
            std::fflush(stdout);
        } else if (!page.inCall && prevInCall) {
            gate.onCallEnded();
            muteAttempts = 0;
        }
        prevInCall = page.inCall;
        // Log the visible button labels whenever they change
        // during a call: this is the evidence needed to fix mute
        // patterns/selectors in the config file if lookup fails.
        if (page.inCall && !page.buttons.empty() &&
            page.buttons != lastButtonsLog) {
            lastButtonsLog = page.buttons;
            std::printf("[muse-voice][adapter:browser] buttons: %s\n",
                        page.buttons.c_str());
            std::fflush(stdout);
        }
        if (page.detail.rfind("not-found:", 0) == 0)
            std::printf("[muse-voice][adapter:browser] %s; visible "
                        "buttons: %s\n",
                        page.detail.c_str(),
                        page.buttons.empty()
                            ? "(none / not in call)"
                            : page.buttons.c_str()),
                std::fflush(stdout);
        st.desiredMutedKnown = gate.desiredKnown;
        st.desiredMuted = gate.desiredMuted;
        st.error.clear();
        st.detail = usingRecoveryProfile
                        ? "RECOVERY PROFILE: SIGN IN AGAIN"
                        : "";
        st.reconnectAttempt = 0;
        st.launchAttempts = 0;
        st.nextRetrySeconds = 0;
        if (!detail.empty())
            std::printf("[muse-voice][adapter:browser] %s (inCall=%d "
                        "muted=%d login=%d)\n",
                        detail.c_str(), page.inCall ? 1 : 0,
                        page.muted ? 1 : 0, page.loginLikely ? 1 : 0);
        std::fflush(stdout);
        // Caption changes while in a call approximate "Muse is
        // speaking" for the panel status pill.
        auto now = std::chrono::steady_clock::now();
        if (page.inCall && !page.caption.empty() &&
            page.caption != lastCaption) {
            lastCaption = page.caption;
            lastCaptionChange = now;
            if (!speaking) {
                speaking = true;
                std::lock_guard<std::mutex> lock(mutex_);
                feedback_.push_back(UiEvent::AdapterSpeakingStarted);
            }
        } else if (speaking &&
                   now - lastCaptionChange > std::chrono::seconds(4)) {
            speaking = false;
            std::lock_guard<std::mutex> lock(mutex_);
            feedback_.push_back(UiEvent::AdapterSpeakingStopped);
        }
        setStatus(st);
    };

    auto runAction = [&](const std::string& action) -> bool {
        std::string value, error;
        if (!cdp.evaluate(buildBrowserActionJs(action, cfg_), value,
                          error)) {
            st.connected = false;
            st.error = error;
            st.detail = "CONNECTION LOST: RECONNECTING";
            st.inCall = false;
            st.loginLikely = false;
            setStatus(st);
            cdp.ws.close();
            nextConnectTry = std::chrono::steady_clock::now();
            std::printf("[muse-voice][adapter:browser] action %s failed: "
                        "%s\n",
                        action.c_str(), error.c_str());
            std::fflush(stdout);
            return false;
        }
        BrowserPageState page;
        if (parseBrowserPageState(value, page)) {
            applyPageState(page, page.detail);
            return page.detail.rfind("not-found", 0) != 0;
        }
        st.error = "BAD PAGE STATE";
        setStatus(st);
        return false;
    };

    while (!stop_) {
        AdapterEvent ev;
        bool haveEvent = false;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            if (cv_.wait_for(lock, std::chrono::milliseconds(250),
                             [&] { return stop_ || !queue_.empty(); })) {
                if (!queue_.empty()) {
                    ev = queue_.front();
                    queue_.pop();
                    haveEvent = true;
                }
            }
        }
        if (stop_) break;
        auto now = std::chrono::steady_clock::now();

        // a11: manual relaunch from the settings UI. Resets the
        // auto-relaunch budget; if we are already on the recovery
        // profile it stays there, otherwise the escalation below
        // re-runs from the normal profile.
        bool manualRelaunch = relaunchRequested_.exchange(false);
        if (manualRelaunch) {
            // Pressing RELAUNCH while the port stayed closed
            // through earlier launches means the profile is held
            // by a process without a debug port: escalate to the
            // recovery profile right away instead of repeating
            // the same no-op launch.
            if (!usingRecoveryProfile && launchAttempts >= 1 &&
                st.error == "PORT CLOSED") {
                usingRecoveryProfile = true;
                std::printf(
                    "[muse-voice][adapter:browser] manual relaunch "
                    "with port still closed: switching to "
                    "recovery profile %s on port %d (sign-in "
                    "required)\n",
                    browserRecoveryProfileDir(browser).c_str(),
                    browserRecoveryDebugPort(browser));
                std::fflush(stdout);
            }
            launchAttempts = 0;
            connectFailures = 0;
            if (cdp.ws.isOpen()) cdp.ws.close();
            st.connected = false;
            st.inCall = false;
            st.error = "RELAUNCHING BROWSER";
            st.detail = "MANUAL RELAUNCH...";
            nextConnectTry = now;
            setStatus(st);
        }

        // (Re)connect with backoff; (re)launch when policy allows.
        if (!cdp.ws.isOpen() && now >= nextConnectTry) {
            // Candidate ports, best first: the configured port,
            // the port an already-running browser recorded in
            // DevToolsActivePort, the other kinds' ports and the
            // recovery port (port-mismatch discovery). Only ports
            // actually serving a Muse page are adopted, so a
            // stray CDP endpoint is never driven by mistake.
            ResolvedBrowser target = browser;
            if (usingRecoveryProfile) {
                target.profileDir =
                    browserRecoveryProfileDir(browser);
                target.debugPort =
                    browserRecoveryDebugPort(browser);
            }
            std::vector<int> candidates = {target.debugPort};
            int recordedPort = 0;
            std::string recordedWsPath;
            {
                std::ifstream f(target.profileDir +
                                "/DevToolsActivePort");
                if (f) {
                    std::stringstream ss;
                    ss << f.rdbuf();
                    recordedPort = parseDevToolsActivePort(ss.str());
                    recordedWsPath =
                        parseDevToolsActivePortPath(ss.str());
                    if (recordedPort > 0 &&
                        recordedPort != target.debugPort)
                        candidates.push_back(recordedPort);
                }
            }
            for (int off = 0; off < 4; ++off) {
                int port = cfg_.debugPort + off;
                if (port != target.debugPort)
                    candidates.push_back(port);
            }
            int recoveryPort = browserRecoveryDebugPort(browser);
            if (recoveryPort != target.debugPort)
                candidates.push_back(recoveryPort);

            std::string error;
            int connectedPort = 0;
            // Primary port: full attach (opens a tab if needed,
            // rate-limited inside CdpClient).
            if (cdp.attach(target.debugPort, cfg_.url, error)) {
                connectedPort = target.debugPort;
            } else if (error != "PORT CLOSED" &&
                       !recordedWsPath.empty()) {
                // a12: TCP answered but HTTP discovery did not
                // (CDP HTTP TIMEOUT / 404 / ...). Bypass HTTP and
                // connect the browser-level WebSocket recorded in
                // DevToolsActivePort directly. Relaunching the
                // browser here only handed it another muse.ai
                // tab per retry (a11 on-device report).
                int wsPort = recordedPort > 0 ? recordedPort
                                              : target.debugPort;
                std::printf(
                    "[muse-voice][adapter:browser] HTTP discovery "
                    "failed (%s); trying browser-level WS from "
                    "DevToolsActivePort (port %d, path %s)\n",
                    error.c_str(), wsPort, recordedWsPath.c_str());
                std::fflush(stdout);
                std::string wsError;
                if (cdp.attachViaBrowserWs(wsPort, recordedWsPath,
                                           cfg_.url, wsError)) {
                    connectedPort = wsPort;
                } else {
                    std::printf(
                        "[muse-voice][adapter:browser] browser-level "
                        "WS also failed: %s\n",
                        wsError.c_str());
                    std::fflush(stdout);
                }
            }
            if (connectedPort == 0 &&
                (error == "PORT CLOSED" || error == "NO PAGE TAB")) {
                // Other ports: only adopt one already serving
                // Muse (existing browser, different port). a12:
                // skipped when the primary port answered TCP but
                // not HTTP, to avoid hammering five ports and
                // spawning tabs while the real browser is stuck.
                for (size_t i = 1; i < candidates.size(); ++i) {
                    if (!CdpClient::probeMusePage(candidates[i],
                                                  cfg_.url))
                        continue;
                    std::string altError;
                    if (cdp.attach(candidates[i], cfg_.url,
                                   altError)) {
                        connectedPort = candidates[i];
                        std::printf(
                            "[muse-voice][adapter:browser] adopted "
                            "existing browser on port %d "
                            "(configured %d)\n",
                            connectedPort, target.debugPort);
                        std::fflush(stdout);
                        break;
                    }
                }
            }

            if (connectedPort > 0) {
                everConnected = true;
                connectFailures = 0;
                launchAttempts = 0;
                st.connected = true;
                st.error.clear();
                st.debugPort = connectedPort;
                st.detail =
                    usingRecoveryProfile
                        ? "RECOVERY PROFILE: SIGN IN AGAIN"
                        : (connectedPort != target.debugPort
                               ? "EXISTING BROWSER, PORT " +
                                     std::to_string(connectedPort)
                               : "");
                st.reconnectAttempt = 0;
                st.launchAttempts = 0;
                st.nextRetrySeconds = 0;
                setStatus(st);
                std::printf("[muse-voice][adapter:browser] connected "
                            "to %s on port %d\n",
                            browser.label().c_str(),
                            connectedPort);
                std::fflush(stdout);
                runAction("state");
            } else {
                ++connectFailures;
                int delay =
                    browserReconnectDelaySeconds(connectFailures - 1);
                nextConnectTry =
                    now + std::chrono::seconds(delay);
                int sinceLaunch = (int)std::chrono::duration_cast<
                    std::chrono::seconds>(now - lastLaunch).count();
                bool mayRelaunch = browserShouldRelaunch(
                    cfg_, manualRelaunch, launchAttempts,
                    sinceLaunch);
                // a12: something is listening but CDP HTTP/WS is
                // not answering (TIMEOUT/RESET/404/...).
                // Relaunching cannot fix that: the launch hands
                // off to the running process and (before a12)
                // added a muse.ai tab every time. Wait and
                // retry the connection instead; manual RELAUNCH
                // still works and no longer passes a URL.
                bool tcpAnsweredButCdpStuck =
                    error != "PORT CLOSED" && error != "NO PAGE TAB";
                if (tcpAnsweredButCdpStuck && !manualRelaunch)
                    mayRelaunch = false;
                // Escalation exception: two launches already
                // failed to open the port, so waiting out the
                // full cooldown only delays the recovery-profile
                // switch (a different profile has no lock to
                // respect). 5s grace is enough evidence.
                if (!mayRelaunch && cfg_.autoLaunch &&
                    !usingRecoveryProfile && launchAttempts >= 2 &&
                    error == "PORT CLOSED" && sinceLaunch >= 5 &&
                    launchAttempts <
                        std::clamp(cfg_.maxLaunchAttempts, 0, 20))
                    mayRelaunch = true;
                // Do not sleep past the moment a relaunch becomes
                // allowed; the backoff would otherwise add up to
                // 15-30s of dead time per recovery step.
                if (!mayRelaunch && launchAttempts > 0) {
                    int untilRelaunch =
                        std::clamp(cfg_.relaunchCooldownSeconds, 5,
                                   300) -
                        sinceLaunch;
                    if (untilRelaunch > 0 && untilRelaunch < delay) {
                        delay = untilRelaunch;
                        nextConnectTry =
                            now + std::chrono::seconds(delay);
                    }
                }
                // Escalation: same-profile relaunches demonstrably
                // did not open the port (profile held by a process
                // without a debug port). Switch to the recovery
                // profile/port; guidance says sign in again.
                if (mayRelaunch && !usingRecoveryProfile &&
                    launchAttempts >= 2 &&
                    error == "PORT CLOSED") {
                    usingRecoveryProfile = true;
                    std::printf(
                        "[muse-voice][adapter:browser] port %d stays "
                        "closed after %d launches: profile is "
                        "likely held by a browser started without "
                        "a debug port. Switching to recovery "
                        "profile %s on port %d (sign-in "
                        "required)\n",
                        target.debugPort, launchAttempts,
                        browserRecoveryProfileDir(browser).c_str(),
                        browserRecoveryDebugPort(browser));
                    std::fflush(stdout);
                }
                st.connected = false;
                st.inCall = false;
                st.loginLikely = false;
                st.error = error;
                st.reconnectAttempt = connectFailures;
                st.launchAttempts = launchAttempts;
                st.nextRetrySeconds = delay;
                if (mayRelaunch) {
                    ResolvedBrowser launchTarget = browser;
                    if (usingRecoveryProfile) {
                        launchTarget.profileDir =
                            browserRecoveryProfileDir(browser);
                        launchTarget.debugPort =
                            browserRecoveryDebugPort(browser);
                    }
                    std::string launchError;
                    if (launchBrowserProcess(cfg_, launchTarget,
                                             launchError)) {
                        ++launchAttempts;
                        lastLaunch = now;
                        st.browserLaunched = true;
                        st.launchAttempts = launchAttempts;
                        st.error = "BROWSER STARTING";
                        st.detail =
                            (usingRecoveryProfile
                                 ? "RECOVERY PROFILE: SIGN IN"
                                 : "LAUNCHED " +
                                       browser.label() +
                                       " - WAITING FOR PORT " +
                                       std::to_string(
                                           launchTarget
                                               .debugPort)) +
                            " (" + std::to_string(launchAttempts) +
                            "/" +
                            std::to_string(std::clamp(
                                cfg_.maxLaunchAttempts, 0, 20)) +
                            ")";
                        // Poll the port sooner while it starts.
                        nextConnectTry =
                            now + std::chrono::seconds(2);
                        st.nextRetrySeconds = 2;
                    } else {
                        st.error = launchError;
                        st.detail =
                            "LAUNCH FAILED: CHECK KIND/EXE";
                    }
                } else if (!cfg_.autoLaunch && !manualRelaunch) {
                    st.detail =
                        "AUTO-LAUNCH OFF: PRESS RELAUNCH";
                } else if (launchAttempts >=
                           std::clamp(cfg_.maxLaunchAttempts, 0,
                                      20)) {
                    st.detail =
                        "LIMIT HIT: CLOSE, THEN RELAUNCH";
                } else if (error == "PORT CLOSED") {
                    st.detail =
                        everConnected
                            ? "BROWSER CLOSED? RELAUNCH " +
                                  std::to_string(
                                      std::clamp(
                                          cfg_.relaunchCooldownSeconds,
                                          5, 300) -
                                      sinceLaunch) +
                                  "S"
                            : "PORT " +
                                  std::to_string(target.debugPort) +
                                  " CLOSED: NO DEBUG PORT?";
                } else if (tcpAnsweredButCdpStuck) {
                    st.detail =
                        "TCP OK, CDP STUCK P" +
                        std::to_string(target.debugPort) +
                        ": WAITING (NO NEW TABS)";
                } else if (error == "NO PAGE TAB") {
                    st.detail =
                        "TAB CLOSED: RELAUNCH = NEW TAB";
                } else {
                    st.detail = "RETRY IN " +
                                std::to_string(delay) + "S (TRY " +
                                std::to_string(connectFailures) +
                                ")";
                }
                std::printf(
                    "[muse-voice][adapter:browser] connect failed: "
                    "%s (try %d, launches %d, next in %ds) %s\n",
                    error.c_str(), connectFailures, launchAttempts,
                    st.nextRetrySeconds, st.detail.c_str());
                std::fflush(stdout);
                setStatus(st);
            }
        } else if (!cdp.ws.isOpen()) {
            // Keep the countdown honest between attempts.
            int remain = (int)std::chrono::duration_cast<
                std::chrono::seconds>(nextConnectTry - now).count();
            if (remain != st.nextRetrySeconds && remain >= 0) {
                st.nextRetrySeconds = remain;
                setStatus(st);
            }
        }

        if (haveEvent && cdp.ws.isOpen() && st.loginLikely) {
            // Login wait: never click anything on the sign-in page.
            // The in-page script guards this too; dropping here
            // also avoids a pointless CDP round-trip per press.
            std::printf("[muse-voice][adapter:browser] event %s ignored: "
                        "waiting for login in the browser window\n",
                        toString(ev));
            std::fflush(stdout);
        } else if (haveEvent && cdp.ws.isOpen()) {
            // a13: every event updates the desired mic state first;
            // the enforcement step below then converges the page
            // to it (also after the call UI appears late).
            bool wasDesiredKnown = gate.desiredKnown;
            bool wasDesiredMuted = gate.desiredMuted;
            gate.onEvent(ev, cfg_.pttMode == "mute",
                         cfg_.startMuted);
            if (gate.desiredKnown != wasDesiredKnown ||
                gate.desiredMuted != wasDesiredMuted)
                muteAttempts = 0;
            st.desiredMutedKnown = gate.desiredKnown;
            st.desiredMuted = gate.desiredMuted;
            std::printf("[muse-voice][adapter:browser] event %s "
                        "(inCall=%d muted=%d known=%d "
                        "desiredMuted=%s)\n",
                        toString(ev), st.inCall ? 1 : 0,
                        st.muted ? 1 : 0, st.mutedKnown ? 1 : 0,
                        gate.desiredKnown
                            ? (gate.desiredMuted ? "1" : "0")
                            : "-");
            std::fflush(stdout);
            switch (ev) {
                case AdapterEvent::ConversationStarted:
                    // a13: no unmute here. In PTT mode the gate
                    // wants muted and enforcement applies it once
                    // the call UI exists; a12 unmuted an already
                    // open call, defeating push-to-talk.
                    if (!st.inCall) runAction("start");
                    break;
                case AdapterEvent::ConversationStopped:
                    if (st.inCall) runAction("end");
                    break;
                case AdapterEvent::TalkStarted:
                    if (cfg_.pttMode == "mute" && !st.inCall)
                        runAction("start");
                    break;
                case AdapterEvent::TalkStopped:
                case AdapterEvent::MuteOn:
                case AdapterEvent::MuteOff:
                    // Handled by gate enforcement below, which
                    // also covers "call UI not up yet" and clicks
                    // that did not register.
                    break;
            }
        } else if (haveEvent) {
            std::printf("[muse-voice][adapter:browser] event %s dropped: "
                        "browser not connected (%s)\n",
                        toString(ev), st.error.c_str());
            std::fflush(stdout);
        }

        // Periodic state poll keeps panel/dashboard honest even when
        // the user clicks things in the browser window directly.
        // While the login form is up the interval stretches out
        // (default 10s, never under 5s) and the probe itself is a
        // cheap early return, so typing is left completely alone;
        // login completion is picked up within one interval.
        if (cdp.ws.isOpen() &&
            now - lastPoll >
                std::chrono::seconds(
                    browserPollIntervalSeconds(cfg_, st.loginLikely))) {
            lastPoll = now;
            runAction("state");
        }

        // a13 mute enforcement: converge the page mic to the gate.
        // Runs after events and polls; spaced so the page can
        // settle between clicks, capped by muteGateAction.
        if (cdp.ws.isOpen() && !st.loginLikely && st.inCall) {
            MuteAction act = muteGateAction(
                gate, st.inCall, st.mutedKnown, st.muted,
                muteAttempts);
            if (act != MuteAction::None &&
                now - lastMuteEnforce >
                    std::chrono::milliseconds(700)) {
                lastMuteEnforce = now;
                ++muteAttempts;
                std::printf("[muse-voice][adapter:browser] enforcing "
                            "%s (attempt %d, page muted=%d "
                            "known=%d)\n",
                            act == MuteAction::ClickMute ? "mute"
                                                         : "unmute",
                            muteAttempts, st.muted ? 1 : 0,
                            st.mutedKnown ? 1 : 0);
                std::fflush(stdout);
                runAction(act == MuteAction::ClickMute ? "mute"
                                                       : "unmute");
            }
            // Dashboard/desktop detail line: mic state at a glance.
            std::string micDetail;
            if (gate.desiredKnown && gate.desiredMuted)
                micDetail = (st.mutedKnown && st.muted)
                                ? "MIC MUTED (PTT GATE)"
                                : "MIC OPEN? MUTING...";
            else if (gate.desiredKnown)
                micDetail = (st.mutedKnown && !st.muted)
                                ? "MIC OPEN (TALK)"
                                : "MIC MUTED? UNMUTING...";
            if (!micDetail.empty() &&
                st.detail != micDetail &&
                !usingRecoveryProfile) {
                st.detail = micDetail;
                st.desiredMutedKnown = gate.desiredKnown;
                st.desiredMuted = gate.desiredMuted;
                setStatus(st);
            }
        }
    }
    cdp.ws.close();
}

}  // namespace muse_voice
