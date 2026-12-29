#include "muse_voice/browser_adapter.hpp"
#include "muse_voice/naming.hpp"
#include "muse_voice/log.hpp"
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
          ",avatar:" + jsonEscape(cfg.avatarSelector) +
          ",detectAvatar:" + (cfg.detectAvatar ? "true" : "false") +
          ",chat:" + jsonEscape(cfg.chatSelector) +
          ",thinking:" + jsonEscape(cfg.thinkingSelector) +
          ",detectChat:" + (cfg.detectChat ? "true" : "false") +
          // b2: call-audio volume 0..1 (see audioDiag).
          ",volume:" +
          std::to_string(std::clamp(cfg.volumePercent, 0, 100) / 100.0) +
          ",login:" + jsonEscape(cfg.loginSelector) + "};";
    js += "var PAT={start:" + jsStringArray(cfg.startPatterns) +
          ",end:" + jsStringArray(cfg.endPatterns) +
          ",mute:" + jsStringArray(cfg.mutePatterns) +
          ",unmute:" + jsStringArray(cfg.unmutePatterns) + "};";
    js += R"JS(
function normLabel(s){
  return (s||'').replace(/\s+/g,' ').trim().toLowerCase();
}
function labelSources(el){
  // a34: keep the label sources separate instead of joining
  // them. The old join produced duplicates ("通話 通話" from
  // aria-label + text) and, worse, let a chat message card
  // whose body merely mentioned ミュート look like a mute
  // button: on device the probe clicked that card over and
  // over (opening the completed-task detail) while enforcing
  // mute, and reported a call that was not happening.
  // textContent, not innerText (forces layout).
  var out=[],seen={};
  function add(s){
    s=normLabel(s);
    if(s&&!seen[s]){ seen[s]=1; out.push(s); }
  }
  if(el.getAttribute) add(el.getAttribute('aria-label'));
  add(el.title);
  add(el.textContent);
  return out;
}
function label(el){
  // Display/diagnostic form: the shortest source is the
  // control's own name; longer sources are descriptions or
  // (for cards) body text.
  var src=labelSources(el),best='';
  for(var i=0;i<src.length;i++)
    if(!best||src[i].length<best.length) best=src[i];
  return best;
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
    startLabel:'',muteLabel:'',unmuteLabel:'',endLabel:'',buttons:'',
    museName:'',museNameSource:'',
    avatarUrl:'',avatarSource:'',avatarDiag:'login-wait',
    chat:[],chatSource:'',chatRoleDiag:'',audioDiag:'',outputMutedKnown:false,
    outputMuted:false});
}
var _buttons=null;
function buttons(){
  // One scan per probe evaluation, shared by start/end/mute/
  // unmute lookup and the diagnostics list.
  if(!_buttons)
    _buttons=Array.prototype.slice.call(
      document.querySelectorAll('button,[role="button"],a'))
      .filter(visible);
  return _buttons;
}
function ancestorHint(el){
  // a36: where does this element live? The right-hand task
  // list is the recurring false positive: a short task row
  // whose title merely mentions ミュート / 通話 is shaped
  // enough like a control to pass the a34 checks (short text,
  // few descendants, button-sized), so mute enforcement /
  // start clicked it and opened the task detail. Call
  // controls never live in a task/activity list, a sidebar
  // or navigation chrome, so any such ancestor disqualifies
  // the element outright. Returns a short hint for the log,
  // or '' when the element is in ordinary page content.
  // a37: walk only 12 levels. a36 walked 24 and treated any
  // matching ancestor as disqualifying; on device that
  // excluded every candidate (not-found:start with an empty
  // button list, task list shown or hidden), i.e. some
  // layout ancestor of the real controls matched. A task
  // list container is a near ancestor of its rows; a far
  // layout root is not evidence about this element.
  var node=el,depth=0;
  while(node&&depth<12){
    var tag=(node.tagName||'').toLowerCase();
    var role=(node.getAttribute&&
      node.getAttribute('role')||'').toLowerCase();
    if(tag==='aside'||tag==='nav')
      return tag;
    if(role==='complementary'||role==='navigation'||
       role==='article'||role==='log'||role==='list'||
       role==='listitem'||role==='tree'||role==='treeitem'||
       role==='menu'||role==='menuitem')
      return 'role='+role;
    var h='';
    try{
      h=((typeof node.className==='string'?node.className:'')+' '+
        (node.id||'')+' '+
        (node.getAttribute&&
          (node.getAttribute('data-testid')||'')||'')+' '+
        (depth<4&&node.getAttribute&&
          (node.getAttribute('aria-label')||'')||''))
        .toLowerCase();
    }catch(e){}
    if(/(^|[^a-z])tasks?([^a-z]|$)/.test(h)||
       h.indexOf('タスク')>=0)
      return 'task-ancestor';
    // Note: no bare "background"/"job" here -- utility
    // classes like bg-background are on ordinary layout
    // ancestors of the real call controls too.
    if(/(^|[^a-z])(activity|activities|sidebar|side-panel|right-panel)([^a-z]|$)/
        .test(h))
      return 'panel-ancestor';
    node=node.parentElement; depth++;
  }
  return '';
}
function describeEl(el){
  // a36 diagnostics: what exactly was clicked / is a
  // candidate (tag, role, position, size, ancestor hint), so
  // a wrong click can be identified from muse-voice.log
  // instead of guessed at.
  try{
    var r=el.getBoundingClientRect();
    var role=el.getAttribute&&el.getAttribute('role');
    return (el.tagName||'?').toLowerCase()+
      (role?'['+role+']':'')+'@'+
      Math.round(r.left)+','+Math.round(r.top)+' '+
      Math.round(r.width)+'x'+Math.round(r.height)+
      (ancestorHint(el)?' in:'+ancestorHint(el):'');
  }catch(e){ return '?'; }
}
function controlRejectReason(el){
  // '' when control-shaped, else a short reason for the log.
  // a37: the a36 log showed not-found:start with an EMPTY
  // candidate list, so every labelled button was being
  // rejected and the log could not say why. Reasons are now
  // reported for pattern-matching rejects (buttonLabels).
  if(el.getAttribute&&
     el.getAttribute('aria-disabled')==='true')
    return 'aria-disabled';
  if((el.tagName||'')==='A'&&
     !(el.getAttribute&&
       el.getAttribute('role')==='button'))
    return 'link';
  var hint=ancestorHint(el);
  if(hint) return 'ancestor:'+hint;
  if(normLabel(el.textContent).length>48) return 'long-text';
  var src=labelSources(el),short=false;
  for(var i=0;i<src.length;i++)
    if(src[i].length<=48) short=true;
  if(!short) return 'no-short-label';
  try{
    if(el.querySelector&&
       el.querySelector('button,[role="button"],a'))
      return 'nested-control';
    if(el.querySelectorAll&&
       el.querySelectorAll('*').length>16)
      return 'many-descendants';
  }catch(e){}
  try{
    var r=el.getBoundingClientRect();
    if(r.width<12||r.width>380||r.height<12||r.height>120)
      return 'size:'+Math.round(r.width)+'x'+
        Math.round(r.height);
    var vw=window.innerWidth||0;
    if(vw>0&&r.width>200&&
       (r.left+r.width/2)>vw*0.72)
      return 'right-panel-row';
  }catch(e){}
  return '';
}
function controlLike(el){
  // a34: is this element shaped like a call control, as
  // opposed to a chat message / task card that happens to be
  // clickable? (See controlRejectReason for the checks and
  // a36 ancestorHint for the task-list exclusion.)
  return !controlRejectReason(el);
}
function strongControl(el){
  // a37 rescue tier: an unmistakable small button, whatever
  // chrome it sits in. a36's ancestor exclusion evidently
  // also covered the real start control (empty candidate
  // list on device, task list shown or hidden), so find()
  // falls back to this shape + an exact/prefix label match.
  // A task row is a wide row/link with a sentence title; it
  // is not a <=240x80 button whose whole name is exactly
  // the call-control label, so this does not reopen the
  // task-detail misclick.
  var tag=(el.tagName||'');
  if(tag!=='BUTTON'&&tag!=='A'&&
     !(el.getAttribute&&
       el.getAttribute('role')==='button'))
    return false;
  if(el.getAttribute&&
     el.getAttribute('aria-disabled')==='true') return false;
  if(normLabel(el.textContent).length>48) return false;
  try{
    if(el.querySelector&&
       el.querySelector('button,[role="button"],a'))
      return false;
    if(el.querySelectorAll&&
       el.querySelectorAll('*').length>16) return false;
    var r=el.getBoundingClientRect();
    if(r.width<12||r.width>240||r.height<12||r.height>80)
      return false;
  }catch(e){ return false; }
  return true;
}
function matchScore(src,pat){
  // How well one label source matches one pattern. Exact
  // names beat prefixes beat mere mentions, so 通話 (start)
  // does not steal 通話を終了 (end) and ミュート does not
  // steal ミュートを解除 (unmute). ASCII patterns need word
  // boundaries ("call" must not match "recall").
  // a36: mere mention is no longer enough. A task title like
  // 「対象ライブをミュートで開く」 contains ミュート but is
  // not a mute button; find() only accepts exact/prefix
  // matches (score >= 80), so containment scores below are
  // diagnostic only and never clicked. Japanese containment
  // additionally requires a label barely longer than the
  // pattern (マイクをミュート is also an explicit pattern).
  pat=normLabel(pat);
  if(!pat||!src||src.length>48) return 0;
  if(src===pat) return 100;
  if(src.indexOf(pat)===0) return 80;
  // a37: a short label ENDING in the pattern ("<name>と通話",
  // "start a call") is the control naming its action last;
  // score it like a prefix. Length-capped so a task title
  // that merely ends with the word stays a mention, and
  // find()'s shape gates still apply.
  if(src.length<=pat.length+6&&
     src.slice(src.length-pat.length)===pat) return 85;
  if(/^[\x00-\x7f]+$/.test(pat)){
    var esc=pat.replace(/[.*+?^${}()|[\]\\]/g,'\\$&');
    return new RegExp('(^|[^a-z0-9])'+esc+'([^a-z0-9]|$)')
      .test(src)?50:0;
  }
  return (src.indexOf(pat)>=0&&
          src.length<=pat.length+4)?50:0;
}
function kindScore(el,kind){
  var src=labelSources(el),best=0;
  for(var i=0;i<src.length;i++)
    for(var j=0;j<PAT[kind].length;j++){
      var s=matchScore(src[i],PAT[kind][j]);
      if(s>best) best=s;
    }
  return best;
}
function matches(el,pats){
  var src=labelSources(el);
  for(var i=0;i<src.length;i++)
    for(var j=0;j<pats.length;j++)
      if(matchScore(src[i],pats[j])>0) return true;
  return false;
}
function isOutputMute(el){
  // a39: the call UI has TWO mute toggles side by side: the
  // microphone mute (ミュート) and the call-audio/output mute
  // (通話音声をミュート). On device (a38 log) mic-mute
  // enforcement clicked ミュート first; the page still read
  // muted=0, so the retry clicked 通話音声をミュート next --
  // muting the Muse's voice itself, while the start/end
  // chimes (played before enforcement / after hang-up) stayed
  // audible. An output-mute control is never the mic control.
  var src=labelSources(el);
  for(var i=0;i<src.length;i++){
    var l=src[i];
    if(l.indexOf('通話音声')>=0||l.indexOf('音声出力')>=0||
       l.indexOf('スピーカー')>=0)
      return true;
    if(/(speaker|call audio|audio output|output)/.test(l)&&
       /(mute|unmute)/.test(l))
      return true;
  }
  return false;
}
function outputMuteButton(){
  // The output-mute toggle, if present, with its state:
  // label flips to ...を解除 / unmute... while output is
  // muted (or aria-pressed=true on a fixed label).
  var bs=buttons(),best=null;
  for(var i=0;i<bs.length;i++){
    if(!isOutputMute(bs[i])) continue;
    if(!controlLike(bs[i])&&!strongControl(bs[i])) continue;
    best=bs[i]; break;
  }
  if(!best) return null;
  var l=label(best),muted=false;
  if(l.indexOf('解除')>=0||l.indexOf('unmute')>=0) muted=true;
  var pr=pressed(best);
  if(pr!==null) muted=pr;
  return {el:best,muted:muted};
}
function find(kind){
  if(SEL[kind]){
    try{
      var el=document.querySelector(SEL[kind]);
      if(el&&visible(el)) return el;
    }catch(e){}
  }
  // Highest score wins; ties go to the shortest name. An
  // element that matches another kind at least as well is
  // that other control, not this one ("mute" inside
  // "unmute"/ミュートを解除, 通話 inside 通話を終了).
  var others={start:['end'],end:['start'],
              mute:['unmute'],unmute:['mute']}[kind]||[];
  var best=null,bestScore=0,bestLen=1e9,bs=buttons();
  for(var i=0;i<bs.length;i++){
    if(!controlLike(bs[i])) continue;
    if((kind==='mute'||kind==='unmute')&&isOutputMute(bs[i]))
      continue;  // a39: never the mic control (see above)
    var score=kindScore(bs[i],kind);
    if(!score) continue;
    var stolen=false;
    for(var o=0;o<others.length;o++)
      if(kindScore(bs[i],others[o])>=score) stolen=true;
    if(stolen) continue;
    var len=label(bs[i]).length;
    if(score>bestScore||(score===bestScore&&len<bestLen)){
      best=bs[i]; bestScore=score; bestLen=len;
    }
  }
  // a36: exact/prefix matches only. A containment-only best
  // (score 50) is a mention in a title/sentence, not a call
  // control; report not-found with the candidate list
  // instead of clicking it (task-list rows, a36).
  if(bestScore<80) best=null;
  if(!best){
    // a37 rescue tier (see strongControl): strict tier found
    // nothing, so accept an exact/prefix/suffix match on an
    // unmistakable small button even inside excluded chrome
    // (nav/aside/list ancestors, right panel). This is what
    // a36 broke on device: not-found:start, empty candidates.
    for(var t=0;t<bs.length;t++){
      if(!strongControl(bs[t])) continue;
      if((kind==='mute'||kind==='unmute')&&isOutputMute(bs[t]))
        continue;  // a39

      var ts=kindScore(bs[t],kind);
      if(ts<80) continue;
      // A plain link needs an exact name: task rows are
      // links, call controls labelled exactly are not rows.
      if((bs[t].tagName||'')==='A'&&
         !(bs[t].getAttribute&&
           bs[t].getAttribute('role')==='button')&&ts<100)
        continue;
      var tstolen=false;
      for(var u=0;u<others.length;u++)
        if(kindScore(bs[t],others[u])>=ts) tstolen=true;
      if(tstolen) continue;
      var tlen=label(bs[t]).length;
      if(ts>bestScore||(ts===bestScore&&tlen<bestLen)){
        best=bs[t]; bestScore=ts; bestLen=tlen;
      }
    }
    if(bestScore<80) best=null;
  }
  if(!best&&kind==='unmute'){
    // Single toggle button whose label never changes ("Mute
    // microphone" + aria-pressed=true while muted): it is the
    // unmute control even though no unmute pattern matches.
    for(var j=0;j<bs.length;j++){
      if(!controlLike(bs[j])) continue;
      if(isOutputMute(bs[j])) continue;  // a39
      if(kindScore(bs[j],'mute')<80||
         kindScore(bs[j],'unmute')>=80)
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
  // Diagnostics: what the probe can actually see, so a
  // control that is not being found can be identified from
  // the log instead of guessed at. Labels only, capped.
  // a37: also list pattern-matching elements that were
  // REJECTED, with the reason -- the a36 failure was an
  // empty list, which said nothing. If nothing matches at
  // all, sample labelled buttons with their reject reason.
  var out=[],bs=buttons(),sample=[];
  for(var i=0;i<bs.length&&out.length<24;i++){
    var l=label(bs[i]).slice(0,40);
    if(!l) continue;
    var reason=controlRejectReason(bs[i]);
    if(!reason||strongControl(bs[i])){
      out.push(l+' <'+describeEl(bs[i])+'>');
      continue;
    }
    var kinds=['start','end','mute','unmute'],hit='';
    for(var k=0;k<kinds.length;k++){
      var sc=kindScore(bs[i],kinds[k]);
      if(sc>0) hit+=kinds[k]+':'+sc+' ';
    }
    if(hit)
      out.push(l+' <'+describeEl(bs[i])+
        ' rejected:'+reason+' '+hit.trim()+'>');
    else if(sample.length<8)
      sample.push(l+' <'+describeEl(bs[i])+
        ' rejected:'+reason+'>');
  }
  if(!out.length) out=sample;
  return out.join(' | ').slice(0,1600);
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
    // a48: Japanese call labels ("<name>と通話" etc.) --
    // the English-only patterns never matched a Japanese
    // page, so the name stayed MUSE there.
    var jm=l.match(/^(.{1,24}?)(?:と通話|と話す|に話しかける|と会話)$/);
    if(jm){
      var jname=cleanName(jm[1]);
      if(jname) return [jname,'talk-to'];
    }
  }
  var title=(document.title||'').replace(/\s+/g,' ').trim();
  // a49: chat page title "<chat> -- <name> (<Name>)" (the
  // observed form is a Japanese/English "chat" word, an em
  // dash, then the Muse's name, optionally followed by a
  // parenthesised romanisation). The tail is the name; the
  // parenthesised part is dropped so the display name is
  // the part before it. Before a49 only "<name> | Muse"
  // style titles matched, so this form was always rejected
  // and the name stayed MUSE.
  var cm=title.match(/^(?:チャット|chat)\s*[—–\-:|]\s*(.+)$/i);
  if(cm){
    var cand=cm[1]
      .replace(/\s*[|:—–-]\s*(muse|meta ai)$/i,'')
      .replace(/\s*[(（][^()（）]*[)）]\s*$/,'');
    cand=cleanName(cand);
    if(cand&&cand.length<=32) return [cand,'title'];
    // The chat-title form matched but the tail is not a
    // name (e.g. just the product name): do not fall
    // through, or the generic separator rule below would
    // adopt the "chat" word itself as the name.
    return ['',''];
  }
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
function imgUrlOf(el){
  if(!el) return '';
  if(el.tagName==='IMG') return el.currentSrc||el.src||'';
  if(el.tagName==='VIDEO') return el.poster||'';
  var im=el.querySelector?el.querySelector('img'):null;
  if(im&&(im.currentSrc||im.src)) return im.currentSrc||im.src;
  var vd=el.querySelector?el.querySelector('video'):null;
  if(vd&&vd.poster) return vd.poster;
  // Inline background only: the probe avoids
  // computed-style reads (a9 guard). A computed
  // background is picked up by the element-capture
  // fetch instead, which runs rarely.
  try{
    var bg=(el.style&&el.style.backgroundImage)||'';
    var m=bg.match(/url\(["']?([^"')]+)["']?\)/);
    if(m) return new URL(m[1],location.href).href;
  }catch(e){}
  return '';
}
function avatarCandidateScan(){
  // a24: find the connected Muse's avatar image on the page.
  // Every Muse's design differs, so this only locates the
  // picture the page itself shows; the pixels are fetched
  // verbatim by buildBrowserAvatarFetchJs. Conservative like
  // museName(): a wrong picture (site logo, the user's own
  // avatar, a banner) is worse than the generic mark, so a
  // heuristic candidate needs avatar-ish hints, not just a
  // square shape. Returns [url, source, diag]; the URL is
  // never logged in full (it may be signed).
  if(!SEL.detectAvatar) return ['','','off'];
  if(SEL.avatar){
    try{
      var sel=document.querySelector(SEL.avatar);
      var su=imgUrlOf(sel);
      if(su) return [su,'selector','selector'];
      return ['','','selector-empty'];
    }catch(e){ return ['','','selector-error']; }
  }
  var best='',bestScore=0,bestSrc='',bestDefault=0;
  function consider(url,score,src,defHint){
    if(url&&score>bestScore){
      best=url;bestScore=score;bestSrc=src;
      bestDefault=defHint?1:0;
    }
  }
  // b3: default/placeholder picture hints (class/alt/URL
  // words only, design-agnostic). A hinted candidate is
  // penalised so a real avatar elsewhere wins, and the
  // source is tagged +default-hint so the app keeps
  // re-fetching instead of fixing/caching it.
  function defaultHint(h){
    return /(default|placeholder|generic|fallback|silhouette|anonymous|no[-_ ]?avatar|empty[-_ ]?avatar|unknown[-_ ]?user)/.test(h);
  }
  // a49 diagnostics: why candidates were rejected / scored
  // low, counts and shapes only -- never alt/class text or
  // URLs. The a48 diag ("imgs=6 best=0") could not tell a
  // page with no avatar element from one whose avatar was
  // filtered out, which is exactly the distinction needed.
  var tagDiag='tagged=0',imgDiag=[];
  var tagNoUrlScore=0,tagNoUrlSrc='',tagNoUrlDef=0;
  // Elements explicitly classed as avatar/profile pictures
  // (often a div with a background image, not an <img>).
  try{
    var tagged=document.querySelectorAll(
      '[class*="avatar" i],[class*="profile-pic" i],'+
      '[class*="profilepic" i],[data-testid*="avatar" i]');
    var tagRej={hidden:0,size:0,ratio:0,nourl:0},tagOk=0;
    for(var t=0;t<tagged.length&&t<40;t++){
      var te=tagged[t];
      if(!te.getClientRects||!te.getClientRects().length){
        tagRej.hidden++; continue;
      }
      var tr=te.getBoundingClientRect();
      if(tr.width<20||tr.width>420||tr.height<20){
        tagRej.size++; continue;
      }
      var ratio=tr.width/Math.max(1,tr.height);
      if(ratio<0.6||ratio>1.67){ tagRej.ratio++; continue; }
      var tu=imgUrlOf(te);
      // b2: prefer the close-up (face) rendering over a
      // full-body one. On device the adopted avatar was a
      // full-body figure, hard to read at icon size, while
      // a close-up sits above the task-detail list. Shape
      // and place are the tells, design-agnostic: a
      // square-ish, moderately sized element in the upper
      // part of the page (the header above that list) beats
      // a tall full-body figure; a lone tall candidate
      // still passes as the fallback.
      var tscore=70,tsrc='tagged';
      if(ratio>=0.85&&ratio<=1.18){ tscore+=25; tsrc='tagged-closeup'; }
      else if(ratio>=0.7&&ratio<=1.4) tscore+=10;
      else if(ratio<0.7) tscore-=20;  // tall: full body
      else tscore-=10;
      if(tr.width>=36&&tr.width<=180) tscore+=15;
      else if(tr.width<=300) tscore+=5;
      else tscore-=10;
      var vh=window.innerHeight||0,vw=window.innerWidth||0;
      if(vh&&tr.top<vh*0.35){ tscore+=10; if(tsrc==='tagged-closeup') tsrc='tagged-closeup-top'; }
      if(vw&&tr.left>vw*0.55) tscore+=5;
      var thints=((te.className||'')+' '+(te.id||'')+' '+
        (te.getAttribute&&te.getAttribute('data-testid')||'')+
        ' '+(te.getAttribute&&te.getAttribute('aria-label')||'')+
        ' '+tu).toLowerCase();
      var tdef=defaultHint(thints);
      if(tdef){ tscore-=35; tsrc+='+default-hint'; }
      if(tu){ tagOk++; consider(tu,tscore,tsrc,tdef); }
      else{
        // No URL (canvas/video/svg/computed background the
        // read missed): remember the best such element so
        // the fetch can capture the element itself instead
        // of giving up (standalone log: tagged=6 nourl=5,
        // avatar only arrived via a call frame).
        tagRej.nourl++;
        if(tscore>tagNoUrlScore){
          tagNoUrlScore=tscore;
          tagNoUrlSrc=tsrc+'-element';
          tagNoUrlDef=tdef?1:0;
        }
      }
    }
    tagDiag='tagged='+tagged.length+' ok='+tagOk+
      ' rej[hidden='+tagRej.hidden+' size='+tagRej.size+
      ' ratio='+tagRej.ratio+' nourl='+tagRej.nourl+']';
  }catch(e){}
  var imgs=document.images||[];
  var imgSkip={nosrc:0,hidden:0,small:0};
  for(var i=0;i<imgs.length&&i<120;i++){
    var im=imgs[i];
    var src=im.currentSrc||im.src||'';
    if(!src){ imgSkip.nosrc++; continue; }
    if(!im.getClientRects||!im.getClientRects().length){
      imgSkip.hidden++; continue;
    }
    var r=im.getBoundingClientRect();
    if(r.width<20||r.height<20){ imgSkip.small++; continue; }
    var hints=((im.alt||'')+' '+
      (im.getAttribute&&im.getAttribute('aria-label')||'')+' '+
      (im.title||'')+' '+(im.className||'')+' '+(im.id||'')+' '+
      src).toLowerCase();
    var score=0,src2='img',why=[],identity=0;
    if(hints.indexOf('avatar')>=0){ score+=60; why.push('+avatar'); identity=1; }
    if(hints.indexOf('profile')>=0){ score+=35; why.push('+profile'); identity=1; }
    if(hints.indexOf('portrait')>=0||hints.indexOf('headshot')>=0){
      score+=30; why.push('+portrait'); identity=1;
    }
    if(hints.indexOf('muse')>=0||hints.indexOf('assistant')>=0){
      score+=20; why.push('+muse');
    }
    if(hints.indexOf('logo')>=0||hints.indexOf('favicon')>=0||
       hints.indexOf('icon')>=0){ score-=60; why.push('-logo/icon'); }
    if(hints.indexOf('banner')>=0||hints.indexOf('cover')>=0||
       hints.indexOf('wallpaper')>=0){
      score-=50; why.push('-banner');
    }
    if(hints.indexOf('emoji')>=0||hints.indexOf('sticker')>=0){
      score-=40; why.push('-emoji');
    }
    var idef=defaultHint(hints);
    if(idef){ score-=35; why.push('-default-hint'); }
    var ar=r.width/Math.max(1,r.height);
    if(ar>=0.75&&ar<=1.34){ score+=20; why.push('+square'); }
    else if(ar>=0.6&&ar<=1.67){ score+=8; why.push('+near-square'); }
    else { score-=25; why.push('-aspect'); }
    // b2: close-up preference (see tagged scoring). The
    // natural aspect separates a face crop from a full-body
    // figure even when CSS displays both square; an upper
    // position matches the close-up above the task list.
    var nar=(im.naturalWidth&&im.naturalHeight)?
      im.naturalWidth/im.naturalHeight:0;
    if(nar&&nar<0.7){ score-=25; why.push('-fullbody'); }
    else if(nar>=0.8&&nar<=1.25){ score+=15; why.push('+closeup'); }
    var vh2=window.innerHeight||0;
    if(vh2&&r.top<vh2*0.35){ score+=10; why.push('+upper'); }
    if(r.width>=28&&r.width<=180){ score+=20; why.push('+size'); }
    else if(r.width<=340){ score+=8; why.push('+big'); }
    else { score-=30; why.push('-huge'); }
    // Ancestors: avatar/profile class, or inside a
    // "talk to <name>" control (that picture is the Muse).
    var node=im.parentElement,depth=0;
    while(node&&depth<5){
      var nh=((node.className||'')+' '+
        (node.getAttribute&&node.getAttribute('aria-label')||''))
        .toLowerCase();
      if(nh.indexOf('avatar')>=0){
        score+=25; why.push('+ancestor-avatar'); identity=1; break;
      }
      if(node.tagName==='BUTTON'||node.tagName==='A'||
         (node.getAttribute&&
          node.getAttribute('role')==='button')){
        var bl=label(node);
        if(/^(talk to|talk with|chat with|call)\s+/.test(bl)){
          score+=55; src2='talk-button'; why.push('+talk-button');
          identity=1;
        }
        break;
      }
      node=node.parentElement; depth++;
    }
    // Round-cropped pictures are usually avatars. Inline
    // style / class hints only (no computed-style reads, a9).
    var br=parseFloat(im.style&&im.style.borderRadius)||0;
    if(br>=r.width*0.4||hints.indexOf('rounded-full')>=0||
       hints.indexOf('circle')>=0){
      score+=15; why.push('+round');
      // A round-cropped Muse picture is identity enough.
      if(hints.indexOf('muse')>=0||
         hints.indexOf('assistant')>=0) identity=1;
    }
    // Shape/position/size alone must not adopt a generic
    // image as the avatar: on device a 40x40 default
    // picture scored 85 from +muse/+square/+closeup/
    // +upper/+size with no avatar/profile/talk hint at
    // all. Without an identity hint, cap below the
    // adoption line; the tagged scan / live frame /
    // cache cover the real avatar meanwhile.
    if(!identity&&score>65){ score=65; why.push('-no-identity'); }
    // Per-image diag (a49): shape, alt/class presence (not
    // their text), score and the reasons behind it. Only
    // the first few are kept; the diag is length-capped.
    if(imgDiag.length<6)
      imgDiag.push(Math.round(r.width)+'x'+Math.round(r.height)+
        ' alt='+((im.alt||'').trim()?1:0)+
        ' cls='+((im.className||'').trim()?1:0)+
        ' score='+score+
        (why.length?' why='+why.join(','):' why=none'));
    consider(src,score,
             idef?src2+'+default-hint':src2,idef);
  }
  var diag=('imgs='+imgs.length+' best='+bestScore+
    ' defaultHint='+bestDefault+' '+tagDiag+
    ' skip[nosrc='+imgSkip.nosrc+' hidden='+imgSkip.hidden+
    ' small='+imgSkip.small+']'+
    (imgDiag.length?' img['+imgDiag.join('; ')+']':''))
    .slice(0,600);
  if(bestScore>=70) return [best,bestSrc,diag];
  // Element capture fallback: a well-scored avatar-tagged
  // element without a URL is captured directly by the
  // fetch script (canvas/video/img/svg child, or computed
  // background), so no call is needed to get the icon.
  if(tagNoUrlScore>=70)
    return ['element:tagged-nourl',tagNoUrlSrc,
            diag+' elementCapture='+tagNoUrlScore];
  return ['','',diag];
}

function avatarCandidate(){
  // a31: cache the scan on window. The heuristic walk reads
  // layout (getBoundingClientRect) for up to ~160 elements;
  // running it on every 1 s state poll can jank the page (and
  // the call UI on it) for a picture that rarely changes.
  // A found candidate is reused for 15 s, a miss retried
  // after 5 s; navigation clears the cache with the document.
  try{
    var c=window.__museVoiceAvatarCache;
    var now=Date.now();
    if(c&&now-c.t<(c.v[0]?15000:5000)) return c.v;
    var v=avatarCandidateScan();
    window.__museVoiceAvatarCache={t:now,v:v};
    return v;
  }catch(e){ return ['','','scan-error']; }
}
function chatRoleInfo(el,text){
  // a46: who said this message? Until a45 this only looked
  // for user/assistant words in class/data/aria hints, and
  // the real page apparently carries none of those on its
  // message elements: every role came back unknown, and the
  // renderer drew unknown as Muse, so the user's own voice
  // turns showed up in Muse's colour with Muse's label.
  // Now score several independent signals and report which
  // ones fired (counts only, never message text):
  //   explicit  data-role/data-author/... attribute values
  //   speaker   "You said:"-style labels / aria-labels
  //   hint      user/assistant words in class/id/testid
  //   align     right-align utility classes (justify-end,
  //             ml-auto, text-right, row-reverse, ...)
  //   geometry  a narrow bubble hugging the right edge of
  //             its column is the user's; left is Muse's
  //   bubble    filled rounded background (user bubbles are
  //             usually filled, Muse replies usually plain)
  // Geometry/background are read from the narrowest
  // descendant that still carries most of the text, because
  // the candidate is often a full-width row wrapper around
  // a right-aligned bubble.
  var u=0,m=0,whyU=[],whyM=[];
  function addU(n,w){ u+=n; if(whyU.indexOf(w)<0) whyU.push(w); }
  function addM(n,w){ m+=n; if(whyM.indexOf(w)<0) whyM.push(w); }
  var node=el,depth=0;
  while(node&&depth<6){
    var ga=function(k){
      return node.getAttribute?
        (node.getAttribute(k)||'').toLowerCase():''; };
    var explicit=[ga('data-role'),ga('data-author'),
      ga('data-sender'),ga('data-from'),
      ga('data-message-author-role'),ga('data-speaker')];
    for(var i=0;i<explicit.length;i++){
      var v=explicit[i].trim();
      if(/^(user|human|you|me|self|own|outgoing)$/.test(v))
        addU(100,'explicit');
      else if(/^(assistant|muse|ai|bot|model|incoming)$/.test(v))
        addM(100,'explicit');
    }
    var h=((node.className||'')+' '+(node.id||'')+' '+
      ga('data-testid')+' '+ga('aria-label')).toLowerCase();
    // Alignment utilities first; strip them so "self-end"
    // does not also count as a "self" speaker hint.
    if(/(^|[^a-z])(justify-end|items-end|self-end|ml-auto|text-right|float-right|flex-row-reverse|row-reverse)([^a-z]|$)/.test(h))
      addU(45,'align');
    else if(/(^|[^a-z])(justify-start|items-start|self-start|mr-auto|text-left|float-left)([^a-z]|$)/.test(h))
      addM(20,'align');
    var hh=h.replace(/self-(end|start)/g,' ')
            .replace(/items-(end|start)/g,' ');
    if(/(^|[^a-z])(user|human|outgoing|sender|prompt|question)([^a-z]|$)/.test(hh))
      addU(60,'hint');
    if(/(^|[^a-z])(assistant|muse|incoming|response|answer)([^a-z]|$)/.test(hh))
      addM(60,'hint');
    node=node.parentElement; depth++;
  }
  // Speaker labels: visible prefix or a short aria-label on
  // the element / a descendant (screen-reader "You said:").
  var t=(text||'').toLowerCase();
  // b2: 自分 is the page's own label for the user's turns
  // (on-device report: bubbles still showed 自分： because
  // this list and chatTextOf's strip list both missed it).
  if(/^(you|user|あなた|ユーザー|自分)\s*(said|の発言)?\s*[:：]/.test(t))
    addU(90,'speaker');
  else if(/^(muse|assistant|ai)\s*(said|の発言)?\s*[:：]/.test(t))
    addM(90,'speaker');
  try{
    var labelled=el.querySelectorAll?el.querySelectorAll(
      '[aria-label]'):[];
    for(var j=0;j<labelled.length&&j<12;j++){
      var al=(labelled[j].getAttribute('aria-label')||'')
        .toLowerCase().trim();
      if(al.length>40) continue;
      if(/^(you|user|あなた|ユーザー|自分)\b/.test(al)) addU(70,'speaker');
      else if(/^(muse|assistant)\b/.test(al)) addM(70,'speaker');
    }
  }catch(e){}
  // Geometry + background of the bubble itself.
  var align=0,widthRatio=1;
  try{
    var rect=el.getBoundingClientRect();
    var bubble=el,brect=rect;
    var kids=el.querySelectorAll?el.querySelectorAll('*'):[];
    for(var k=0;k<kids.length&&k<60;k++){
      var kid=kids[k];
      if(!kid.getClientRects||!kid.getClientRects().length)
        continue;
      var kt=(kid.textContent||'').replace(/\s+/g,' ').trim();
      if(kt.length<Math.max(1,text.length*0.7)) continue;
      var kr=kid.getBoundingClientRect();
      if(kr.width>40&&kr.width<brect.width*0.98){
        bubble=kid; brect=kr;
      }
    }
    var cont=null,anc=el.parentElement,ad=0;
    while(anc&&ad<6){
      var ar=anc.getBoundingClientRect();
      if(ar.width>=brect.width*1.12&&
         ar.width<=(window.innerWidth||ar.width)+4){
        cont=ar; break;
      }
      anc=anc.parentElement; ad++;
    }
    if(cont&&cont.width>0){
      var leftGap=brect.left-cont.left;
      var rightGap=cont.right-brect.right;
      align=(leftGap-rightGap)/cont.width;
      widthRatio=brect.width/cont.width;
      if(widthRatio<0.9&&align>0.10) addU(55,'geometry');
      else if(widthRatio<0.9&&align<-0.10) addM(35,'geometry');
    }
    if(window.getComputedStyle){
      var cs=window.getComputedStyle(bubble);
      if(cs){
        if(cs.textAlign==='right'||cs.textAlign==='end')
          addU(30,'align');
        var bg=cs.backgroundColor||'';
        var alpha=1,am=bg.match(/rgba?\(([^)]+)\)/);
        if(am){
          var parts=am[1].split(',');
          if(parts.length>3) alpha=parseFloat(parts[3]);
        }
        var radius=parseFloat(cs.borderTopLeftRadius)||0;
        if(alpha>0.05&&bg!=='transparent'&&radius>=6&&
           widthRatio<0.97)
          addU(18,'bubble');
      }
    }
  }catch(e){}
  var role='',why='';
  if(u>=35&&u-m>=25){ role='user'; why=whyU.join('+'); }
  else if(m>=35&&m-u>=25){ role='muse'; why=whyM.join('+'); }
  return {role:role,why:why,align:align,widthRatio:widthRatio,
          u:u,m:m};
}
function chatTextOf(el){
  var t=(el.textContent||'').replace(/\s+/g,' ').trim();
  // Drop a speaker prefix the role probe already used, so
  // the bubble does not repeat "You said:" as its text.
  t=t.replace(/^(you|user|muse|assistant|ai|あなた|ユーザー|自分)\s*(said|の発言)?\s*[:：]\s*/i,'');
  return t;
}
function chatMessages(){
  // a25: transcript tail for the chat-log popup. The Muse web
  // DOM is not an API, so this is heuristic and conservative:
  // message-ish elements only, visible, plausible length, not
  // inside nav/header/aside/buttons, nested duplicates dropped
  // (outermost wins), last 16 kept. b5: exact repeats are
  // kept (the same short reply twice is two turns; the
  // host's sequence alignment matches them by count), and
  // a long single message is truncated, not skipped.
  // Returns [messages, source, roleDiag]; empty means "no
  // readable transcript" and the shell falls back to the live
  // caption. Only called while a call UI is up; login wait
  // never scans.
  if(!SEL.detectChat) return [[],'off',''];
  function collect(roots,source){
    var out=[];
    for(var i=0;i<roots.length;i++){
      var el=roots[i];
      if(!el||!el.getClientRects||!el.getClientRects().length)
        continue;
      if(el.closest&&el.closest('nav,header,aside,button,a,form'))
        continue;
      var raw=(el.textContent||'').replace(/\s+/g,' ').trim();
      if(raw.length<1) continue;
      // b5: over-long text used to be skipped outright, so
      // a long reply never reached the log. A container
      // wrapping other message elements is still skipped
      // (its children are collected on their own); a long
      // single message is kept and truncated below.
      if(raw.length>1500&&el.querySelector&&el.querySelector(
        '[data-testid*="message" i],[class*="message" i],' +
        '[role="article"],[data-role],[data-author],' +
        '[data-message-author-role],[data-sender]'))
        continue;
      var t=chatTextOf(el);
      if(!t) continue;
      var info=chatRoleInfo(el,raw);
      out.push({role:info.role,text:t.slice(0,1500),
                _why:info.why,_align:info.align,
                _width:info.widthRatio});
    }
    // a46 fallback for still-unknown roles, so a page with
    // no usable hints does not render everything as Muse:
    // (1) relative alignment, (2) a message sandwiched
    // between two of the same known role is the other side
    // of the conversation. Anything left stays unknown and
    // renders neutrally (see chat_log.cpp).
    for(var a=0;a<out.length;a++){
      if(out[a].role) continue;
      if(out[a]._align>0.08&&out[a]._width<0.95){
        out[a].role='user'; out[a]._why='sequence-align';
      }else if(out[a]._align<-0.08&&out[a]._width<0.9){
        out[a].role='muse'; out[a]._why='sequence-align';
      }
    }
    for(var b=1;b+1<out.length;b++){
      if(out[b].role) continue;
      var prev=out[b-1].role,next=out[b+1].role;
      if(prev&&prev===next){
        out[b].role=prev==='user'?'muse':'user';
        out[b]._why='sequence';
      }
    }
    out=out.slice(-16);
    // Role breakdown for the log: counts + which signals
    // fired. No message text, ever.
    var counts={user:0,muse:0,unknown:0},whys={};
    for(var c=0;c<out.length;c++){
      counts[out[c].role||'unknown']++;
      var ws=(out[c]._why||'none').split('+');
      for(var d=0;d<ws.length;d++)
        whys[ws[d]]=(whys[ws[d]]||0)+1;
      delete out[c]._why; delete out[c]._align;
      delete out[c]._width;
    }
    var whyParts=[];
    for(var key in whys) whyParts.push(key+':'+whys[key]);
    var diag=out.length?
      'roles u='+counts.user+' m='+counts.muse+
      ' ?='+counts.unknown+
      (whyParts.length?' ['+whyParts.join(',')+']':''):'';
    return [out,out.length?source:'',diag];
  }
  if(SEL.chat){
    try{
      var root=document.querySelector(SEL.chat);
      if(root){
        var kids=root.querySelectorAll(
          '[data-testid*="message" i],[class*="message" i],' +
          '[role="article"],[data-role],[data-author],' +
          '[data-message-author-role],[data-sender]');
        var r=collect(kids.length?Array.prototype.slice.call(kids)
                                 :[root],'selector');
        if(r[0].length) return r;
      }
      return [[],'selector-empty',''];
    }catch(e){ return [[],'selector-error','']; }
  }
  var cands=Array.prototype.slice.call(document.querySelectorAll(
    '[data-testid*="message" i],[data-testid*="chat" i],' +
    '[data-testid*="turn" i],[class*="message" i],' +
    '[class*="chat-bubble" i],[class*="bubble" i],' +
    '[class*="chat-turn" i],[class*="message-row" i],' +
    '[role="article"],[role="log"] > *,' +
    '[data-role="user"],[data-role="assistant"],' +
    '[data-message-author-role],[data-sender]'));
  // a31: cap before the O(n^2) outermost filter below. A
  // long transcript page can carry hundreds of message-class
  // elements; only the tail is ever shown (last 16).
  if(cands.length>120) cands=cands.slice(-120);
  // Outermost candidate wins: drop any element contained in
  // another candidate (markdown children etc.).
  var outer=cands.filter(function(el){
    for(var i=0;i<cands.length;i++)
      if(cands[i]!==el&&cands[i].contains&&cands[i].contains(el))
        return false;
    return true;
  });
  return collect(outer,'dom');
}

function installAudioHook(){
  // a38: track AudioContexts the page creates, so a suspended
  // context (autoplay policy: the call is started by a
  // synthetic click from the controller, which the page may
  // not count as a user gesture) can be seen in the log and
  // resumed while a call is up. Installed from the probe,
  // i.e. after sign-in (login wait never runs this) and
  // before the user starts a call. The wrapper preserves the
  // prototype, so instanceof keeps working.
  try{
    if(window.__museVoiceAudioHook) return;
    window.__museVoiceAudioHook=1;
    window.__museVoiceAudioContexts=[];
    ['AudioContext','webkitAudioContext'].forEach(function(name){
      var Orig=window[name];
      if(!Orig||Orig.__museVoiceWrapped) return;
      function Wrapped(){
        var ctx=new (Function.prototype.bind.apply(Orig,
          [null].concat(Array.prototype.slice.call(arguments))))();
        try{ window.__museVoiceAudioContexts.push(ctx); }catch(e){}
        return ctx;
      }
      Wrapped.prototype=Orig.prototype;
      Wrapped.__museVoiceWrapped=1;
      try{ window[name]=Wrapped; }catch(e){}
    });
  }catch(e){}
}
function audioDiag(inCall){
  // a38: why is the Muse's voice not audible? Report the
  // page-side output state (media elements + AudioContexts)
  // and, while a call is up, repair the two silent states we
  // can: a muted / volume-0 media element and a suspended
  // AudioContext. Playing-but-unheard then points at the OS
  // output device routing, which the page cannot change.
  try{
    installAudioHook();
    var parts=[];
    var els=document.querySelectorAll('audio,video');
    // b2: call-audio volume from the Call tab (0..1). Only
    // call media is touched: <audio> elements and stream
    // (srcObject) elements, which is what carries the voice
    // (a39). Plain <video> (avatar animation etc.) is left
    // alone. At 0% the element volume is 0 and the a38
    // unmute repair must not fight the user's silence; the
    // output-mute button repair is likewise skipped by the
    // worker at 0%.
    var vol=(typeof SEL.volume==='number')?SEL.volume:1;
    for(var i=0;i<els.length&&i<8;i++){
      var el=els[i],fixed='';
      var callMedia=el.tagName==='AUDIO'||!!el.srcObject;
      if(callMedia&&Math.abs((el.volume||0)-vol)>0.001){
        try{ el.volume=vol; fixed+='+vol'; }catch(e){}
      }
      if(inCall&&vol>0&&(el.muted||el.volume===0)){
        el.muted=false;
        if(el.volume===0) el.volume=vol;
        fixed+='+unmuted';
      }
      var extra='';
      try{
        // a39: a WebRTC voice stream rides a <video srcObject>
        // (a38 log: video/stream/playing, no <audio> at all).
        // Report its audio tracks so a disabled/ended/muted
        // track is distinguishable from a healthy one, and
        // restart a paused stream element while in a call.
        if(el.srcObject&&el.srcObject.getAudioTracks){
          var tr=el.srcObject.getAudioTracks(),ts=[];
          for(var k=0;k<tr.length;k++)
            ts.push((tr[k].enabled?'on':'off')+'/'+
              (tr[k].muted?'muted':'live')+'/'+
              tr[k].readyState);
          extra='/tracks='+tr.length+
            (ts.length?'('+ts.join(',')+')':'');
          if(inCall&&el.paused&&el.play){
            try{ el.play(); fixed+='+play'; }catch(e){}
          }
        }
        extra+='/t='+Math.round(el.currentTime||0)+
          '/rs='+(el.readyState||0);
        if(el.sinkId) extra+='/sink=set';
      }catch(e){}
      parts.push((el.tagName||'?').toLowerCase()+
        (el.srcObject?'/stream':'')+
        (el.paused?'/paused':'/playing')+
        (el.muted?'/muted':'')+
        '/vol='+Math.round((el.volume||0)*100)+extra+fixed);
    }
    var ctxs=window.__museVoiceAudioContexts||[],cparts=[];
    for(var j=0;j<ctxs.length&&j<4;j++){
      var ctx=ctxs[j],resumed='';
      if(inCall&&ctx.state==='suspended'&&ctx.resume){
        try{ ctx.resume(); resumed='+resume'; }catch(e){}
      }
      cparts.push(ctx.state+resumed);
    }
    var frames=0;
    try{ frames=document.querySelectorAll('iframe').length; }
    catch(e){}
    return 'media='+els.length+
      (parts.length?'['+parts.join(';')+']':'')+
      ' ctx='+ctxs.length+
      (cparts.length?'['+cparts.join(';')+']':'')+
      ' frames='+frames;
  }catch(e){ return 'audio-diag-error'; }
}
function pageError(start,end,mute,unmute){
  // a44: an error page instead of the app (the a43 startup
  // log: navigation HTTP 503, script timeouts, then a page
  // reading with no buttons at all that was taken as
  // "usable", so nothing ever retried and the user had to
  // reload by hand). Only flag it when no call controls
  // exist at all, so a chat merely mentioning a timeout can
  // never trigger a reload. Returns a code, never page text.
  if(start||end||mute||unmute) return '';
  try{
    var title=(document.title||'').toLowerCase();
    var body='';
    if(document.body&&document.body.textContent)
      body=document.body.textContent.slice(0,3000).toLowerCase();
    var hay=title+'\n'+body;
    if(/timed out|timeout|took too long to respond|err_timed_out|err_connection_timed_out|タイムアウト|応答に時間がかかりすぎ/.test(hay))
      return 'timed-out';
    if(/\b503\b|service unavailable|bad gateway|\b502\b|\b504\b/.test(hay))
      return 'http-error';
    // A near-empty page with an error-ish title/body and no
    // controls is not the app either.
    if(body.length<2000&&
       /something went wrong|an error occurred|エラーが発生/.test(hay))
      return 'page-error';
  }catch(e){}
  return '';
}
function thinkingInfo(){
  // a48: positive evidence that Muse is typing /
  // generating, for the panel's "thinking" line. Before
  // a48 an open call alone counted as thinking, so the
  // panel said so even while nothing was being prepared;
  // now no evidence means standby. Signals, strongest
  // first; returns [bool, signal-name] (never page text):
  //   selector   browser_thinking_selector matches visible
  //   stop       a "stop generating" style control
  //   aria-busy  a visible aria-busy=true region
  //   status     role=status/progressbar with typing text
  //   class      typing/thinking/generating class/testid
  //   text       a small element saying 考え中/入力中/...
  // Chat message bodies are excluded (a message merely
  // mentioning 入力中 must not count): candidates must be
  // small, and text matches must be nearly the whole text.
  try{
    function vis(el){
      if(!el||!el.getClientRects||!el.getClientRects().length)
        return false;
      var r=el.getBoundingClientRect();
      return r.width>0&&r.height>0&&r.width<=900&&r.height<=300;
    }
    if(SEL.thinking){
      var sel=document.querySelector(SEL.thinking);
      if(vis(sel)) return [true,'selector'];
      return [false,'selector-empty'];
    }
    var bs=buttons();
    for(var i=0;i<bs.length;i++){
      var l=label(bs[i]);
      if(/^(stop generating|stop response|stop|生成を停止|回答を停止|停止)$/.test(l)&&
         /(generat|response|生成|回答)/.test(l))
        return [true,'stop'];
    }
    var busy=document.querySelectorAll('[aria-busy="true"]');
    for(var b=0;b<busy.length&&b<20;b++)
      if(vis(busy[b])) return [true,'aria-busy'];
    var words=/(typing|thinking|generating|考え中|考えています|入力中|生成中|作成中|応答中)/;
    var cand=document.querySelectorAll(
      '[role="status"],[role="progressbar"],'+
      '[class*="typing" i],[class*="thinking" i],'+
      '[class*="generating" i],[data-testid*="typing" i],'+
      '[data-testid*="thinking" i],[data-testid*="generating" i]');
    for(var c=0;c<cand.length&&c<60;c++){
      var el=cand[c];
      if(!vis(el)) continue;
      var hint=((el.className||'')+' '+
        (el.getAttribute&&el.getAttribute('data-testid')||'')+' '+
        (el.getAttribute&&el.getAttribute('aria-label')||''))
        .toLowerCase();
      var txt=(el.textContent||'').replace(/\s+/g,' ').trim();
      if(words.test(hint)) return [true,'class'];
      if(txt.length<=40&&words.test(txt.toLowerCase()))
        return [true,'status'];
    }
    // Small standalone labels ("考え中…" pill etc.).
    var small=document.querySelectorAll(
      'span,div,p,[aria-live]');
    for(var k=0;k<small.length&&k<400;k++){
      var se=small[k];
      if(se.children&&se.children.length>2) continue;
      var st=(se.textContent||'').replace(/\s+/g,' ').trim();
      if(st.length<3||st.length>24) continue;
      if(/^(考え中|考えています|入力中|生成中|作成中|応答中|typing|thinking|generating)[.…]*$/i.test(st)&&vis(se))
        return [true,'text'];
    }
  }catch(e){}
  return [false,''];
}
function state(detail){
  var start=find('start'),end=find('end'),
      mute=find('mute'),unmute=find('unmute');
  // a34: only real call controls count (find() is
  // controlLike-gated now). Before, a chat card mentioning
  // ミュート made this true with no call up, which also
  // armed mute enforcement against that card.
  var inCall=!!(end||mute||unmute);
  var mutedKnown=!!(mute||unmute),muted=!!unmute;
  // A single toggle button keeps the "mute" label and flips
  // aria-pressed instead of becoming an "unmute" button.
  var p=pressed(mute);
  if(p!==null){ mutedKnown=true; muted=p; }
  // a31: name/avatar/chat are best-effort heuristics over a
  // DOM that is not an API. If any of them throws on an
  // unexpected page shape, the core state (inCall/muted) must
  // still be reported -- previously the exception escaped
  // state(), the click promise never settled, and the
  // embedded host waited on the result slot forever.
  var om=null;
  try{ om=outputMuteButton(); }catch(e){}
  var mn=['',''],av=['','','scan-error'],ch=[[],'',''];
  try{ mn=museName(); }catch(e){}
  try{ av=avatarCandidate(); }catch(e){}
  try{ ch=inCall?chatMessages():[[],'','']; }catch(e){}
  var th=[false,''];
  try{ th=thinkingInfo(); }catch(e){}
  return JSON.stringify({
    ok:true,detail:detail||'',loginLikely:false,
    inCall:inCall,mutedKnown:mutedKnown,muted:muted,
    caption:inCall?captionText():'',title:document.title,
    url:location.href,
    startLabel:start?label(start).slice(0,60):'',
    muteLabel:mute?label(mute).slice(0,60):'',
    unmuteLabel:unmute?label(unmute).slice(0,60):'',
    endLabel:end?label(end).slice(0,60):'',
    // a34: always report the candidate list, not only in a
    // call: a not-found:start/end is exactly when the list
    // is needed, and it used to come back empty then.
    buttons:buttonLabels(),
    museName:mn[0],museNameSource:mn[1],
    avatarUrl:av[0],avatarSource:av[1],avatarDiag:av[2],
    chat:ch[0],chatSource:ch[1],chatRoleDiag:ch[2]||'',
    audioDiag:audioDiag(inCall),
    outputMutedKnown:!!om,outputMuted:om?om.muted:false,
    thinking:th[0],thinkingDiag:th[1],
    pageError:pageError(start,end,mute,unmute)});
}
// Login wait: report and get out of the way. Never scan, never
// click, never touch focus while the user signs in.
if(loginForm()){
  return loginState(ACTION==='state'?'login-wait'
                                     :'login-wait:ignored-'+ACTION);
}
if(ACTION==='state') return state('state');
if(ACTION==='state-rescan'){
  // a49: the host saw the page become usable; drop the
  // avatar-scan cache so this poll rescans instead of
  // replaying a miss cached while the page was loading.
  try{ window.__museVoiceAvatarCache=null; }catch(e){}
  return state('state');
}
var target=null;
if(ACTION==='output-unmute'){
  // a39: repair a muted call-audio output (left muted by
  // a38's mic-mute retry, or toggled in the window). Only
  // click when it actually reads muted; never toggle a
  // healthy output off.
  var omb=outputMuteButton();
  if(!omb||!omb.muted) return state('output-ok');
  target=omb.el;
}else if(ACTION==='start'&&(find('end')||find('mute')||find('unmute'))){
  // a47: already in a call; never re-click start.
  return state('already-in-call:start');
}else{
  target=find(ACTION);
}
if(!target) return state('not-found:'+ACTION);
var clickedLabel=label(target).slice(0,60)+
  ' <'+describeEl(target)+'>';
target.click();
// The page updates asynchronously (React): reading state in the
// same tick reports the pre-click mute state, which made the
// worker believe a mute click had not happened (and vice versa).
// Wait briefly, then report the settled state. evaluate() is
// called with awaitPromise, so returning a promise is fine.
return new Promise(function(resolve){
  setTimeout(function(){
    try{ resolve(state('clicked:'+ACTION+':'+clickedLabel)); }
    catch(e){
      resolve(JSON.stringify({ok:false,
        detail:'js-error:'+e,loginLikely:false,inCall:false,
        mutedKnown:false,muted:false,caption:'',
        title:document.title,url:location.href,startLabel:'',muteLabel:'',
        unmuteLabel:'',endLabel:'',buttons:'',museName:'',
        museNameSource:'',avatarUrl:'',avatarSource:'',
        avatarDiag:'',chat:[],chatSource:'',chatRoleDiag:'',audioDiag:'',
        outputMutedKnown:false,outputMuted:false}));
    }
  },ACTION==='start'?900:400);
});
})()
)JS";
    return js;
}

bool browserPageLooksUsable(const BrowserPageState& page) {
    if (!page.pageError.empty()) return false;
    return page.loginLikely || page.inCall ||
           !page.startLabel.empty() || !page.endLabel.empty() ||
           !page.muteLabel.empty() || !page.unmuteLabel.empty() ||
           !page.buttons.empty();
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
    out.startLabel = root["startLabel"].asString();
    out.muteLabel = root["muteLabel"].asString();
    out.unmuteLabel = root["unmuteLabel"].asString();
    out.endLabel = root["endLabel"].asString();
    out.buttons = root["buttons"].asString();
    out.museName = root["museName"].asString();
    out.museNameSource = root["museNameSource"].asString();
    out.avatarUrl = root["avatarUrl"].asString();
    out.avatarSource = root["avatarSource"].asString();
    out.avatarDiag = root["avatarDiag"].asString();
    out.chatSource = root["chatSource"].asString();
    out.chatRoleDiag = root["chatRoleDiag"].asString();
    out.audioDiag = root["audioDiag"].asString();
    out.outputMutedKnown = root["outputMutedKnown"].asBool(false);
    out.outputMuted = root["outputMuted"].asBool(false);
    out.pageError = root["pageError"].asString();
    out.thinking = root["thinking"].asBool(false);
    out.thinkingDiag = root["thinkingDiag"].asString();
    const Json& chat = root["chat"];
    if (chat.isArray()) {
        for (const Json& m : chat.array) {
            if (!m.isObject()) continue;
            ChatMessage msg{m["role"].asString(),
                            m["text"].asString()};
            if (msg.role != "user" && msg.role != "muse")
                msg.role.clear();
            if (!msg.text.empty()) out.chatMessages.push_back(msg);
        }
    }
    return true;
}

std::string buildBrowserAvatarFetchJs(const std::string& url) {
    // a24: decode + rasterize in the page (any format the
    // browser can display), center-crop to 128x128, return raw
    // RGBA as base64. No credentials are read or sent by the
    // app; fetch() runs in the page's own context like the
    // image load the page already did. The URL is embedded via
    // jsonEscape and never logged by the caller.
    std::string js = "(function(){var URL_=" + jsonEscape(url) + ";";
    js += R"JS(
var SIZE=128;
function fail(e){ return JSON.stringify({ok:false,
  error:String(e&&e.message||e).slice(0,80)}); }
function render(source,w,h){
  var side=Math.min(w,h);
  if(!side) throw new Error('empty-image');
  var cv=document.createElement('canvas');
  cv.width=SIZE; cv.height=SIZE;
  var ctx=cv.getContext('2d');
  ctx.drawImage(source,(w-side)/2,(h-side)/2,side,side,
                0,0,SIZE,SIZE);
  // Throws on a CORS-tainted canvas: reported, not hidden.
  var data=ctx.getImageData(0,0,SIZE,SIZE).data;
  var bin='';
  for(var i=0;i<data.length;i+=8192)
    bin+=String.fromCharCode.apply(null,
      data.subarray(i,Math.min(i+8192,data.length)));
  return JSON.stringify({ok:true,w:SIZE,h:SIZE,rgba:btoa(bin)});
}
function viaFetch(){
  return fetch(URL_,{credentials:'include'}).then(function(r){
    if(!r.ok) throw new Error('http-'+r.status);
    return r.blob();
  }).then(function(b){
    if(window.createImageBitmap)
      return createImageBitmap(b).then(function(bm){
        return render(bm,bm.width,bm.height);
      });
    return viaImg(URL.createObjectURL(b),false);
  });
}
function viaImg(src,cors){
  return new Promise(function(resolve,reject){
    var im=new Image();
    if(cors) im.crossOrigin='anonymous';
    im.onload=function(){
      try{ resolve(render(im,im.naturalWidth,im.naturalHeight)); }
      catch(e){ reject(e); }
    };
    im.onerror=function(){ reject(new Error('img-load-failed')); };
    im.src=src;
  });
}
function viaElement(){
  // b2: the same image file is often shown twice -- full
  // body in one place, close-up (CSS-cropped) above the
  // task-detail list. Fetching the URL alone always yields
  // the full figure, so when a page element displays this
  // URL, render THAT element's visible crop instead:
  // object-fit/object-position decide which part of the
  // natural image is on screen. Prefer the close-up-shaped
  // element (square, upper page) when several match.
  var imgs=document.images||[],best=null,bestScore=-1e9;
  for(var i=0;i<imgs.length;i++){
    var im=imgs[i];
    if((im.currentSrc||im.src||'')!==URL_) continue;
    if(!im.naturalWidth||!im.getClientRects||
       !im.getClientRects().length) continue;
    var r=im.getBoundingClientRect();
    if(r.width<20||r.height<20) continue;
    var ratio=r.width/Math.max(1,r.height),sc=0;
    if(ratio>=0.85&&ratio<=1.18) sc+=25;
    else if(ratio<0.7) sc-=20;
    if(r.width>=36&&r.width<=180) sc+=15;
    var vh=window.innerHeight||0;
    if(vh&&r.top<vh*0.35) sc+=10;
    if(sc>bestScore){ bestScore=sc; best=im; }
  }
  if(!best) return null;
  var W=best.naturalWidth,H=best.naturalHeight;
  var rect=best.getBoundingClientRect();
  var fit='fill',pos='50% 50%';
  try{
    var cs=window.getComputedStyle(best);
    if(cs){ fit=cs.objectFit||fit; pos=cs.objectPosition||pos; }
  }catch(e){}
  if(fit==='fill'){
    // Displayed squished into the element box: match it.
    var cv0=document.createElement('canvas');
    cv0.width=SIZE; cv0.height=SIZE;
    var cx0=cv0.getContext('2d');
    cx0.drawImage(best,0,0,W,H,0,0,SIZE,SIZE);
    return encode(cv0);
  }
  var sx=0,sy=0,sw=W,sh=H;
  if(fit==='cover'&&rect.width>0&&rect.height>0){
    var scale=Math.max(rect.width/W,rect.height/H);
    sw=rect.width/scale; sh=rect.height/scale;
    var parts=String(pos).split(/\s+/);
    var fx=posFrac(parts[0],0.5),fy=posFrac(parts[1],0.5);
    sx=(W-sw)*fx; sy=(H-sh)*fy;
  }
  var side=Math.min(sw,sh);
  var cv=document.createElement('canvas');
  cv.width=SIZE; cv.height=SIZE;
  var ctx=cv.getContext('2d');
  ctx.drawImage(best,sx+(sw-side)/2,sy+(sh-side)/2,side,side,
                0,0,SIZE,SIZE);
  return encode(cv);
}
function posFrac(t,dflt){
  if(!t) return dflt;
  t=String(t).toLowerCase();
  if(t==='left'||t==='top') return 0;
  if(t==='right'||t==='bottom') return 1;
  if(t==='center') return 0.5;
  var v=parseFloat(t);
  if(isNaN(v)) return dflt;
  return Math.max(0,Math.min(1,v/100));
}
function encode(cv,method){
  var data=cv.getContext('2d')
    .getImageData(0,0,SIZE,SIZE).data;
  var bin='';
  for(var i=0;i<data.length;i+=8192)
    bin+=String.fromCharCode.apply(null,
      data.subarray(i,Math.min(i+8192,data.length)));
  return JSON.stringify({ok:true,w:SIZE,h:SIZE,rgba:btoa(bin),
    crop:'element',source:method||'element-crop'});
}
function drawCrop(drawable,w,h,method){
  var side=Math.min(w,h);
  if(!side) throw new Error('empty-element');
  var cv=document.createElement('canvas');
  cv.width=SIZE; cv.height=SIZE;
  cv.getContext('2d').drawImage(drawable,(w-side)/2,
    (h-side)/2,side,side,0,0,SIZE,SIZE);
  return encode(cv,method);
}
function viaTaggedElement(){
  // Capture the avatar-tagged element itself when it has
  // no image URL (canvas/video/svg rendering, or a
  // computed background). Same scoring shape as the scan;
  // bounded to the first 40 tagged elements.
  var tagged=document.querySelectorAll(
    '[class*="avatar" i],[class*="profile-pic" i],'+
    '[class*="profilepic" i],[data-testid*="avatar" i]');
  var best=null,bestScore=-1e9;
  for(var t=0;t<tagged.length&&t<40;t++){
    var te=tagged[t];
    if(!te.getClientRects||!te.getClientRects().length)
      continue;
    var r=te.getBoundingClientRect();
    if(r.width<20||r.width>420||r.height<20) continue;
    var ratio=r.width/Math.max(1,r.height);
    if(ratio<0.6||ratio>1.67) continue;
    var sc=70;
    if(ratio>=0.85&&ratio<=1.18) sc+=25;
    else if(ratio>=0.7&&ratio<=1.4) sc+=10;
    else if(ratio<0.7) sc-=20; else sc-=10;
    if(r.width>=36&&r.width<=180) sc+=15;
    else if(r.width<=300) sc+=5; else sc-=10;
    var vh=window.innerHeight||0;
    if(vh&&r.top<vh*0.35) sc+=10;
    if(sc>bestScore){ bestScore=sc; best=te; }
  }
  if(!best||bestScore<70)
    return Promise.reject(new Error('tagged-element-gone'));
  var el=best,tag=el.tagName||'';
  var draw=null,method='';
  if(tag==='CANVAS'||tag==='VIDEO'||tag==='IMG'){
    draw=el; method='tagged-element-'+tag.toLowerCase();
  }else if(el.querySelector){
    draw=el.querySelector('canvas,video,img');
    if(draw) method='tagged-element-'+
      (draw.tagName||'').toLowerCase();
  }
  if(draw){
    var w=draw.videoWidth||draw.naturalWidth||draw.width||0;
    var h=draw.videoHeight||draw.naturalHeight||
      draw.height||0;
    if(w&&h) return Promise.resolve(drawCrop(draw,w,h,method));
  }
  var svg=(tag==='SVG')?el:
    (el.querySelector?el.querySelector('svg'):null);
  if(svg){
    try{
      var xml=new XMLSerializer().serializeToString(svg);
      var blob=new Blob([xml],{type:'image/svg+xml'});
      var objUrl=URL.createObjectURL(blob);
      return viaImg(objUrl,false).then(function(v){
        var o=JSON.parse(v); o.source='tagged-element-svg';
        return JSON.stringify(o);
      });
    }catch(e){}
  }
  try{
    var cs=window.getComputedStyle(el);
    var bg=(cs&&cs.backgroundImage)||'';
    var m=bg.match(/url\(["']?([^"')]+)["']?\)/);
    if(m){
      var bgUrl=new URL(m[1],location.href).href;
      return viaImg(bgUrl,true).catch(function(){
        return viaImg(bgUrl,false);
      }).then(function(v){
        var o=JSON.parse(v);
        o.source='tagged-element-background';
        return JSON.stringify(o);
      });
    }
  }catch(e){}
  return Promise.reject(
    new Error('tagged-element-no-drawable'));
}
var work=Promise.resolve().then(function(){
  if(URL_==='element:tagged-nourl') return viaTaggedElement();
  var v=viaElement();  // throws when tainted: fall through
  if(v) return v;
  throw new Error('no-element');
}).catch(function(e0){
  return viaFetch().catch(function(e1){
  return viaImg(URL_,true).catch(function(e2){
    return viaImg(URL_,false).catch(function(e3){
      throw new Error('fetch:'+(e1.message||e1)+
        ' cors:'+(e2.message||e2)+' plain:'+(e3.message||e3));
    });
  });
  });
});
var timeout=new Promise(function(resolve){
  setTimeout(function(){ resolve(fail('timeout')); },5000);
});
return Promise.race([work.then(function(v){return v;},fail),
                     timeout]);
})()
)JS";
    return js;
}

std::string buildBrowserLiveAvatarJs(const BrowserConfig& cfg) {
    // b2: one frame of the call screen's moving avatar.
    // The call UI animates the Muse (video / canvas /
    // animated image); capturing the element itself --
    // not its URL -- is what makes the frame move. Only
    // the chat-log overlay column uses this; panel and
    // settings icons stay on the still avatar.
    // b3: on device b2 captured the small ordinary avatar
    // at the right of the page, not the call screen's
    // large figure. Scoring is now size-dominant: the
    // large tall call figure wins by area/height, a small
    // right-side/header picture is heavily penalised, and
    // if only that small picture exists capture fails so
    // the still avatar shows instead of the wrong one.
    // The frame is portrait 144x192 (nearly full body),
    // drawn as a tall rectangle beside the log. A stream
    // <video> that is tiny/hidden is the audio carrier
    // (a39), skipped by the size gate.
    std::string js = "(function(){var SEL_AVATAR=" +
                     jsonEscape(cfg.avatarSelector) +
                     ";var DETECT=" +
                     (cfg.detectAvatar ? "true" : "false") + ";";
    js += R"JS(
var WOUT=144,HOUT=192;
function fail(e){ return JSON.stringify({ok:false,
  error:String(e&&e.message||e).slice(0,60)}); }
try{
  if(!DETECT) return fail('off');
  function drawableOf(el){
    if(!el) return null;
    var t=el.tagName||'';
    if(t==='IMG'||t==='VIDEO'||t==='CANVAS') return el;
    if(el.querySelector)
      return el.querySelector('video,canvas,img');
    return null;
  }
  function natSize(el){
    var t=el.tagName||'';
    if(t==='VIDEO') return [el.videoWidth||0,el.videoHeight||0];
    if(t==='IMG') return [el.naturalWidth||0,el.naturalHeight||0];
    return [el.width||0,el.height||0];
  }
  var cands=[];
  function add(el,base,src){
    var d=drawableOf(el);
    if(!d||cands.indexOf(d)>=0) return;
    cands.push(d); d.__mvBase=base; d.__mvSrc=src;
  }
  if(SEL_AVATAR){
    try{ add(document.querySelector(SEL_AVATAR),300,'live-selector'); }
    catch(e){}
  }
  var tagged=document.querySelectorAll(
    '[class*="avatar" i],[class*="profile-pic" i],'+
    '[class*="profilepic" i],[data-testid*="avatar" i]');
  for(var i=0;i<tagged.length&&i<40;i++)
    add(tagged[i],50,'live-tagged');
  // b4: animated sources first. On device the captured
  // element was a static <img> (source had no -video /
  // -canvas suffix) while a playing <video> sat in the
  // page: the still picture won on tagged/base score.
  var media=document.querySelectorAll('video,canvas');
  for(var j=0;j<media.length&&j<80;j++)
    add(media[j],20,'live-media');
  var imgs=document.querySelectorAll('img');
  for(var j2=0;j2<imgs.length&&j2<80;j2++)
    add(imgs[j2],20,'live-media');
  var best=null,bestScore=0,bestSrc='',bestRect=null;
  var vw=window.innerWidth||0,vh=window.innerHeight||0;
  for(var k=0;k<cands.length;k++){
    var el=cands[k];
    if(!el.getClientRects||!el.getClientRects().length) continue;
    var r=el.getBoundingClientRect();
    if(r.width<40||r.height<40||r.width>900||r.height>900)
      continue;
    var ns=natSize(el);
    if(!ns[0]||!ns[1]) continue;
    var score=el.__mvBase||0,src=el.__mvSrc||'live';
    var t=el.tagName||'';
    // b4: a video/canvas frame actually moves; an <img>
    // usually does not. The bonus outweighs tagged/base
    // and size differences between the call figure's
    // renderings, but the size/place penalties below
    // still reject a small right-side/header element.
    if(t==='VIDEO'){ score+=170; src+='-video'; }
    else if(t==='CANVAS'){ score+=150; src+='-canvas'; }
    // Size dominates (b3): call figure >> side avatar.
    score+=Math.min(90,Math.sqrt(r.width*r.height)/4);
    if(r.height>=240) score+=45;
    else if(r.height>=160) score+=25;
    else if(r.height<120) score-=35;
    var ratio=r.width/Math.max(1,r.height);
    if(ratio>=0.45&&ratio<=1.05) score+=25;  // tall figure
    else if(ratio>1.67) score-=30;
    if(vw&&vh){
      var cx=r.left+r.width/2,cy=r.top+r.height/2;
      var dx=cx-vw/2,dy=cy-vh/2;
      var dist=Math.sqrt(dx*dx+dy*dy)/Math.max(vw,vh);
      if(dist<0.25) score+=15;
      else if(dist<0.45) score+=5;
      // The ordinary avatar at the right / in the header
      // is exactly what b2 wrongly captured.
      if(cx>vw*0.68&&r.width<240) score-=95;
      if(r.top<vh*0.18&&r.height<160) score-=45;
    }
    if(score>bestScore){
      bestScore=score; best=el; bestRect=r;
      bestSrc=src+(r.height>=160?'-large':'-small')+'-'+
        Math.round(r.width)+'x'+Math.round(r.height);
    }
  }
  if(!best||bestScore<90||
     (bestSrc.indexOf('live-selector')<0&&bestRect.height<140))
    return fail('no-large-live-avatar');
  var ns2=natSize(best),W=ns2[0],H=ns2[1];
  var rect=best.getBoundingClientRect();
  var sx=0,sy=0,sw=W,sh=H;
  // Respect an object-fit:cover crop on img/video: the
  // visible part is what the user sees moving.
  try{
    var cs=window.getComputedStyle(best);
    if(cs&&cs.objectFit==='cover'&&rect.width>0&&rect.height>0){
      var scale=Math.max(rect.width/W,rect.height/H);
      sw=rect.width/scale; sh=rect.height/scale;
      var parts=String(cs.objectPosition||'50% 50%').split(/\s+/);
      function frac(t2){
        if(!t2) return 0.5;
        t2=String(t2).toLowerCase();
        if(t2==='left'||t2==='top') return 0;
        if(t2==='right'||t2==='bottom') return 1;
        if(t2==='center') return 0.5;
        var v=parseFloat(t2);
        return isNaN(v)?0.5:Math.max(0,Math.min(1,v/100));
      }
      sx=(W-sw)*frac(parts[0]); sy=(H-sh)*frac(parts[1]);
    }
  }catch(e){}
  // Crop to portrait 3:4 keeping nearly the full height
  // (full body): trim sides first; only a very tall
  // source loses a little at the bottom.
  var want=WOUT/HOUT;
  if(sw/sh>want){
    var nw=sh*want; sx+=(sw-nw)/2; sw=nw;
  }else if(sw/sh<want){
    var nh=sw/want; sy+=(sh-nh)*0.15; sh=nh;
  }
  var cv=document.createElement('canvas');
  cv.width=WOUT; cv.height=HOUT;
  var ctx=cv.getContext('2d');
  ctx.drawImage(best,sx,sy,sw,sh,0,0,WOUT,HOUT);
  var data=ctx.getImageData(0,0,WOUT,HOUT).data;
  var bin='';
  for(var m=0;m<data.length;m+=8192)
    bin+=String.fromCharCode.apply(null,
      data.subarray(m,Math.min(m+8192,data.length)));
  return JSON.stringify({ok:true,w:WOUT,h:HOUT,rgba:btoa(bin),
    source:bestSrc});
}catch(e){ return fail(e); }
})()
)JS";
    return js;
}

int liveAvatarIntervalMs() { return 100; }  // b4: ~10 fps

bool liveAvatarDue(int msSinceLastCapture) {
    return msSinceLastCapture >= liveAvatarIntervalMs();
}

bool avatarFetchDue(const std::string& wantedUrl,
                    const std::string& fetchedUrl,
                    const std::string& triedUrl, int attempts,
                    int secondsSinceLastTry) {
    if (wantedUrl.empty()) return false;
    if (wantedUrl == fetchedUrl) return false;  // already have it
    if (wantedUrl != triedUrl) return true;     // new candidate
    // Same candidate failed before: spaced retries, forever
    // (a48). The old cap (3 tries, then stop until the URL
    // changed) left the generic mark up for the whole
    // session when the first fetches raced page rendering;
    // the long-interval retry cannot spin the page.
    return secondsSinceLastTry >= avatarRetryDelaySeconds(attempts);
}

const char* avatarStageLabel(bool nameKnown) {
    return nameKnown ? "named" : "early";
}

int avatarVerifyDelaySeconds(bool suspectDefault) {
    // b3: suspect pictures re-check soon (the real one may
    // swap in any moment); accepted ones are re-verified
    // rarely, as a safety net only. One 128px canvas read
    // at either cadence cannot jank the page. The suspect
    // delay was 45 s until the b17 standalone log showed
    // the default/icon-like picture sitting on screen for
    // that whole window before the verify rescan found
    // the real candidate; 10 s bounds that window while
    // still spacing the rescans out.
    return suspectDefault ? 10 : 300;
}

bool avatarVerifyDue(bool nameKnown, bool provisional,
                     bool haveAvatar, bool suspectDefault,
                     int secondsSinceFetch) {
    if (!haveAvatar) return false;
    if (!nameKnown && !provisional) return false;
    // A provisional (pre-name) fetch is unverified by
    // definition: re-check it at the suspect cadence even
    // if the name never appears, instead of leaving the
    // first-screen picture up for the whole session.
    if (provisional || suspectDefault)
        return secondsSinceFetch >=
               avatarVerifyDelaySeconds(true);
    if (!nameKnown) return false;
    return secondsSinceFetch >=
           avatarVerifyDelaySeconds(false);
}

bool avatarMissingRescanDue(bool nameKnown, bool haveAvatar,
                            int secondsSinceFetch) {
    return nameKnown && !haveAvatar &&
           secondsSinceFetch >= avatarVerifyDelaySeconds(true);
}

int avatarRetryDelaySeconds(int attempts) {
    if (attempts <= 0) return 0;
    if (attempts == 1) return 20;
    if (attempts == 2) return 60;
    return 120;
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

const char* micGateStateLabel(const MuteGate& gate,
                              bool mutedKnown, bool muted) {
    if (!gate.desiredKnown) return "";
    if (gate.desiredMuted)
        return (mutedKnown && muted) ? "MIC MUTED (PTT GATE)"
                                     : "MIC OPEN? MUTING...";
    return (mutedKnown && !muted) ? "MIC OPEN (TALK)"
                                  : "MIC MUTED? UNMUTING...";
}

bool isMicGateDebugDetail(const std::string& detail) {
    return detail == "MIC OPEN (TALK)" ||
           detail == "MIC MUTED (PTT GATE)" ||
           detail == "MIC OPEN? MUTING..." ||
           detail == "MIC MUTED? UNMUTING...";
}

std::string settingsDetailLine(const std::string& detail) {
    // Mic-gate state is log-only (see micGateStateLabel); the
    // settings detail line is for states the user may need to
    // act on (connection lost, sign in again, page timed out).
    // "EMBEDDED (WEBVIEW2)" is the same kind of normal-state
    // debug label: the connection line already names the
    // embedded browser, so it does not belong in settings.
    if (isMicGateDebugDetail(detail) ||
        detail == "EMBEDDED (WEBVIEW2)")
        return std::string();
    return detail;
}

void CallGate::want(bool inCall) {
    // a44: flipping away from a desire whose click was
    // already dispatched (this request or an earlier one
    // that has not visibly landed yet) arms the guard.
    bool oppositeDispatched =
        (desiredKnown && desiredInCall != inCall && attempts > 0) ||
        (lastDispatchedKnown && lastDispatchedInCall != inCall);
    desiredKnown = true;
    desiredInCall = inCall;
    attempts = 0;
    startObservedInCall = false;  // a47
    startObservedPollsLeft = 0;
    transitionGuard = oppositeDispatched;
    // ~15 page-state readings: the start click settles in
    // about a second and the call UI follows within a few
    // polls on device; if the opposite state never shows,
    // the click did not land and the gate must not stick.
    guardPollsLeft = oppositeDispatched ? 15 : 0;
}

void CallGate::noteDispatched(bool inCall) {
    ++attempts;
    lastDispatchedKnown = true;
    lastDispatchedInCall = inCall;
}

void CallGate::noteNotFound(bool inCall) {
    if (lastDispatchedKnown && lastDispatchedInCall == inCall)
        lastDispatchedKnown = false;
    if (desiredKnown && desiredInCall != inCall) {
        // The opposite click never happened, so a matching
        // page reading is genuine, not stale.
        transitionGuard = false;
        guardPollsLeft = 0;
    }
}

void CallGate::onPageState(bool inCall) {
    // a47: latch the observed in-call state for a start
    // request whose click already went out (see header).
    if (inCall && desiredKnown && desiredInCall && attempts > 0 &&
        !startObservedInCall) {
        startObservedInCall = true;
        // Tolerate a few flickering inCall=0 readings; if the
        // call stays gone, it really ended and the gate must
        // not stick (UI sync would freeze on "in call").
        startObservedPollsLeft = 10;
    }
    if (!inCall && startObservedInCall &&
        --startObservedPollsLeft <= 0) {
        startObservedInCall = false;
        desiredKnown = false;
        attempts = 0;
        lastDispatchedKnown = false;
        return;
    }
    if (!desiredKnown) return;
    if (inCall != desiredInCall) {
        // The opposite state is real now; enforcement clicks
        // towards the desire from here, no guard needed.
        transitionGuard = false;
        guardPollsLeft = 0;
        return;
    }
    if (transitionGuard) {
        if (--guardPollsLeft > 0) return;  // may be stale
        transitionGuard = false;  // click never landed
    }
    desiredKnown = false;
    attempts = 0;
    lastDispatchedKnown = false;
}

bool CallGate::transitionPending(bool pageInCall) const {
    // a47: a latched start (inCall observed, then flickered)
    // still counts as converging to "in call" for the UI.
    if (desiredKnown && desiredInCall && startObservedInCall)
        return true;
    return desiredKnown && attempts < 6 &&
           (desiredInCall != pageInCall || transitionGuard);
}

CallAction callGateAction(const CallGate& gate, bool inCall,
                          bool loginLikely) {
    if (!gate.desiredKnown || loginLikely) return CallAction::None;
    if (inCall == gate.desiredInCall) return CallAction::None;
    // a47: inCall=1 was already observed for this start
    // request; a flickering inCall=0 must not re-click start.
    if (gate.desiredInCall && gate.startObservedInCall)
        return CallAction::None;
    // Retry cap: a click that keeps not taking (button lookup
    // wrong, UI changed) must not click forever; the
    // not-found / clicked log lines then show what to fix.
    if (gate.attempts >= 6) return CallAction::None;
    return gate.desiredInCall ? CallAction::ClickStart
                              : CallAction::ClickEnd;
}

int browserPageAutoReloadMaxAttempts() { return 3; }

double browserPageAutoReloadDelaySeconds(int attemptsAlready) {
    // Same shape as the embedded adapter: 5 s first (a page
    // that recovers on its own cancels by looking usable),
    // then back off so a down server is not hammered.
    static const double kDelays[] = {5.0, 10.0, 20.0};
    int idx = std::clamp(attemptsAlready, 0, 2);
    return kDelays[idx];
}

bool browserPageAutoReloadAllowed(int attemptsAlready, bool inCall,
                                  bool loginLikely) {
    return !inCall && !loginLikely &&
           attemptsAlready < browserPageAutoReloadMaxAttempts();
}

bool browserCdpStuckRestartDue(int consecutiveStuckFailures,
                               int secondsSinceFirstStuck,
                               int restartAttempts) {
    // ~30 s of CDP timeouts across several retries is no
    // longer a slow start; two restarts bound the loop.
    return consecutiveStuckFailures >= 5 &&
           secondsSinceFirstStuck >= 25 && restartAttempts < 2;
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
        logPrintf("[muse-voice][adapter:browser] http %s 127.0.0.1:%d%s "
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
        logPrintf("[muse-voice][adapter:browser] http %s 127.0.0.1:%d%s "
                    "failed: %s (recv err=%d, %zu bytes received, "
                    "closed=%d)\n",
                    method.c_str(), port, path.c_str(), reason,
                    recvError, resp.size(), closedCleanly ? 1 : 0);
        std::fflush(stdout);
        if (failReason) *failReason = reason;
        return false;
    }
    if (status != 200 && status != 201) {
        logPrintf("[muse-voice][adapter:browser] http %s 127.0.0.1:%d%s "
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
        logPrintf("[muse-voice][adapter:browser] Page.navigate %s: %s\n",
                    url.c_str(), ok ? "ok" : error.c_str());
        std::fflush(stdout);
        return ok;
    }

    // Chat switching: when enabled, a tab already on the
    // selected chat is preferred; a Muse tab on another
    // chat is still adopted (and navigated by the worker)
    // rather than spawning a second Muse tab next to it.
    // `url` is the effective URL; host matching stays
    // against the base origin inside isMusePageUrl.
    bool attach(int port, const std::string& url,
                std::string& error, bool chatEnabled = false,
                const std::string& selectedChatId = "") {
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
        bool chatMatched = false;
        std::string wsUrl = pickTarget(targets, url, &blank,
                                       chatEnabled,
                                       selectedChatId,
                                       &chatMatched);
        if (chatEnabled && !wsUrl.empty() && !blank &&
            !chatMatched)
            logPrintf("[muse-voice][adapter:browser] adopted "
                        "Muse tab on another chat; will "
                        "navigate to selected chat %s\n",
                        selectedChatId.empty()
                            ? "(main)"
                            : selectedChatId.c_str()),
                std::fflush(stdout);
        if (wsUrl.empty() && mayCreateTab(port)) {
            // Exactly one new tab, rate-limited by mayCreateTab.
            std::string created;
            if (httpRequest(port, "PUT",
                            "/json/new?" + urlEncode(url), created)) {
                Json t;
                if (parseJson(created, t))
                    wsUrl = t["webSocketDebuggerUrl"].asString();
            }
            logPrintf("[muse-voice][adapter:browser] /json/new on "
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
                            std::string& error,
                            bool chatEnabled = false,
                            const std::string& selectedChatId = "") {
        sessionId.clear();
        if (!ws.connect(port, wsPathArg)) {
            error = "CDP WS FAILED";
            logPrintf("[muse-voice][adapter:browser] browser-level WS "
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
            std::string anyMuseId;
            for (const Json& t : infos.array) {
                if (t["type"].asString() != "page") continue;
                std::string id = t["targetId"].asString();
                if (id.empty()) continue;
                if (isMusePageUrl(t["url"].asString(), url)) {
                    // Prefer the tab already on the
                    // selected chat (see attach()).
                    if (!chatEnabled ||
                        parseChatIdFromUrl(
                            t["url"].asString()) ==
                            selectedChatId) {
                        museId = id;
                        break;
                    }
                    if (anyMuseId.empty()) anyMuseId = id;
                    continue;
                }
                if (blankId.empty() &&
                    isBlankPageUrl(t["url"].asString()))
                    blankId = id;
            }
            if (museId.empty()) museId = anyMuseId;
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
            logPrintf("[muse-voice][adapter:browser] "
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
        logPrintf("[muse-voice][adapter:browser] attached via "
                    "browser-level WS on port %d (session %s)\n",
                    port, sessionId.c_str());
        std::fflush(stdout);
        return true;
    }

    // a11: is a Muse page already debuggable on this port? Used
    // to find an existing browser whose port differs from the
    // configured one before launching another instance.
    // With chat switching enabled, an alternate port is
    // only adopted when its tab is already on the selected
    // chat: navigating some other browser instance's tab
    // away from its chat would be a hijack, unlike the
    // dedicated profile's own tab on the primary port.
    static bool probeMusePage(int port, const std::string& url,
                              bool chatEnabled = false,
                              const std::string& selectedChatId = "") {
        std::string body;
        if (!httpRequest(port, "GET", "/json/list", body))
            return false;
        Json targets;
        if (!parseJson(body, targets) || !targets.isArray())
            return false;
        for (const Json& t : targets.array) {
            if (t["type"].asString() != "page") continue;
            if (t["webSocketDebuggerUrl"].asString().empty()) continue;
            if (!isMusePageUrl(t["url"].asString(), url))
                continue;
            if (chatEnabled &&
                parseChatIdFromUrl(t["url"].asString()) !=
                    selectedChatId)
                continue;
            return true;
        }
        return false;
    }

    // Muse page first, then a blank/new-tab page (navigated by
    // the caller). Arbitrary other pages are never adopted:
    // driving some unrelated tab, or spawning a fresh Muse tab
    // next to it on every retry, are both wrong.
    static std::string pickTarget(
        const Json& targets, const std::string& url,
        bool* blankOut = nullptr, bool chatEnabled = false,
        const std::string& selectedChatId = "",
        bool* chatMatchedOut = nullptr) {
        std::string blankWs, anyMuseWs;
        for (const Json& t : targets.array) {
            if (t["type"].asString() != "page") continue;
            std::string wsUrl = t["webSocketDebuggerUrl"].asString();
            if (wsUrl.empty()) continue;
            if (isMusePageUrl(t["url"].asString(), url)) {
                bool matched =
                    !chatEnabled ||
                    parseChatIdFromUrl(t["url"].asString()) ==
                        selectedChatId;
                if (matched) {
                    if (blankOut) *blankOut = false;
                    if (chatMatchedOut) *chatMatchedOut = true;
                    return wsUrl;
                }
                if (anyMuseWs.empty()) anyMuseWs = wsUrl;
                continue;
            }
            if (blankWs.empty() && isBlankPageUrl(t["url"].asString()))
                blankWs = wsUrl;
        }
        if (!anyMuseWs.empty()) {
            if (blankOut) *blankOut = false;
            if (chatMatchedOut) *chatMatchedOut = false;
            return anyMuseWs;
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
    volumePercent_ = cfg_.volumePercent;
    uiLanguageJapanese_ = cfg_.uiLanguage == "ja";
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
    logPrintf("[muse-voice][adapter:browser] manual relaunch "
                "requested from settings UI\n");
    std::fflush(stdout);
    return true;
}

bool BrowserAdapter::requestCreateSideChat() {
    // Refuse up front (with a status the UI can show) when
    // creation cannot run: disabled, not connected, or a
    // call is up -- clicking around the page then could
    // disturb the call, and the shell only ends the call
    // for a switch, not for creation. The worker re-checks
    // at execution time.
    if (!chatControl_.requestedEnabled()) {
        chatControl_.holdStatus("CHAT-CREATE: REFUSED (DISABLED)");
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (status_.inCall) {
            chatControl_.holdStatus(
                "CHAT-CREATE: REFUSED (IN CALL)");
            logPrintf("[muse-voice][adapter:browser] create "
                        "side chat refused: call in progress\n");
            std::fflush(stdout);
            return false;
        }
        if (!status_.connected || status_.loginLikely) {
            chatControl_.holdStatus(
                "CHAT-CREATE: REFUSED (NOT CONNECTED)");
            return false;
        }
    }
    chatControl_.requestCreate();
    cv_.notify_all();
    return true;
}

bool BrowserAdapter::requestAvatarRefetch() {
    avatarRefetchRequested_ = true;
    cv_.notify_all();
    logPrintf("[muse-voice][adapter:browser] avatar "
                "re-fetch requested from settings UI\n");
    std::fflush(stdout);
    return true;
}

void BrowserAdapter::pollFeedback(std::vector<UiEvent>& out) {
    std::lock_guard<std::mutex> lock(mutex_);
    out.insert(out.end(), feedback_.begin(), feedback_.end());
    feedback_.clear();
}

BrowserStatus BrowserAdapter::status() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return status_;
}

void BrowserAdapter::setStatus(const BrowserStatus& s) {
    std::lock_guard<std::mutex> lock(mutex_);
    status_ = s;
}

std::string BrowserAdapter::statusLine() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return status_.summary();
}

std::string BrowserAdapter::subtitleOverride() const {
    // Only the summary fields are needed; copying the whole
    // status (chat transcript included) at main-loop rate was
    // needless churn on the standalone.
    bool loginLikely, connected;
    std::string summary;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        loginLikely = status_.loginLikely;
        connected = status_.connected;
        summary = status_.summary();
    }
    // a39: the wrist-panel centre line is state only
    // (待機中 / 思考中 / あなたが発言中 ...). It used to show
    // the live caption (longest aria-live text on the page),
    // which surfaced unrelated sentences. Captions still feed
    // the chat-log popup. Only connection problems override.
    if (loginLikely) return "LOGIN WAIT: SIGN IN IN BROWSER";
    if (!connected)
        return "BROWSER: " + asciiUpperTruncate(summary, 34);
    return "";
}

void BrowserAdapter::workerMain() {
    CdpClient cdp;
    BrowserStatus st;
    // Countdown to the next connect try, for the log line
    // and the between-attempts status republish cadence.
    int nextRetrySeconds = 0;
    // a10: resolve the Chromium-family browser once (kind, profile,
    // per-kind CDP port). Switching kind in the settings UI
    // recreates this adapter, so resolution never goes stale.
    ResolvedBrowser browser = resolveBrowser(cfg_);
    st.browserName = browser.label();
    if (!browser.found())
        st.error = browser.label() + " NOT FOUND";
    logPrintf("[muse-voice][adapter:browser] kind=%s resolved=%s "
                "exe=%s profile=%s port=%d\n",
                cfg_.kind.c_str(), browser.label().c_str(),
                browser.found() ? browser.describe().c_str()
                                : "(none)",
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
    std::string lastMicGateLabel;  // log transitions only
    // a39: call-audio output unmute repair (see probe).
    int outputAttempts = 0;
    auto lastOutputEnforce = std::chrono::steady_clock::now() -
                             std::chrono::seconds(10);
    auto lastMuteEnforce = std::chrono::steady_clock::now() -
                           std::chrono::seconds(10);
    bool prevInCall = false;
    std::string lastButtonsLog;
    // a38: desired call state, enforced with retries (see
    // CallGate), same policy as the embedded adapter.
    CallGate callGate;
    bool callGaveUpLogged = false;
    // a44: publish call-transition-pending for UI sync.
    auto syncCallStatus = [&]() {
        st.callTransitionPending =
            callGate.transitionPending(st.inCall);
    };
    auto lastCallEnforce = std::chrono::steady_clock::now() -
                           std::chrono::seconds(10);
    std::string lastAudioDiagLog;
    // a24 avatar fetch bookkeeping. URLs stay worker-private
    // (may be signed); only source/status reach the log and UI.
    std::string avatarWantedUrl, avatarFetchedUrl, avatarTriedUrl;
    std::string avatarWantedSource;
    int avatarAttempts = 0;
    auto lastAvatarTry = std::chrono::steady_clock::now() -
                         std::chrono::seconds(3600);
    std::string lastAvatarDiagLog;
    std::string lastChatDiagLog;  // a25
    std::string lastNameDiagLog;  // a49: title -> name verdict
    bool pageWasUsable = false;   // a49: usable-edge rescan
    bool avatarRescanPending = false;
    // b1: avatar fetch stage. The first screen (title still
    // plain "Muse") can show a default avatar; fetching
    // there and caching it fixed the wrong picture (a49 log
    // 2026-12-25). Once the name is known (chat page), rescan
    // and re-fetch even if the candidate URL is unchanged.
    bool avatarNameKnown = false;
    // b3: default-avatar suspicion / verification (see
    // avatar.hpp). Early fingerprint + repeated identical
    // named verifies decide the same-as-early signal.
    uint64_t avatarEarlyFingerprint = 0;
    uint64_t avatarFingerprintSeen = 0;
    int avatarSameVerifyCount = 0;
    auto lastAvatarFetchOk = std::chrono::steady_clock::now() -
                             std::chrono::seconds(3600);
    // Page-error auto-reload (external counterpart of the
    // embedded a44 policy) and CDP-stuck restart escalation.
    // The dashboard showed the timeout error forever on the
    // standalone: the CDP socket reconnect loop retried, but
    // a listening-yet-unresponsive CDP endpoint suppressed
    // relaunch (a12) with no escalation, and a Chromium
    // error page was never re-navigated at all.
    int pageReloadAttempts = 0;
    bool pageReloadPending = false;
    bool pageReloadGaveUpLogged = false;
    std::string pageReloadReason;
    auto nextPageReloadAt = std::chrono::steady_clock::now();
    int cdpStuckFailures = 0;
    int cdpStuckRestartAttempts = 0;
    auto cdpStuckSince = std::chrono::steady_clock::now();
    auto resetPageReload = [&]() {
        pageReloadAttempts = 0;
        pageReloadPending = false;
        pageReloadGaveUpLogged = false;
        pageReloadReason.clear();
    };

    // Chat switching state (chat_switch.hpp). Inert while
    // disabled: effectiveChatUrl then returns cfg_.url
    // unchanged and no scan/navigation is added.
    ChatSwitchTracker chatTracker;
    bool chatSwitchNeeded = false;
    int chatNavAttempts = 0;
    auto chatNavRetryAt = std::chrono::steady_clock::now();
    bool chatWaitingLogged = false;
    bool chatCreateQueued = false;
    bool chatRowQueued = false;
    ChatEntry chatRowEntry;
    ChatListScanScheduler chatScan;
    std::string lastChatScanLog;
    bool chatRetainedLogged = false;
    double lastChatScanDecisionLog = 0;
    bool chatCreatePreScanDone = false;
    double chatCreateQueuedAt = 0;
    auto nowSeconds = []() {
        return std::chrono::duration<double>(
                   std::chrono::steady_clock::now()
                       .time_since_epoch())
            .count();
    };
    auto effectiveUrl = [&]() {
        return effectiveChatUrl(cfg_.url, chatTracker.enabled(),
                                chatTracker.selectedId());
    };
    auto publishChat = [&]() {
        chatControl_.publish(chatTracker.snapshot());
        std::string failedId;
        if (chatTracker.takeFallback(failedId)) {
            chatControl_.pushFallback(failedId);
            logPrintf("[muse-voice][adapter:browser] chat "
                        "switch to %s fell back to %s "
                        "(thread redirected away: deleted / "
                        "archived / no access)\n",
                        failedId.empty() ? "(main)"
                                         : failedId.c_str(),
                        chatTracker.currentId().empty()
                            ? "(main)"
                            : chatTracker.currentId().c_str());
            std::fflush(stdout);
        }
    };
    publishChat();

    auto applyPageState = [&](const BrowserPageState& page,
                              const std::string& detail) {
        // a49: usable-edge avatar rescan, same as embedded:
        // drop the in-page scan cache and poll again at once
        // while the first screen (with the avatar element)
        // is still up.
        {
            bool usable = browserPageLooksUsable(page) &&
                          !page.loginLikely;
            if (usable && !pageWasUsable && !st.avatar &&
                avatarWantedUrl.empty() && cfg_.detectAvatar) {
                avatarRescanPending = true;
                lastPoll = std::chrono::steady_clock::now() -
                           std::chrono::seconds(10);
            }
            if (usable && !pageWasUsable)
                chatScan.requestImmediate();
            pageWasUsable = usable;
            if (usable || page.loginLikely || page.inCall) {
                if (usable &&
                    (pageReloadAttempts > 0 || pageReloadPending))
                    logPrintf("[muse-voice][adapter:browser] "
                              "page recovered after %d auto "
                              "reload(s)\n",
                              pageReloadAttempts);
                if (usable) resetPageReload();
                else pageReloadPending = false;
            } else if (!page.pageError.empty() &&
                       !pageReloadPending) {
                if (browserPageAutoReloadAllowed(
                        pageReloadAttempts, page.inCall,
                        page.loginLikely)) {
                    double delay = browserPageAutoReloadDelaySeconds(
                        pageReloadAttempts);
                    pageReloadPending = true;
                    pageReloadReason = page.pageError;
                    nextPageReloadAt =
                        std::chrono::steady_clock::now() +
                        std::chrono::milliseconds(
                            (int)(delay * 1000.0));
                    logPrintf("[muse-voice][adapter:browser] "
                              "page timed out / unusable "
                              "detected (%s); auto reload in "
                              "%ds (attempt %d/%d)\n",
                              page.pageError.c_str(), (int)delay,
                              pageReloadAttempts + 1,
                              browserPageAutoReloadMaxAttempts());
                    std::fflush(stdout);
                } else if (!pageReloadGaveUpLogged) {
                    pageReloadGaveUpLogged = true;
                    logPrintf("[muse-voice][adapter:browser] "
                              "page still unusable (%s) after "
                              "%d auto reloads; giving up "
                              "(manual reload in the browser "
                              "tab still works)\n",
                              page.pageError.c_str(),
                              pageReloadAttempts);
                    std::fflush(stdout);
                }
            }
        }
        if (page.loginLikely != st.loginLikely) {
            logPrintf("[muse-voice][adapter:browser] %s\n",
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
        if (!page.inCall) st.liveAvatar.reset();  // b2
        st.mutedKnown = page.mutedKnown;
        st.muted = page.muted;
        st.outputMutedKnown = page.outputMutedKnown;
        st.outputMuted = page.outputMuted;
        st.caption = page.caption;
        // Chat switching: which chat is this page on? Login
        // wait / error pages / non-Muse URLs say nothing.
        bool chatPageKnown = !page.loginLikely &&
                             page.pageError.empty() &&
                             isMusePageUrl(page.url, cfg_.url);
        ChatPageNote chatNote = chatTracker.notePage(
            page.url, chatPageKnown, nowSeconds());
        if (chatNote.navigateBack) chatSwitchNeeded = true;
        if (chatNote.landed || chatNote.fellBack ||
            chatNote.chatChanged)
            chatScan.requestImmediate();
        if (chatNote.landed)
            logPrintf("[muse-voice][adapter:browser] chat "
                        "switch landed: current=%s\n",
                        chatTracker.currentId().empty()
                            ? "(main)"
                            : chatTracker.currentId().c_str()),
                std::fflush(stdout);
        // a25: chat transcript for the popup. Text itself is
        // never logged; only count/source diagnostics. A
        // chat change clears the cached transcript/caption:
        // the previous chat's messages must not show over
        // the new one (the shell resets its watermark too).
        st.chatMessages =
            chatNote.chatChanged
                ? std::vector<ChatMessage>{}
                : page.chatMessages;
        if (chatNote.chatChanged) st.caption.clear();
        st.chatDiag =
            page.chatMessages.empty()
                ? (cfg_.detectChat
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
            logPrintf("[muse-voice][adapter:browser] %s\n",
                        st.chatDiag.c_str());
            std::fflush(stdout);
        }
        // a49: name-detection diagnostics, once per title
        // change (see the embedded adapter).
        if (!page.loginLikely && !page.title.empty()) {
            std::string diag = page.title + "|" + page.museName +
                               "|" + page.museNameSource;
            if (diag != lastNameDiagLog) {
                lastNameDiagLog = diag;
                logPrintf("[muse-voice][adapter:browser] name "
                          "check: title='%.80s' -> %s\n",
                          page.title.c_str(),
                          page.museName.empty()
                              ? "no name detected"
                              : ("name='" + page.museName +
                                 "' via " + page.museNameSource)
                                    .c_str());
                std::fflush(stdout);
            }
        }
        // b4: the name disappearing (reload / back to the
        // first screen) resets the avatar stage: the next
        // fetch is early/provisional again, and the name
        // returning re-arms the named re-fetch even when
        // it is the same name as before the reload (the
        // old change-only trigger never fired then, so a
        // default grabbed after reload stayed fixed).
        if (avatarNameKnown && page.museName.empty() &&
            !page.loginLikely) {
            avatarNameKnown = false;
            avatarEarlyFingerprint = 0;
            avatarSameVerifyCount = 0;
            logPrintf("[muse-voice][adapter:browser] avatar "
                      "stage reset to early (name gone: "
                      "reload / first screen)\n");
            std::fflush(stdout);
        }
        if (!page.museName.empty() &&
            (page.museName != st.museName ||
             !avatarNameKnown)) {
            logPrintf("[muse-voice][adapter:browser] connected "
                        "Muse name: %s (via %s)\n",
                        page.museName.c_str(),
                        page.museNameSource.c_str());
            std::fflush(stdout);
            // b1: name known (or changed to another Muse):
            // the avatar fetched on the first screen may be
            // the default one, so rescan and re-fetch now.
            avatarNameKnown = true;
            chatScan.requestImmediate();
            if (cfg_.detectAvatar) {
                avatarRescanPending = true;
                avatarFetchedUrl.clear();
                avatarTriedUrl.clear();
                avatarAttempts = 0;
                lastPoll = std::chrono::steady_clock::now() -
                           std::chrono::seconds(10);
                logPrintf("[muse-voice][adapter:browser] "
                            "avatar re-fetch at named stage "
                            "(early fetch may be the default "
                            "avatar)\n");
                std::fflush(stdout);
            }
        }
        if (!page.museName.empty()) {
            st.museName = page.museName;
            st.thinking = page.thinking;
        }
        // a24: avatar candidate from the probe. A changed URL
        // (different Muse, new avatar) re-arms the fetch; the
        // already-fetched image stays up until the new one
        // lands, and a page with no candidate keeps the generic
        // mark. Login wait never reaches here with a candidate.
        if (!page.loginLikely && cfg_.detectAvatar) {
            if (!page.avatarUrl.empty() &&
                (page.avatarUrl != avatarWantedUrl ||
                 page.avatarSource != avatarWantedSource)) {
                bool urlChanged =
                    page.avatarUrl != avatarWantedUrl;
                avatarWantedUrl = page.avatarUrl;
                avatarWantedSource = page.avatarSource;
                avatarAttempts = 0;
                // b3: same URL but the default-hint came or
                // went: re-fetch under the new verdict.
                if (!urlChanged) {
                    avatarFetchedUrl.clear();
                    avatarTriedUrl.clear();
                }
                logPrintf("[muse-voice][adapter:browser] avatar "
                            "candidate via %s stage=%s (%s); "
                            "fetching\n",
                            page.avatarSource.c_str(),
                            avatarStageLabel(avatarNameKnown),
                            page.avatarDiag.c_str());
                std::fflush(stdout);
            } else if (page.avatarUrl.empty() &&
                       avatarWantedUrl.empty() && !st.avatar) {
                st.avatarDiag = "AVATAR: NOT FOUND (" +
                                page.avatarDiag + ")";
                if (st.avatarDiag != lastAvatarDiagLog) {
                    lastAvatarDiagLog = st.avatarDiag;
                    logPrintf("[muse-voice][adapter:browser] %s; "
                                "keeping cached/recovered "
                                "icon if any (generic mark "
                                "only if none); set "
                                "browser_avatar_selector if the "
                                "page shows one)\n",
                                st.avatarDiag.c_str());
                    std::fflush(stdout);
                }
            }
        }
        if (page.detail.rfind("clicked:", 0) == 0) {
            logPrintf("[muse-voice][adapter:browser] %s "
                        "(inCall=%d)\n",
                        page.detail.c_str(),
                        page.inCall ? 1 : 0);
            std::fflush(stdout);
        }
        if (page.detail == "not-found:start")
            callGate.noteNotFound(true);
        else if (page.detail == "not-found:end")
            callGate.noteNotFound(false);
        callGate.onPageState(page.inCall);
        syncCallStatus();
        if (page.inCall && !page.audioDiag.empty() &&
            page.audioDiag != lastAudioDiagLog) {
            lastAudioDiagLog = page.audioDiag;
            logPrintf("[muse-voice][adapter:browser] audio: %s\n",
                        page.audioDiag.c_str());
            std::fflush(stdout);
        }
        // a13: call UI appearing/disappearing drives the gate even
        // when the user clicked in the browser window directly.
        if (page.inCall && !prevInCall) {
            gate.onCallAppeared(cfg_.pttMode == "mute",
                                cfg_.startMuted);
            muteAttempts = 0;
            outputAttempts = 0;
            logPrintf("[muse-voice][adapter:browser] call UI "
                        "appeared: start='%s' end='%s' "
                        "mute='%s' "
                        "unmute='%s' muted=%d known=%d "
                        "desiredMuted=%d outputMuted=%s\n",
                        page.startLabel.c_str(),
                        page.endLabel.c_str(),
                        page.muteLabel.c_str(),
                        page.unmuteLabel.c_str(),
                        page.muted ? 1 : 0,
                        page.mutedKnown ? 1 : 0,
                        gate.desiredKnown && gate.desiredMuted
                            ? 1 : 0,
                        page.outputMutedKnown
                            ? (page.outputMuted ? "1" : "0")
                            : "?");
            std::fflush(stdout);
        } else if (!page.inCall && prevInCall) {
            gate.onCallEnded();
            muteAttempts = 0;
            outputAttempts = 0;
        }
        prevInCall = page.inCall;
        // Log the visible button labels whenever they change
        // during a call: this is the evidence needed to fix mute
        // patterns/selectors in the config file if lookup fails.
        if (page.inCall && !page.buttons.empty() &&
            page.buttons != lastButtonsLog) {
            lastButtonsLog = page.buttons;
            logPrintf("[muse-voice][adapter:browser] buttons: %s\n",
                        page.buttons.c_str());
            std::fflush(stdout);
        }
        if (page.detail.rfind("not-found:", 0) == 0)
            logPrintf("[muse-voice][adapter:browser] %s; visible "
                        "buttons: %s\n",
                        page.detail.c_str(),
                        page.buttons.empty()
                            ? "(none)"
                            : page.buttons.c_str()),
                std::fflush(stdout);
        if (!page.pageError.empty() && !page.inCall &&
            !page.loginLikely) {
            st.error = "PAGE TIMED OUT";
            st.detail = pageReloadPending
                            ? "PAGE TIMED OUT: AUTO RELOADING (" +
                                  std::to_string(
                                      pageReloadAttempts + 1) +
                                  "/" +
                                  std::to_string(
                                      browserPageAutoReloadMaxAttempts()) +
                                  ")"
                            : "PAGE TIMED OUT: RELOAD IN "
                              "BROWSER TAB";
        } else {
            st.error.clear();
            st.detail = usingRecoveryProfile
                            ? "RECOVERY PROFILE: SIGN IN AGAIN"
                            : "";
        }
        nextRetrySeconds = 0;
        if (!detail.empty())
            logPrintf("[muse-voice][adapter:browser] %s (inCall=%d "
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
        publishChat();
        setStatus(st);
    };

    auto runAction = [&](const std::string& action) -> bool {
        cfg_.volumePercent = volumePercent_;  // b2 live volume
        std::string value, error;
        if (!cdp.evaluate(buildBrowserActionJs(action, cfg_), value,
                          error)) {
            st.connected = false;
            st.error = error;
            st.detail = "CONNECTION LOST: RECONNECTING";
            st.inCall = false;
            st.loginLikely = false;
            setStatus(st);
            chatTracker.noteDisconnected();
            if (chatTracker.enabled()) chatSwitchNeeded = true;
            publishChat();
            cdp.ws.close();
            nextConnectTry = std::chrono::steady_clock::now();
            logPrintf("[muse-voice][adapter:browser] action %s failed: "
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

    // a24: fetch the wanted avatar's pixels through the page.
    // Failure keeps the generic mark (or the previous avatar)
    // and is retried per avatarFetchDue; it never disturbs the
    // call controls.
    auto runAvatarFetch = [&]() {
        avatarTriedUrl = avatarWantedUrl;
        ++avatarAttempts;
        lastAvatarTry = std::chrono::steady_clock::now();
        std::string value, error;
        if (!cdp.evaluate(buildBrowserAvatarFetchJs(avatarWantedUrl),
                          value, error)) {
            st.avatarDiag = "AVATAR: FETCH ERROR (CDP)";
            logPrintf("[muse-voice][adapter:browser] avatar "
                        "fetch evaluate failed: %s\n",
                        error.c_str());
            std::fflush(stdout);
            setStatus(st);
            return;
        }
        AvatarImage img;
        std::string why;
        if (parseAvatarFetchResult(value, img, &why)) {
            avatarFetchedUrl = avatarWantedUrl;
            lastAvatarFetchOk = std::chrono::steady_clock::now();
            uint64_t fp = avatarFingerprint(img);
            bool changed = fp != avatarFingerprintSeen;
            if (changed) avatarSameVerifyCount = 0;
            else ++avatarSameVerifyCount;
            avatarFingerprintSeen = fp;
            if (!avatarNameKnown)
                avatarEarlyFingerprint = fp;
            int colors = 0;
            bool generic = avatarLooksGeneric(img, &colors);
            bool hinted = avatarSourceSuspectDefault(
                avatarWantedSource, "");
            // Colour count alone never condemns a fetch:
            // tagged-element pictures are accepted however
            // flat, generic low-colour ones are suspect,
            // and a suspect picture that keeps returning
            // identical is accepted after a bounded number
            // of re-checks (default-avatar users settle).
            bool sameEarly = avatarSameAsEarly(
                avatarNameKnown, fp, avatarEarlyFingerprint);
            AvatarSuspectVerdict verdict;
            {
                std::lock_guard<std::mutex> lock(
                    avatarAcceptMutex_);
                verdict = avatarAccept_.evaluate(
                    avatarNameKnown, st.museName,
                    avatarWantedSource, hinted, generic,
                    colors, sameEarly, fp);
            }
            if (verdict.newlyAccepted)
                logPrintf("[muse-voice][adapter:browser] "
                          "avatar suspect picture accepted "
                          "after bounded re-checks "
                          "(fp=%08llx reason=%s); no longer "
                          "re-checking\n",
                          (unsigned long long)(
                              fp & 0xffffffffull),
                          verdict.reason.c_str());
            st.avatar = std::make_shared<const AvatarImage>(
                std::move(img));
            st.avatarProvisional = !avatarNameKnown;
            st.avatarSuspectDefault = verdict.suspect;
            st.avatarAcceptedSuspect = verdict.acceptedSuspect;
            st.avatarSuspectReason =
                verdict.suspect ? verdict.reason : "";
            st.avatarDiag =
                st.avatarSuspectDefault
                    ? "AVATAR: SUSPECT-DEFAULT (" +
                          st.avatarSuspectReason +
                          ", re-fetching)"
                    : "AVATAR: OK (" + avatarWantedSource +
                          ", " +
                          avatarStageLabel(avatarNameKnown) +
                          ")";
            {
                std::string method = avatarFetchSource(value);
                if (!method.empty())
                    logPrintf("[muse-voice][adapter:browser] "
                                "avatar capture method: %s\n",
                                method.c_str());
            }
            logPrintf("[muse-voice][adapter:browser] avatar "
                        "fetched via %s stage=%s (%dx%d) "
                        "fp=%08llx colors=%d %s%s%s\n",
                        avatarWantedSource.c_str(),
                        avatarStageLabel(avatarNameKnown),
                        st.avatar->width, st.avatar->height,
                        (unsigned long long)(fp & 0xffffffffull),
                        colors,
                        changed ? "changed" : "same-as-before",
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
            st.avatarDiag = "AVATAR: FETCH FAILED (" + why + ")";
            logPrintf("[muse-voice][adapter:browser] avatar "
                        "fetch failed: %s (attempt %d); keeping "
                        "previous/cached icon if any\n",
                        why.c_str(), avatarAttempts);
        }
        std::fflush(stdout);
        setStatus(st);
    };

    // b2: live call-screen avatar frame for the chat-log
    // column. b4: ~10 fps, 144x192 raw RGBA; failure
    // clears the frame so the shell falls back to the
    // still avatar. Logged on transitions only.
    auto lastLiveAvatar = std::chrono::steady_clock::now() -
                          std::chrono::seconds(10);
    bool liveAvatarOk = false;
    auto runLiveAvatar = [&]() {
        lastLiveAvatar = std::chrono::steady_clock::now();
        std::string value, error;
        if (!cdp.evaluate(buildBrowserLiveAvatarJs(cfg_), value,
                          error)) {
            if (liveAvatarOk)
                logPrintf("[muse-voice][adapter:browser] live "
                          "avatar capture failed: %s\n",
                          error.c_str());
            liveAvatarOk = false;
            st.liveAvatar.reset();
            setStatus(st);
            return;
        }
        AvatarImage img;
        std::string why;
        if (parseAvatarFetchResult(value, img, &why)) {
            st.liveAvatar = std::make_shared<const AvatarImage>(
                std::move(img));
            std::string liveAvatarSource =
                avatarFetchSource(value);
            if (!liveAvatarOk)
                logPrintf("[muse-voice][adapter:browser] live "
                          "avatar capturing (%dx%d) via %s\n",
                          st.liveAvatar->width,
                          st.liveAvatar->height,
                          liveAvatarSource.c_str());
            liveAvatarOk = true;
        } else {
            if (liveAvatarOk)
                logPrintf("[muse-voice][adapter:browser] live "
                          "avatar unavailable: %s (still avatar "
                          "shown)\n",
                          why.c_str());
            liveAvatarOk = false;
            st.liveAvatar.reset();
        }
        std::fflush(stdout);
        setStatus(st);
    };

    // Chat switching: navigate to the desired chat when
    // the page is known to be elsewhere. Deferred during a
    // call (navigating would drop it; the shell ends the
    // call before a confirmed switch, so this is the race
    // guard) and during login wait.
    auto maybeChatNavigate =
        [&](std::chrono::steady_clock::time_point now) {
        if (!chatSwitchNeeded || !cdp.ws.isOpen() ||
            st.loginLikely || !chatTracker.haveCurrent() ||
            chatTracker.rowSwitchPending() ||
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
                logPrintf("[muse-voice][adapter:browser] chat "
                            "switch to %s deferred: call in "
                            "progress\n",
                          desired.empty() ? "(main)"
                                          : desired.c_str());
                std::fflush(stdout);
            }
            publishChat();
            return;
        }
        chatWaitingLogged = false;
        std::string url = effectiveUrl();
        logPrintf("[muse-voice][adapter:browser] chat switch: "
                    "%s -> %s (%s)\n",
                  chatTracker.currentId().empty()
                      ? "(main)"
                      : chatTracker.currentId().c_str(),
                  desired.empty() ? "(main)" : desired.c_str(),
                  url.c_str());
        std::fflush(stdout);
        st.chatMessages.clear();
        st.caption.clear();
        st.liveAvatar.reset();
        setStatus(st);
        if (cdp.navigateTo(url)) {
            chatTracker.beginPending(desired, nowSeconds());
            chatSwitchNeeded = false;
            chatNavAttempts = 0;
            // Poll soon to watch the landing.
            lastPoll = now -
                       std::chrono::seconds(
                           browserPollIntervalSeconds(cfg_,
                                                      false)) +
                       std::chrono::milliseconds(250);
            chatScan.requestImmediate();
        } else {
            ++chatNavAttempts;
            chatTracker.noteNavigateFailed(desired);
            if (chatNavAttempts >= 3) {
                chatSwitchNeeded = false;
                logPrintf("[muse-voice][adapter:browser] chat "
                            "switch navigate failed %d times; "
                            "giving up until next request\n",
                          chatNavAttempts);
                std::fflush(stdout);
            } else {
                chatNavRetryAt = now + std::chrono::seconds(2);
            }
        }
        publishChat();
    };

    // Chat-list discovery scan: bounded cadence tied to
    // the probe loop (5 s, 1 s while verifying a creation,
    // 10 s in a call and only until a list is known). It
    // also runs while switching is disabled, for current-
    // chat name tracking only (openList=false then: the
    // collapsed list is never clicked open). Read-only
    // script; call-button detection is untouched.
    auto runChatScan =
        [&](std::chrono::steady_clock::time_point now) {
        if (!cdp.ws.isOpen()) return;
        double nowSec = nowSeconds();
        ChatScanDecision decision = chatScan.decide(
            nowSec, true,  // scan = switching or name tracking
            pageWasUsable || avatarNameKnown, st.loginLikely,
            chatTracker.pending(), st.inCall,
            chatTracker.createInProgress());
        if (decision != ChatScanDecision::Run) {
            if (chatTracker.enabled() && !chatScan.sideKnown() &&
                decision != ChatScanDecision::NotDue &&
                nowSec - lastChatScanDecisionLog >= 15.0) {
                lastChatScanDecisionLog = nowSec;
                logPrintf("[muse-voice][adapter:browser] "
                          "chat-list scan deferred: %s "
                          "(usable=%d nameKnown=%d login=%d "
                          "pending=%d)\n",
                          decision ==
                                  ChatScanDecision::NotUsable
                              ? "page-not-usable"
                          : decision ==
                                  ChatScanDecision::Pending
                              ? "switch-pending"
                              : "in-call-known",
                          pageWasUsable ? 1 : 0,
                          avatarNameKnown ? 1 : 0,
                          st.loginLikely ? 1 : 0,
                          chatTracker.pending() ? 1 : 0);
                std::fflush(stdout);
            }
            return;
        }
        chatScan.noteScanStarted(
            nowSec, st.inCall, chatTracker.createInProgress());
        std::string value, error;
        if (!cdp.evaluate(
                buildChatListScanJs(cfg_.chatListSelector),
                value, error)) {
            logPrintf("[muse-voice][adapter:browser] chat-list "
                        "scan failed: %s\n",
                      error.c_str());
            std::fflush(stdout);
            return;
        }
        ChatListScanResult scan;
        if (!parseChatListScanResult(value, scan)) {
            logPrintf("[muse-voice][adapter:browser] chat-list "
                        "scan: bad result\n");
            std::fflush(stdout);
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
            logPrintf("[muse-voice][adapter:browser] "
                      "chat-list retained last known "
                      "entries=%d (section missing on "
                      "this page; provisional=%d)\n",
                      retainedSide,
                      chatTracker.provisionalNewChat()
                          ? 1 : 0);
            std::fflush(stdout);
        } else if (!chatTracker.retainedList() &&
                   chatRetainedLogged) {
            chatRetainedLogged = false;
            logPrintf("[muse-voice][adapter:browser] "
                      "chat-list section back; list "
                      "reconciled entries=%d\n",
                      side);
            std::fflush(stdout);
        }
        if (chatCreateQueued) chatCreatePreScanDone = true;
        std::string line = chatListScanLogLine(scan);
        if (line != lastChatScanLog || side == 0) {
            lastChatScanLog = line;
            logPrintf("[muse-voice][adapter:browser] "
                      "chat-list scan#%d %s\n",
                      chatScan.scanCount(), line.c_str());
            std::fflush(stdout);
        }
        if (verified)
            logPrintf("[muse-voice][adapter:browser] side "
                        "chat creation adopted from chat list "
                        "(current=%s name=%s bound=%s)\n",
                        chatTracker.currentId().empty()
                            ? "(row)"
                            : chatTracker.currentId().c_str(),
                        chatTracker.currentName().c_str(),
                        chatTracker.currentEntryId().empty()
                            ? "(pending)"
                            : chatTracker.currentEntryId()
                                  .c_str()),
                std::fflush(stdout);
        publishChat();
    };

    // New side chat creation: one bounded click on the +
    // beside the column toggle (the script may open a
    // collapsed sidebar once and retry). The page moves
    // to the new chat and stays: provisional current chat
    // until it joins the list (titled / 無題のスレッド).
    auto runChatCreate =
        [&](std::chrono::steady_clock::time_point now) {
        if (!chatCreateQueued) return;
        if (!chatTracker.enabled()) {
            chatCreateQueued = false;
            chatTracker.noteCreateRefused("DISABLED");
            publishChat();
            return;
        }
        if (!cdp.ws.isOpen() || st.loginLikely) {
            chatCreateQueued = false;
            chatTracker.noteCreateRefused("NOT CONNECTED");
            publishChat();
            return;
        }
        if (st.inCall) {
            chatCreateQueued = false;
            chatTracker.noteCreateRefused("IN CALL");
            logPrintf("[muse-voice][adapter:browser] create "
                        "side chat refused at execution: call "
                        "in progress\n");
            std::fflush(stdout);
            publishChat();
            return;
        }
        if (chatTracker.pending() || chatSwitchNeeded)
            return;  // let the switch land first
        if (chatTracker.entries().size() <= 1 &&
            !chatCreatePreScanDone &&
            nowSeconds() - chatCreateQueuedAt < 4.0) {
            chatScan.requestImmediate();
            return;
        }
        chatCreateQueued = false;
        std::vector<std::string> beforeIds;
        for (const ChatEntry& e : chatTracker.entries())
            beforeIds.push_back(
                e.id.empty() && !e.main ? "row:" + e.name
                                        : e.id);
        std::string returnId = chatTracker.desiredId();
        std::string value, error;
        if (!cdp.evaluate(buildCreateSideChatJs(), value,
                          error)) {
            chatTracker.noteCreateRefused("PAGE EVAL ERROR");
            logPrintf("[muse-voice][adapter:browser] create "
                        "side chat evaluate failed: %s\n",
                      error.c_str());
            std::fflush(stdout);
            publishChat();
            return;
        }
        CreateSideChatResult result;
        if (!parseCreateSideChatResult(value, result)) {
            chatTracker.noteCreateRefused("BAD RESULT");
            publishChat();
            return;
        }
        logPrintf("[muse-voice][adapter:browser] create side "
                    "chat: %s label='%s' url=%s%s%s\n",
                  result.detail.c_str(), result.label.c_str(),
                  result.url.c_str(),
                  result.candidates.empty()
                      ? ""
                      : " sidebar candidates: ",
                  result.candidates.c_str());
        std::fflush(stdout);
        if (result.loginLikely) {
            chatTracker.noteCreateRefused("LOGIN WAIT");
        } else if (result.clicked) {
            chatTracker.beginCreate(nowSeconds(), beforeIds,
                                    returnId, result.label);
            chatScan.requestImmediate();
            bool known = isMusePageUrl(result.url, cfg_.url);
            ChatPageNote note = chatTracker.notePage(
                result.url, known, nowSeconds());
            if (note.navigateBack) chatSwitchNeeded = true;
            if (note.chatChanged) {
                st.chatMessages.clear();
                st.caption.clear();
                setStatus(st);
            }
        } else {
            chatTracker.noteCreateNotFound(result.detail);
        }
        publishChat();
    };

    // Row-click switch: section rows have no DOM id, so
    // click the row and capture the id from the URL.
    auto runChatRowClick =
        [&](std::chrono::steady_clock::time_point now) {
        if (!chatRowQueued) return;
        if (!chatTracker.enabled() || !cdp.ws.isOpen() ||
            st.loginLikely) {
            chatRowQueued = false;
            chatTracker.noteRowClickFailed("NOT CONNECTED");
            publishChat();
            return;
        }
        if (st.inCall) return;  // shell ends call first
        chatRowQueued = false;
        std::string value, error;
        if (!cdp.evaluate(buildChatRowClickJs(
                              chatRowEntry.name,
                              chatRowEntry.rowText),
                          value, error)) {
            chatTracker.noteRowClickFailed("PAGE EVAL ERROR");
            logPrintf("[muse-voice][adapter:browser] chat "
                        "row click evaluate failed: %s\n",
                      error.c_str());
            std::fflush(stdout);
            publishChat();
            return;
        }
        ChatRowClickResult result;
        if (!parseChatRowClickResult(value, result)) {
            chatTracker.noteRowClickFailed("BAD RESULT");
            publishChat();
            return;
        }
        logPrintf("[muse-voice][adapter:browser] chat row "
                    "click: %s label='%s' url=%s%s%s\n",
                  result.detail.c_str(), result.label.c_str(),
                  result.url.c_str(),
                  result.candidates.empty() ? "" : " ",
                  result.candidates.c_str());
        std::fflush(stdout);
        if (result.loginLikely) {
            chatTracker.noteRowClickFailed("LOGIN WAIT");
        } else if (result.clicked) {
            chatTracker.beginPendingRow(chatRowEntry.name,
                                        nowSeconds());
            chatScan.requestImmediate();
            bool known = isMusePageUrl(result.url, cfg_.url);
            ChatPageNote note = chatTracker.notePage(
                result.url, known, nowSeconds());
            if (note.chatChanged) {
                st.chatMessages.clear();
                st.caption.clear();
                setStatus(st);
            }
        } else {
            chatTracker.noteRowClickFailed(result.detail);
        }
        publishChat();
    };

    while (!stop_) {
        AdapterEvent ev;
        bool haveEvent = false;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            // b4: 50 ms loop while a call is up so the
            // 100 ms live-frame gate can actually hit
            // ~10 fps; idle cadence unchanged. Events
            // still wake the wait immediately.
            if (cv_.wait_for(
                    lock,
                    std::chrono::milliseconds(
                        st.inCall && cfg_.detectAvatar ? 50
                                                       : 250),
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

        // Chat switching commands from the UI thread.
        for (const ChatSwitchCommand& cmd :
             chatControl_.drainCommands()) {
            switch (cmd.type) {
                case ChatSwitchCommand::Type::SetSwitching:
                    chatTracker.setKnownIds(cmd.knownIds);
                    if (chatTracker.setSwitching(cmd.enabled,
                                                 cmd.id)) {
                        chatSwitchNeeded = true;
                        chatNavAttempts = 0;
                        chatScan.requestImmediate();
                        logPrintf(
                            "[muse-voice][adapter:browser] "
                            "chat switching %s selected=%s "
                            "effective=%s\n",
                            cmd.enabled ? "enabled" : "disabled",
                            cmd.id.empty() ? "(main)"
                                           : cmd.id.c_str(),
                            effectiveUrl().c_str());
                        std::fflush(stdout);
                    }
                    break;
                case ChatSwitchCommand::Type::Switch:
                    if (!cmd.entry.main && cmd.entry.id.empty() &&
                        !cmd.entry.name.empty()) {
                        if (chatTracker.requestSwitchRow(
                                cmd.entry)) {
                            chatRowEntry = cmd.entry;
                            chatRowQueued = true;
                            logPrintf(
                                "[muse-voice][adapter:browser] "
                                "chat switch by row: %s\n",
                                cmd.entry.name.c_str());
                            std::fflush(stdout);
                        }
                        break;
                    }
                    if (chatTracker.requestSwitch(cmd.id)) {
                        chatSwitchNeeded = true;
                        chatNavAttempts = 0;
                        logPrintf(
                            "[muse-voice][adapter:browser] "
                            "chat switch requested: %s\n",
                            cmd.id.empty() ? "(main)"
                                           : cmd.id.c_str());
                        std::fflush(stdout);
                    } else {
                        logPrintf(
                            "[muse-voice][adapter:browser] "
                            "chat switch refused: %s (%s)\n",
                            cmd.id.empty() ? "(main)"
                                           : cmd.id.c_str(),
                            chatTracker.status().c_str());
                        std::fflush(stdout);
                    }
                    break;
                case ChatSwitchCommand::Type::Create:
                    chatCreateQueued = true;
                    chatCreatePreScanDone = false;
                    chatCreateQueuedAt = nowSeconds();
                    if (chatTracker.entries().size() <= 1)
                        chatScan.requestImmediate();
                    break;
                case ChatSwitchCommand::Type::Rescan:
                    chatScan.requestImmediate();
                    logPrintf("[muse-voice][adapter:browser] "
                              "chat-list rescan requested "
                              "(UI)\n");
                    std::fflush(stdout);
                    break;
            }
            publishChat();
        }
        if (chatTracker.checkTimeouts(nowSeconds()))
            publishChat();
        if (!cdp.ws.isOpen() &&
            (chatTracker.haveCurrent() ||
             chatTracker.pending())) {
            chatTracker.noteDisconnected();
            if (chatTracker.enabled()) chatSwitchNeeded = true;
            publishChat();
        }

        // a11: manual relaunch from the settings UI. Resets the
        // auto-relaunch budget; if we are already on the recovery
        // profile it stays there, otherwise the escalation below
        // re-runs from the normal profile.
        bool manualRelaunch = relaunchRequested_.exchange(false);
        // b7: a call starting while the browser is not
        // connected must launch/connect it, not drop the
        // event: remember the desired call/mic state (the
        // enforcement below converges once the page is up)
        // and reset the launch budget so this attempt is
        // not blocked by earlier failures or auto-launch
        // being off. ConversationStopped likewise cancels a
        // pending start. The event is then handled here and
        // skipped by the connected-event branch below.
        bool eventHandled = false;
        bool callStartLaunch = false;
        if (haveEvent && !cdp.ws.isOpen() &&
            (ev == AdapterEvent::ConversationStarted ||
             ev == AdapterEvent::ConversationStopped)) {
            gate.onEvent(ev, cfg_.pttMode == "mute",
                         cfg_.startMuted);
            callGate.want(
                ev == AdapterEvent::ConversationStarted);
            callGaveUpLogged = false;
            syncCallStatus();
            eventHandled = true;
            if (ev == AdapterEvent::ConversationStarted) {
                callStartLaunch = true;
                launchAttempts = 0;
                connectFailures = 0;
                cdpStuckFailures = 0;
                cdpStuckRestartAttempts = 0;
                resetPageReload();
                nextConnectTry = now;
                logPrintf(
                    "[muse-voice][adapter:browser] call start "
                    "while not connected (%s): launching / "
                    "connecting browser\n",
                    st.error.c_str());
                std::fflush(stdout);
            }
            setStatus(st);
        }
        if (manualRelaunch) {
            // Pressing RELAUNCH while the port stayed closed
            // through earlier launches means the profile is held
            // by a process without a debug port: escalate to the
            // recovery profile right away instead of repeating
            // the same no-op launch.
            if (!usingRecoveryProfile && launchAttempts >= 1 &&
                st.error == "PORT CLOSED") {
                usingRecoveryProfile = true;
                logPrintf(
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
            cdpStuckFailures = 0;
            cdpStuckRestartAttempts = 0;
            resetPageReload();
            chatTracker.noteDisconnected();
            if (chatTracker.enabled()) chatSwitchNeeded = true;
            publishChat();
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
                std::ifstream f(fsPathUtf8(target.profileDir +
                                "/DevToolsActivePort"));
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
            if (cdp.attach(target.debugPort, effectiveUrl(),
                           error, chatTracker.enabled(),
                           chatTracker.selectedId())) {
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
                logPrintf(
                    "[muse-voice][adapter:browser] HTTP discovery "
                    "failed (%s); trying browser-level WS from "
                    "DevToolsActivePort (port %d, path %s)\n",
                    error.c_str(), wsPort, recordedWsPath.c_str());
                std::fflush(stdout);
                std::string wsError;
                if (cdp.attachViaBrowserWs(
                        wsPort, recordedWsPath, effectiveUrl(),
                        wsError, chatTracker.enabled(),
                        chatTracker.selectedId())) {
                    connectedPort = wsPort;
                } else {
                    logPrintf(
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
                    if (!CdpClient::probeMusePage(
                            candidates[i], effectiveUrl(),
                            chatTracker.enabled(),
                            chatTracker.selectedId()))
                        continue;
                    std::string altError;
                    if (cdp.attach(candidates[i],
                                   effectiveUrl(), altError,
                                   chatTracker.enabled(),
                                   chatTracker.selectedId())) {
                        connectedPort = candidates[i];
                        logPrintf(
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
                cdpStuckFailures = 0;
                cdpStuckRestartAttempts = 0;
                st.connected = true;
                st.error.clear();
                st.detail =
                    usingRecoveryProfile
                        ? "RECOVERY PROFILE: SIGN IN AGAIN"
                        : (connectedPort != target.debugPort
                               ? "EXISTING BROWSER, PORT " +
                                     std::to_string(connectedPort)
                               : "");
                nextRetrySeconds = 0;
                setStatus(st);
                // Note: --lang only takes effect when the
                // browser process starts. If this connection
                // reused an already-running dedicated
                // browser, its UI language stays whatever it
                // was launched with until that browser is
                // restarted; we deliberately do not kill it
                // just to apply a language change.
                logPrintf("[muse-voice][adapter:browser] connected "
                            "to %s on port %d (browser UI language "
                            "is set at browser launch; an "
                            "already-running browser keeps its "
                            "language until restarted)\n",
                            browser.label().c_str(),
                            connectedPort);
                std::fflush(stdout);
                if (chatTracker.enabled()) {
                    chatSwitchNeeded = true;
                    chatScan.requestImmediate();
                }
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
                    cfg_, manualRelaunch || callStartLaunch,
                    launchAttempts, sinceLaunch);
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
                // Escalation the a12 wait lacked: CDP that
                // keeps timing out (the panel/dashboard
                // timeout display) never recovered, because
                // every retry hit the same stuck endpoint
                // and relaunch stayed suppressed. After a
                // bounded wait, terminate only the dedicated
                // profile's browser (login profile kept)
                // and relaunch it; if nothing could be
                // terminated (Windows no-op / no match),
                // fall back to the recovery profile once.
                bool cdpStuckRestart = false;
                if (tcpAnsweredButCdpStuck) {
                    if (cdpStuckFailures == 0)
                        cdpStuckSince = now;
                    ++cdpStuckFailures;
                    int stuckSeconds =
                        (int)std::chrono::duration_cast<
                            std::chrono::seconds>(now -
                                                  cdpStuckSince)
                            .count();
                    if (cfg_.autoLaunch &&
                        browserCdpStuckRestartDue(
                            cdpStuckFailures, stuckSeconds,
                            cdpStuckRestartAttempts)) {
                        ++cdpStuckRestartAttempts;
                        cdpStuckFailures = 0;
                        int killed =
                            terminateBrowsersForProfiles(
                                {target.profileDir});
                        logPrintf(
                            "[muse-voice][adapter:browser] "
                            "CDP stuck (%s) for %ds: "
                            "terminated %d dedicated-profile "
                            "browser process(es), restarting "
                            "(attempt %d/2)\n",
                            error.c_str(), stuckSeconds, killed,
                            cdpStuckRestartAttempts);
                        std::fflush(stdout);
                        if (killed == 0 &&
                            !usingRecoveryProfile) {
                            usingRecoveryProfile = true;
                            logPrintf(
                                "[muse-voice][adapter:browser] "
                                "nothing terminated; switching "
                                "to recovery profile %s on "
                                "port %d (sign-in required)\n",
                                browserRecoveryProfileDir(browser)
                                    .c_str(),
                                browserRecoveryDebugPort(browser));
                            std::fflush(stdout);
                        }
                        launchAttempts = 0;
                        mayRelaunch = true;
                        cdpStuckRestart = true;
                    }
                } else {
                    cdpStuckFailures = 0;
                }
                (void)cdpStuckRestart;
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
                    logPrintf(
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
                nextRetrySeconds = delay;
                if (mayRelaunch) {
                    ResolvedBrowser launchTarget = browser;
                    if (usingRecoveryProfile) {
                        launchTarget.profileDir =
                            browserRecoveryProfileDir(browser);
                        launchTarget.debugPort =
                            browserRecoveryDebugPort(browser);
                    }
                    std::string launchError;
                    // Pick up a UI-language change made
                    // since this adapter was created, so
                    // this launch gets the current --lang.
                    cfg_.uiLanguage =
                        uiLanguageJapanese_ ? "ja" : "en";
                    if (launchBrowserProcess(cfg_, launchTarget,
                                             launchError)) {
                        ++launchAttempts;
                        lastLaunch = now;
                        st.browserLaunched = true;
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
                        nextRetrySeconds = 2;
                    } else {
                        st.error = launchError;
                        st.detail =
                            "LAUNCH FAILED: CHECK KIND/EXE";
                    }
                } else if (!cfg_.autoLaunch && !manualRelaunch &&
                           !callStartLaunch) {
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
                        "CDP TIMEOUT P" +
                        std::to_string(target.debugPort) +
                        ": RETRYING, AUTO RESTART IF STUCK";
                } else if (error == "NO PAGE TAB") {
                    st.detail =
                        "TAB CLOSED: RELAUNCH = NEW TAB";
                } else {
                    st.detail = "RETRY IN " +
                                std::to_string(delay) + "S (TRY " +
                                std::to_string(connectFailures) +
                                ")";
                }
                logPrintf(
                    "[muse-voice][adapter:browser] connect failed: "
                    "%s (try %d, launches %d, next in %ds) %s\n",
                    error.c_str(), connectFailures, launchAttempts,
                    nextRetrySeconds, st.detail.c_str());
                std::fflush(stdout);
                setStatus(st);
            }
        } else if (!cdp.ws.isOpen()) {
            // Keep the countdown honest between attempts.
            int remain = (int)std::chrono::duration_cast<
                std::chrono::seconds>(nextConnectTry - now).count();
            if (remain != nextRetrySeconds && remain >= 0) {
                nextRetrySeconds = remain;
                setStatus(st);
            }
        }

        if (eventHandled) {
            // Desired state recorded above (b7).
        } else if (haveEvent && cdp.ws.isOpen() && st.loginLikely) {
            // Login wait: never click anything on the sign-in page.
            // The in-page script guards this too; dropping here
            // also avoids a pointless CDP round-trip per press.
            logPrintf("[muse-voice][adapter:browser] event %s ignored: "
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
            logPrintf("[muse-voice][adapter:browser] event %s "
                        "(inCall=%d muted=%d known=%d "
                        "desiredMuted=%s)\n",
                        toString(ev), st.inCall ? 1 : 0,
                        st.muted ? 1 : 0, st.mutedKnown ? 1 : 0,
                        gate.desiredKnown
                            ? (gate.desiredMuted ? "1" : "0")
                            : "-");
            std::fflush(stdout);
            // a38: record the desired call state; enforcement
            // below converges the page to it with retries (a
            // single dropped/failed click used to leave the
            // call running with the app toggle already flipped).
            switch (ev) {
                case AdapterEvent::ConversationStarted:
                    // a13: no unmute here. In PTT mode the gate
                    // wants muted and enforcement applies it once
                    // the call UI exists; a12 unmuted an already
                    // open call, defeating push-to-talk.
                    callGate.want(true);
                    callGaveUpLogged = false;
                    break;
                case AdapterEvent::ConversationStopped:
                    callGate.want(false);
                    callGaveUpLogged = false;
                    break;
                case AdapterEvent::TalkStarted:
                    if (cfg_.pttMode == "mute" && !st.inCall) {
                        callGate.want(true);
                        callGaveUpLogged = false;
                    }
                    break;
                case AdapterEvent::TalkStopped:
                    // Handled by gate enforcement below, which
                    // also covers "call UI not up yet" and clicks
                    // that did not register.
                    break;
            }
            syncCallStatus();
            setStatus(st);
        } else if (haveEvent) {
            logPrintf("[muse-voice][adapter:browser] event %s dropped: "
                        "browser not connected (%s)\n",
                        toString(ev), st.error.c_str());
            std::fflush(stdout);
        }

        // b4: manual avatar re-fetch (settings UI): rescan
        // + re-fetch at once, at the current stage (named
        // stays named; same-as-early suspicion is kept, so
        // a default picture is never fixed by this).
        if (avatarRefetchRequested_.exchange(false)) {
            avatarFetchedUrl.clear();
            avatarTriedUrl.clear();
            avatarAttempts = 0;
            avatarRescanPending = true;
            lastPoll = now - std::chrono::seconds(10);
            lastAvatarFetchOk = now;
            st.avatarDiag = "AVATAR: RE-FETCHING...";
            setStatus(st);
            logPrintf("[muse-voice][adapter:browser] avatar "
                        "manual re-fetch: rescan queued "
                        "(stage=%s)\n",
                        avatarStageLabel(avatarNameKnown));
            std::fflush(stdout);
        }

        maybeChatNavigate(now);
        runChatRowClick(now);
        runChatCreate(now);

        // Due page-error auto-reload: re-navigate the same
        // tab to the Muse URL (login profile untouched).
        // Never during a call or sign-in; a failed navigate
        // drops the socket so the reconnect loop takes over.
        if (pageReloadPending && cdp.ws.isOpen() &&
            now >= nextPageReloadAt) {
            pageReloadPending = false;
            if (st.inCall || st.loginLikely) {
                logPrintf("[muse-voice][adapter:browser] auto "
                          "reload cancelled (inCall=%d "
                          "login=%d)\n",
                          st.inCall ? 1 : 0,
                          st.loginLikely ? 1 : 0);
                std::fflush(stdout);
            } else {
                ++pageReloadAttempts;
                logPrintf("[muse-voice][adapter:browser] auto "
                          "reload attempt %d/%d (%s)\n",
                          pageReloadAttempts,
                          browserPageAutoReloadMaxAttempts(),
                          pageReloadReason.c_str());
                std::fflush(stdout);
                st.error = "PAGE TIMED OUT";
                st.detail = "PAGE TIMED OUT: AUTO RELOADING";
                setStatus(st);
                if (!cdp.navigateTo(effectiveUrl())) {
                    cdp.ws.close();
                    st.connected = false;
                    st.error = "CONNECTION LOST";
                    st.detail = "CONNECTION LOST: RECONNECTING";
                    nextConnectTry = now;
                    setStatus(st);
                } else if (chatTracker.enabled()) {
                    chatTracker.beginPending(
                        chatTracker.desiredId(), nowSeconds());
                    publishChat();
                }
                lastPoll = now;
            }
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
            runAction(avatarRescanPending ? "state-rescan"
                                          : "state");
            avatarRescanPending = false;
        }
        runChatScan(now);

        // b3: periodic avatar verification (suspect
        // default pictures soon, accepted ones rarely):
        // rescan + re-fetch even if the URL never changes.
        if (cdp.ws.isOpen() && !st.loginLikely &&
            cfg_.detectAvatar &&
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
            lastAvatarFetchOk = now;  // one verify per delay
            if (st.avatarSuspectDefault)
                logPrintf("[muse-voice][adapter:browser] "
                            "avatar verify re-fetch (suspect "
                            "default: %s)\n",
                            st.avatarSuspectReason.c_str());
            else if (!st.avatar)
                logPrintf("[muse-voice][adapter:browser] "
                            "avatar still missing; rescanning "
                            "(keeping cached/recovered icon "
                            "if any)\n");
        }

        // a24: avatar fetch, once a candidate is known and the
        // connection is up (never during login wait).
        if (cdp.ws.isOpen() && !st.loginLikely &&
            avatarFetchDue(
                avatarWantedUrl, avatarFetchedUrl, avatarTriedUrl,
                avatarAttempts,
                (int)std::chrono::duration_cast<std::chrono::seconds>(
                    now - lastAvatarTry)
                    .count()))
            runAvatarFetch();

        // a38 call-gate enforcement (see CallGate).
        if (cdp.ws.isOpen() && !st.loginLikely) {
            CallAction cact =
                callGateAction(callGate, st.inCall, st.loginLikely);
            if (cact != CallAction::None &&
                now - lastCallEnforce >
                    std::chrono::milliseconds(700)) {
                lastCallEnforce = now;
                callGate.noteDispatched(
                    cact == CallAction::ClickStart);
                syncCallStatus();
                logPrintf("[muse-voice][adapter:browser] "
                            "enforcing call %s (attempt %d, page "
                            "inCall=%d)\n",
                            cact == CallAction::ClickEnd ? "end"
                                                         : "start",
                            callGate.attempts,
                            st.inCall ? 1 : 0);
                std::fflush(stdout);
                runAction(cact == CallAction::ClickEnd ? "end"
                                                       : "start");
            } else if (cact == CallAction::None &&
                       callGate.desiredKnown &&
                       st.inCall != callGate.desiredInCall &&
                       callGate.attempts >= 6 &&
                       !callGaveUpLogged) {
                callGaveUpLogged = true;
                syncCallStatus();
                setStatus(st);
                logPrintf("[muse-voice][adapter:browser] call %s "
                            "gave up after %d attempts (page "
                            "inCall=%d)\n",
                            callGate.desiredInCall ? "start" : "end",
                            callGate.attempts,
                            st.inCall ? 1 : 0);
                std::fflush(stdout);
            }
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
                logPrintf("[muse-voice][adapter:browser] enforcing "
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
            // Mic-gate state is log-only: it used to be the
            // settings detail line ("MIC OPEN (TALK)" under
            // the Browser tab note), which read as debug text.
            // The wrist panel / Call tab already show the mic
            // state; transitions stay in the log for triage.
            std::string micLabel = micGateStateLabel(
                gate, st.mutedKnown, st.muted);
            if (!micLabel.empty() &&
                micLabel != lastMicGateLabel) {
                lastMicGateLabel = micLabel;
                logPrintf("[muse-voice][adapter:browser] "
                          "mic gate: %s (page muted=%d "
                          "known=%d attempts=%d)\n",
                          micLabel.c_str(),
                          st.muted ? 1 : 0,
                          st.mutedKnown ? 1 : 0,
                          muteAttempts);
                std::fflush(stdout);
            }
            // a39: if the call-audio output reads muted,
            // unmute it (a38 could leave it muted; see probe
            // isOutputMute). Capped like mic enforcement.
            if (st.outputMutedKnown && st.outputMuted &&
                volumePercent_ > 0 &&  // b2: 0% means silence
                outputAttempts < 3 &&
                now - lastOutputEnforce >
                    std::chrono::milliseconds(700)) {
                lastOutputEnforce = now;
                ++outputAttempts;
                logPrintf("[muse-voice][adapter:browser] "
                            "enforcing output unmute (attempt "
                            "%d)\n",
                            outputAttempts);
                std::fflush(stdout);
                runAction("output-unmute");
            }
        }

        // b2: live avatar frame, lowest priority in the
        // loop (after call/mute enforcement), ~10 fps
        // while a call is up (b4). Never during login wait.
        if (cdp.ws.isOpen() && st.inCall && !st.loginLikely &&
            cfg_.detectAvatar &&
            liveAvatarDue((int)std::chrono::duration_cast<
                              std::chrono::milliseconds>(
                              now - lastLiveAvatar)
                              .count()))
            runLiveAvatar();
    }
    cdp.ws.close();
}

}  // namespace muse_voice
