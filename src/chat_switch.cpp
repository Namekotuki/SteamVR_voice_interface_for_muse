#include "muse_voice/chat_switch.hpp"
#include "muse_voice/json.hpp"
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>

namespace muse_voice {
namespace {

bool isIdChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '-' || c == '_';
}

std::string trimCopy(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

// Collapse ASCII whitespace and cap the byte length without
// splitting a UTF-8 sequence (chat names may be Japanese).
std::string cleanName(const std::string& s, size_t maxBytes) {
    std::string out;
    bool space = false;
    for (char c : s) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            space = !out.empty();
            continue;
        }
        if (space) out += ' ';
        space = false;
        out += c;
    }
    if (out.size() > maxBytes) {
        out.resize(maxBytes);
        while (!out.empty() &&
               ((unsigned char)out.back() & 0xC0) == 0x80)
            out.pop_back();
        if (!out.empty() &&
            ((unsigned char)out.back() & 0xC0) == 0xC0)
            out.pop_back();
        out = trimCopy(out);
    }
    return out;
}

std::string shortId(const std::string& id) {
    if (id.empty()) return "main";
    return id.size() > 8 ? id.substr(0, 8) : id;
}

double steadySeconds() {
    return std::chrono::duration<double>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// Shared in-page helpers for the discovery and creation
// scripts. Login-wait rules match the main probe: a cheap
// sign-in check first, and no scanning/clicking while the
// user may be typing credentials.
const char* kChatProbeHelpersJs = R"JS(
function norm(s){ return (s||'').replace(/\s+/g,' ').trim(); }
function normLow(s){ return norm(s).toLowerCase(); }
function visible(el){
  if(!el||el.disabled) return false;
  if(el.getAttribute&&el.getAttribute('aria-disabled')==='true')
    return false;
  return !!(el.getClientRects&&el.getClientRects().length>0);
}
function loginForm(){
  var url=location.href.toLowerCase();
  if(url.indexOf('login')>=0||url.indexOf('sign-in')>=0||
     url.indexOf('signin')>=0||url.indexOf('/auth')>=0)
    return true;
  try{
    var el=document.querySelector(
      'input[type="email"],input[type="password"],'+
      'input[autocomplete="email"],'+
      'input[autocomplete="username"]');
    return !!el&&el.getClientRects&&
      el.getClientRects().length>0;
  }catch(e){ return false; }
}
var NAV_LABELS=['feed','ideas','goals','library','settings',
  'home','search','menu','profile','tasks','task','activity',
  'notifications','フィード','アイデア','目標','ライブラリ',
  '設定','ホーム','検索','メニュー','プロフィール','タスク',
  'アクティビティ','通知'];
function excludedLabel(name){
  var l=normLow(name).replace(/\s+\d+$/,'');
  return NAV_LABELS.indexOf(l)>=0;
}
function actionLabel(name){
  var l=normLow(name);
  if(!l) return true;
  if(l==='+'||l==='＋') return true;
  var acts=['new chat','new side chat','create side chat',
    '新しいチャット','新しいサイドチャット','チャットを作成',
    'サイドチャットを作成','call','talk','mute','unmute',
    '通話','ミュート','close','back','閉じる','戻る',
    'メインチャットに戻る','back to main chat',
    'return to main chat',
    'サイドチャットオプション','side chat options',
    'サイドチャットを折りたたむ','サイドチャットを展開',
    'サイドチャット一覧を閉じる','サイドチャット一覧を開く',
    'collapse side chats','expand side chats',
    'hide side chats','show side chats'];
  for(var i=0;i<acts.length;i++)
    if(l===acts[i]) return true;
  return false;
}
function cleanChatName(s){
  s=norm(s);
  // Only an explicit "label:" prefix is decoration. A
  // title may itself contain サイドチャット (device log
  // 2026-12-27: 新しいサイドチャットをテストする), so
  // never strip that word from a name.
  s=s.replace(/^(open chat|open side chat|side chat)[:：]\s*/i,'');
  s=s.replace(/^chat:\s*/i,'');
  s=s.replace(/^(チャット|サイドチャット)を開く[:：]\s*/,'');
  s=stripTimeSuffix(s);
  if(s.length>80) s=s.slice(0,80).trim();
  return s;
}
function nameOf(el){
  var cands=[];
  function add(s){
    s=cleanChatName(s||'');
    if(s&&cands.indexOf(s)<0) cands.push(s);
  }
  if(el.getAttribute) add(el.getAttribute('aria-label'));
  add(el.title);
  add(el.textContent);
  var best='';
  for(var i=0;i<cands.length;i++){
    if(excludedLabel(cands[i])) continue;
    if(!best||cands[i].length<best.length) best=cands[i];
  }
  return best;
}
function labelOf(el){
  var src=[];
  if(el.getAttribute) src.push(el.getAttribute('aria-label')||'');
  src.push(el.title||'');
  src.push(el.textContent||'');
  var best='';
  for(var i=0;i<src.length;i++){
    var s=norm(src[i]);
    if(s&&(!best||s.length<best.length)) best=s;
  }
  return best;
}
var THREAD_RE=/\/thread\/([A-Za-z0-9_-]{1,128})/;
var UUID_RE=/[0-9a-fA-F]{8}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{4}-[0-9a-fA-F]{12}/;
function idFromValue(v){
  if(!v) return '';
  var m=String(v).match(THREAD_RE);
  if(m) return m[1];
  return '';
}
function extractId(el){
  // 1. Own / descendant anchor href with /thread/<id>.
  try{
    var href=(el.getAttribute&&el.getAttribute('href'))||'';
    var id=idFromValue(href)||idFromValue(el.href||'');
    if(id) return id;
    if(el.querySelector){
      var a=el.querySelector('a[href*="/thread/"]');
      if(a){
        id=idFromValue(a.getAttribute('href')||'')||
           idFromValue(a.href||'');
        if(id) return id;
      }
    }
  }catch(e){}
  // 2. Any attribute: /thread/ pattern anywhere; a bare
  // UUID / token only from attributes that name a thread,
  // chat or conversation (a random data-* UUID is as likely
  // an avatar or message id as a chat id).
  try{
    var attrs=el.attributes||[];
    for(var i=0;i<attrs.length;i++){
      var an=(attrs[i].name||'').toLowerCase();
      var av=attrs[i].value||'';
      var tid=idFromValue(av);
      if(tid) return tid;
      if(/(thread|chat|conversation)/.test(an)){
        var um=av.match(UUID_RE);
        if(um) return um[0];
        var tok=norm(av);
        if(/^[A-Za-z0-9_-]{4,128}$/.test(tok)&&
           /(^|[-_])id($|[-_])/.test(an))
          return tok;
      }
    }
    // Descendant data attributes (row wrapper vs inner row).
    if(el.querySelector){
      var d=el.querySelector(
        '[data-thread-id],[data-chat-id],'+
        '[data-conversation-id]');
      if(d&&d!==el){
        var did=extractIdShallow(d);
        if(did) return did;
      }
    }
  }catch(e){}
  // 3. Bounded outerHTML thread pattern (onclick handlers,
  // inline JSON, etc.). No bare-UUID scan here: see above.
  try{
    var html=(el.outerHTML||'').slice(0,4000);
    var hm=html.match(THREAD_RE);
    if(hm) return hm[1];
  }catch(e){}
  return '';
}
function extractIdShallow(el){
  var attrs=el.attributes||[];
  for(var i=0;i<attrs.length;i++){
    var an=(attrs[i].name||'').toLowerCase();
    var av=attrs[i].value||'';
    var tid=idFromValue(av);
    if(tid) return tid;
    if(/(thread|chat|conversation)/.test(an)){
      var um=av.match(UUID_RE);
      if(um) return um[0];
      var tok=norm(av);
      if(/^[A-Za-z0-9_-]{4,128}$/.test(tok)) return tok;
    }
  }
  return '';
}
function inSidebarChrome(el){
  var node=el,depth=0;
  while(node&&depth<12){
    var tag=(node.tagName||'').toLowerCase();
    var role=(node.getAttribute&&
      node.getAttribute('role')||'').toLowerCase();
    if(tag==='aside'||tag==='nav'||
       role==='navigation'||role==='complementary')
      return true;
    var h='';
    try{
      h=((typeof node.className==='string'?node.className:'')+
        ' '+(node.id||'')+' '+
        (node.getAttribute&&
          (node.getAttribute('data-testid')||'')||'')+' '+
        (node.getAttribute&&
          (node.getAttribute('aria-label')||'')||''))
        .toLowerCase();
    }catch(e){}
    if(/(sidebar|side-panel|chat-list|thread-list|conversation-list|history)/.test(h))
      return true;
    node=node.parentElement; depth++;
  }
  return false;
}
function stripTimeSuffix(s){
  s=norm(s);
  // Iterate: the unread marker and the relative time
  // appear in either order (名前未読のアップデート2h,
  // 名前2h未読のアップデートたった今), so one pass of
  // each pattern is not enough (user report 2026-12-27:
  // 未読のアップデート stuck to the display name).
  for(var i=0;i<6;i++){
    var before=s;
    s=s.replace(/\s*(未読のアップデート|未読の更新|unread updates?)\s*$/i,'');
    s=s.replace(/\s*(たった今|just now)$/i,'');
    s=s.replace(/\s*\d+\s*(m|h|d|w|mo|y|min|mins|minute|minutes|hour|hours|day|days|week|weeks|month|months|year|years|分|時間|日|週間|か月|ヶ月|年)\s*(前|ago)?$/i,'');
    // Weekday / date decoration for chats updated days
    // ago (device log 2026-12-27: 確認Sat). Anchored at
    // the end, so weekday words inside a title survive.
    // Attached to a non-letter or a separate trailing
    // token only, so e.g. a title ending in a longer
    // word containing "sat" is untouched.
    s=s.replace(/([\s\u3000]|[^\x00-\x7F]|\d|[^\w])\s*(mon|monday|tue|tues|tuesday|wed|wednesday|thu|thur|thurs|thursday|fri|friday|sat|saturday|sun|sunday)\.?$/i,
      function(m,p1){ return /[\s\u3000]/.test(p1)?'':p1; });
    s=s.replace(/\s*[月火水木金土日]曜日?$/,'');
    s=s.replace(/\s*\d{1,4}\/\d{1,2}(\/\d{1,2})?$/,'');
    s=s.replace(/\s*\d{1,2}月\d{1,2}日$/,'');
    s=s.replace(/\s*(jan|january|feb|february|mar|march|apr|april|may|jun|june|jul|july|aug|august|sep|sept|september|oct|october|nov|november|dec|december)\.?\s+\d{1,2}(st|nd|rd|th)?(,?\s*\d{4})?$/i,'');
    s=norm(s);
    if(!s) s=before;  // title was only the decoration
    if(s===before) break;
  }
  return norm(s);
}
function hasTimeSuffix(s){
  return stripTimeSuffix(s)!==norm(s);
}
function rowRawOf(el){
  var cands=[];
  function add(v){ v=norm(v||''); if(v&&cands.indexOf(v)<0) cands.push(v); }
  if(el.getAttribute) add(el.getAttribute('aria-label'));
  add(el.title);
  add(el.textContent);
  var best='';
  for(var i=0;i<cands.length;i++){
    if(cands[i].length>160) continue;
    if(!best||cands[i].length>best.length) best=cands[i];
  }
  return best;
}
function sectionEndLabel(raw){
  var l=normLow(raw);
  // A row carrying a relative-time suffix is a chat,
  // whatever its title says.
  if(hasTimeSuffix(raw)) return false;
  // The back-to-main button sits after the rows in DOM
  // order and was listed as a chat (device log
  // 2026-12-27); it also ends the section.
  if(l==='メインチャットに戻る'||
     l==='back to main chat'||
     l==='return to main chat') return true;
  var ends=['その他のスレッドアクション','その他のオプション',
    '招待','other thread actions','invite','チャット','chat',
    'muse ネットワーク','スペースを作成'];
  if(ends.indexOf(l)>=0) return true;
  if(l.indexOf('チャットとサイドチャットを開く')>=0) return true;
  if(l.indexOf('open chats and side chats')>=0) return true;
  return excludedLabel(raw);
}
function rectOf(el){
  try{
    var r=el.getBoundingClientRect();
    return {x:r.left,y:r.top,w:r.width,h:r.height,
            cx:r.left+r.width/2,cy:r.top+r.height/2};
  }catch(e){ return {x:0,y:0,w:0,h:0,cx:0,cy:0}; }
}
function isPlusLabel(l){
  // Exact label only: a chat titled e.g.
  // 新しいサイドチャットをテストする merely starts with
  // the create label and must stay an entry (device log
  // 2026-12-27 scan#20, where substring matching marked
  // the row [create+] and dropped it).
  return l==='+'||l==='＋'||l==='plus'||
    l==='新しいサイドチャット'||
    l==='サイドチャットを作成'||
    l==='new side chat'||
    l==='create side chat';
}
// Section controls that must never become chat entries:
// the collapse/expand toggle of the side-chat column
// (device report 2026-12-27: directly below the main
// chat row, with the + create button to its right) and
// the options button. Identification is positional /
// aria-based, never title substring: a chat title may
// contain サイドチャット.
function isSectionControl(el,raw){
  // Rows carry a relative-time suffix; controls do not.
  // That, not the title text, decides: titles containing
  // サイドチャット are entries.
  if(hasTimeSuffix(raw||'')) return false;
  var l=normLow(raw||labelOf(el));
  if(l==='サイドチャットオプション'||
     l==='side chat options'||l==='side chats options')
    return true;
  if(l==='メインチャットに戻る'||
     l==='back to main chat'||
     l==='return to main chat') return true;
  if(isPlusLabel(l)) return true;
  if(el.getAttribute&&
     el.getAttribute('aria-expanded')!==null&&
     (l===''||l.length<=2||
      l.indexOf('チャット')>=0||l.indexOf('chat')>=0))
    return true;
  var toggles=['サイドチャットを折りたたむ',
    'サイドチャットを展開','サイドチャット一覧を閉じる',
    'サイドチャット一覧を開く','collapse side chats',
    'expand side chats','hide side chats',
    'show side chats'];
  if(toggles.indexOf(l)>=0) return true;
  return false;
}
function currentHintOf(el){
  try{
    if(el.getAttribute){
      var ac=el.getAttribute('aria-current');
      if(ac&&ac!=='false') return true;
      if(el.getAttribute('aria-selected')==='true')
        return true;
      var da=el.getAttribute('data-active')||
             el.getAttribute('data-selected')||
             el.getAttribute('data-current');
      if(da==='true'||da==='1') return true;
    }
    var cls=(typeof el.className==='string'?el.className:'')
      .toLowerCase();
    if(/(^|[\s_-])(active|selected|current)([\s_-]|$)/.test(cls))
      return true;
  }catch(e){}
  return false;
}
function sideChatSection(){
  var els=Array.prototype.slice.call(document.querySelectorAll(
    'button,[role="button"],a,[role="menuitem"],h1,h2,h3,h4,[role="heading"]'))
    .filter(visible).slice(0,800);
  var header=-1;
  for(var i=0;i<els.length;i++){
    var l=normLow(labelOf(els[i]));
    if(l==='サイドチャット'||l==='side chats'||
       l==='サイドチャット一覧'||l==='side chat'){
      header=i; break;
    }
  }
  var out={found:header>=0,headerLabel:'',rows:[],mainRow:null,
           endLabel:'',near:[],headerEl:null,toggleEl:null,
           createEl:null,optionsEl:null};
  if(header<0) return out;
  out.headerEl=els[header];
  out.headerLabel=labelOf(els[header]).slice(0,40);
  var headerRect=rectOf(els[header]);
  // Identify the column controls around the header by
  // geometry + label: the collapse toggle sits in the
  // header band (below the main row), the + create
  // button is to its right in the same band. DOM order
  // alone mislabels them (the toggle was listed as a
  // chat), so position relative to the header decides.
  for(var n=Math.max(0,header-4);
      n<Math.min(els.length,header+6);n++){
    var el=els[n];
    var raw=labelOf(el);
    var ll=normLow(raw);
    var r=rectOf(el);
    var sameBand=headerRect.h>0&&
      Math.abs(r.cy-headerRect.cy)<=
        Math.max(headerRect.h,r.h)*0.75+4;
    if(ll==='サイドチャットオプション'||
       ll==='side chat options')
      out.optionsEl=el;
    // Exact create label AND header-band geometry AND
    // no time suffix: the + sits right of the toggle in
    // the header band (small icon button), while a chat
    // row below the band is wide and time-suffixed.
    if(el!==els[header]&&isPlusLabel(ll)&&
       !hasTimeSuffix(raw)&&sameBand&&
       r.cx>=headerRect.cx&&
       (r.w<=64||r.x>=headerRect.x+headerRect.w-8))
      out.createEl=el;
    if(sameBand&&
       (el===els[header]||
        (el.getAttribute&&
         el.getAttribute('aria-expanded')!==null)||
        /(折りたたむ|展開|collapse|expand)/.test(ll)))
      out.toggleEl=el;
  }
  // Controls near the header, for create-button diagnosis.
  for(var n2=Math.max(0,header-3);
      n2<Math.min(els.length,header+4);n2++){
    var el2=els[n2];
    var desc=labelOf(el2).slice(0,40);
    var aria=el2.getAttribute?(el2.getAttribute('aria-label')||''):'';
    var ttl=el2.title||'';
    var cls=(typeof el2.className==='string'?el2.className:'')
      .slice(0,40);
    var item=desc;
    if(aria&&aria!==desc) item+=' aria='+norm(aria).slice(0,40);
    if(ttl&&ttl!==desc) item+=' title='+norm(ttl).slice(0,40);
    if(el2.getAttribute&&
       el2.getAttribute('aria-expanded')!==null)
      item+=' expanded='+
        el2.getAttribute('aria-expanded');
    if(el2===out.createEl) item+=' [create+]';
    if(el2===out.toggleEl) item+=' [toggle]';
    if(cls) item+=' class='+cls;
    if(item&&out.near.indexOf(item)<0) out.near.push(item);
  }
  // Main-chat row just before the header.
  for(var m=header-1;m>=Math.max(0,header-4);m--){
    var mraw=rowRawOf(els[m]);
    var mname=stripTimeSuffix(mraw);
    if(mname==='メインチャット'||normLow(mname)==='main chat'){
      out.mainRow={el:els[m],raw:mraw,name:mname,id:'',
                   current:currentHintOf(els[m])};
      break;
    }
  }
  for(var r2=header+1;r2<els.length&&out.rows.length<100;r2++){
    var rowEl=els[r2];
    var raw2=rowRawOf(rowEl);
    if(!raw2) continue;
    if(sectionEndLabel(raw2)){ out.endLabel=raw2.slice(0,40); break; }
    // Never list the column controls as chats: the
    // collapse toggle, the + create button, options.
    if(rowEl===out.toggleEl||rowEl===out.createEl||
       rowEl===out.optionsEl) continue;
    if(isSectionControl(rowEl,raw2)) continue;
    var name=stripTimeSuffix(raw2);
    if(!name||name.length>80) continue;
    // A second bare section word is the toggle label,
    // not a chat; symbol-only rows are chevron toggles.
    if(!hasTimeSuffix(raw2)&&
       (normLow(name)==='サイドチャット'||
        normLow(name)==='side chats'||
        normLow(name)==='side chat')) continue;
    if(name.length<=2&&!/^[A-Za-z0-9]/.test(name)&&
       !hasTimeSuffix(raw2)) continue;
    if(!hasTimeSuffix(raw2)&&actionLabel(name)) continue;
    var id='';
    try{ id=extractId(rowEl); }catch(e){}
    out.rows.push({el:rowEl,raw:raw2,name:name,id:id,
                   current:currentHintOf(rowEl)});
  }
  return out;
}
// The chat list (and its サイドチャット section) may sit
// behind a collapsed panel: device log 2026-12-26 showed
// only the Muse name in the sidebar chrome, no section
// at all, while an earlier log with the list open had
// every row. The opener is the チャット nav button whose
// label says it opens chats/side chats (mobile evidence:
// チャットチャットとサイドチャットを開く), or a chat
// control reporting aria-expanded=false. Never a call /
// mute control, never while a sign-in form is up (the
// callers check loginForm first).
function findChatListToggle(){
  var els=Array.prototype.slice.call(document.querySelectorAll(
    'button,[role="button"],a')).filter(visible).slice(0,600);
  var fallback=null;
  for(var i=0;i<els.length;i++){
    var l=normLow(labelOf(els[i]));
    if(!l||hasTimeSuffix(l)) continue;
    if(/(通話|call|mute|ミュート|talk)/.test(l)) continue;
    if(l.indexOf('サイドチャットを開く')>=0||
       l.indexOf('チャットとサイドチャット')>=0||
       l.indexOf('open chats')>=0||
       l.indexOf('open side chats')>=0)
      return els[i];
    var expanded=els[i].getAttribute&&
      els[i].getAttribute('aria-expanded');
    if(expanded==='false'&&
       (l.indexOf('チャット')>=0||l.indexOf('chat')>=0||
        l.indexOf('サイドバー')>=0||
        l.indexOf('sidebar')>=0))
      return els[i];
    if(!fallback&&(l==='チャット'||l==='chat')&&
       inSidebarChrome(els[i]))
      fallback=els[i];
  }
  return fallback;
}
function chatToggleDiag(){
  var els=Array.prototype.slice.call(document.querySelectorAll(
    'button,[role="button"],a')).filter(visible).slice(0,600);
  var out=[];
  for(var i=0;i<els.length&&out.length<12;i++){
    var l=labelOf(els[i]);
    var ll=normLow(l);
    if(ll.indexOf('チャット')<0&&ll.indexOf('chat')<0&&
       ll.indexOf('開く')<0&&ll.indexOf('open')<0) continue;
    var item=l.slice(0,40);
    var ex=els[i].getAttribute&&
      els[i].getAttribute('aria-expanded');
    if(ex) item+=' expanded='+ex;
    if(out.indexOf(item)<0) out.push(item);
  }
  return out.join(' | ');
}
// If the section is absent, open the chat list once and
// wait for it to render. Resolves to a diag string.
function ensureChatListOpen(){
  if(sideChatSection().found)
    return Promise.resolve('section=open');
  var toggle=findChatListToggle();
  if(!toggle)
    return Promise.resolve(
      'section=closed toggle=not-found toggles=['+
      chatToggleDiag()+']');
  var label=labelOf(toggle).slice(0,40);
  toggle.click();
  return new Promise(function(resolve){
    setTimeout(function(){
      resolve('section=opened-via['+label+'] found='+
        (sideChatSection().found?'1':'0'));
    },800);
  });
}
)JS";

}  // namespace

bool validChatId(const std::string& id) {
    if (id.empty() || id.size() > 128) return false;
    for (char c : id)
        if (!isIdChar(c)) return false;
    return true;
}

std::string chatPathForId(const std::string& id) {
    if (!validChatId(id)) return "";
    return "/thread/" + id;
}

std::string effectiveChatUrl(const std::string& baseUrl,
                             bool enabled,
                             const std::string& selectedId) {
    if (!enabled || !validChatId(selectedId)) return baseUrl;
    size_t scheme = baseUrl.find("://");
    if (scheme == std::string::npos) return baseUrl;
    size_t authority = scheme + 3;
    size_t slash = baseUrl.find('/', authority);
    size_t query = baseUrl.find_first_of("?#", authority);
    size_t end = std::min(slash, query);
    if (end == authority) return baseUrl;  // no authority
    std::string origin = baseUrl.substr(0, end);
    // Drop any userinfo: it must not ride along into a URL
    // we log and navigate to.
    size_t at = origin.rfind('@');
    if (at != std::string::npos && at >= authority)
        origin = origin.substr(0, authority) +
                 origin.substr(at + 1);
    return origin + chatPathForId(selectedId);
}

std::string parseChatIdFromUrl(const std::string& url) {
    std::string path = url;
    size_t scheme = path.find("://");
    if (scheme != std::string::npos) {
        size_t slash = path.find('/', scheme + 3);
        if (slash == std::string::npos) return "";
        path = path.substr(slash);
    }
    size_t cut = path.find_first_of("?#");
    if (cut != std::string::npos) path = path.substr(0, cut);
    // First segment must be exactly "thread".
    if (path.rfind("/thread/", 0) != 0) return "";
    std::string rest = path.substr(8);
    size_t slash = rest.find('/');
    std::string id = rest.substr(0, slash);
    // Minimal percent-decoding; anything still encoded or
    // otherwise not a plain token is rejected by validChatId.
    std::string decoded;
    for (size_t i = 0; i < id.size(); ++i) {
        if (id[i] == '%' && i + 2 < id.size() &&
            std::isxdigit((unsigned char)id[i + 1]) &&
            std::isxdigit((unsigned char)id[i + 2])) {
            auto hex = [](char c) {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                return c - 'A' + 10;
            };
            decoded += (char)(hex(id[i + 1]) * 16 + hex(id[i + 2]));
            i += 2;
        } else {
            decoded += id[i];
        }
    }
    return validChatId(decoded) ? decoded : "";
}

int cycleChatIndex(int count, int current, int dir) {
    if (count <= 0) return -1;
    if (current < 0 || current >= count)
        return dir < 0 ? count - 1 : 0;
    long long next = (long long)current + dir;
    long long wrapped = ((next % count) + count) % count;
    return (int)wrapped;
}

int findChatIndex(const std::vector<ChatEntry>& entries,
                  const std::string& id) {
    for (size_t i = 0; i < entries.size(); ++i)
        if (entries[i].id == id &&
            (entries[i].main || !id.empty()))
            return (int)i;
    return -1;
}

std::string chatEntryKey(const ChatEntry& e) {
    if (e.main) return "main";
    if (!e.id.empty()) return "id:" + e.id;
    return "row:" + e.name;
}

bool chatEntryIsCurrent(const ChatEntry& e,
                        const std::string& currentId) {
    if (e.main) return currentId.empty();
    return !e.id.empty() && e.id == currentId;
}

namespace {
std::string asciiLower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}
bool endsWithCi(const std::string& s,
                const std::string& suffix) {
    if (s.size() < suffix.size()) return false;
    return asciiLower(s.substr(s.size() - suffix.size())) ==
           asciiLower(suffix);
}
// Navigation labels that must never become chat entries,
// however a scan strategy surfaces them.
bool excludedChatName(const std::string& name) {
    std::string l = asciiLower(trimCopy(name));
    return l == "メインチャットに戻る" ||
           l == "back to main chat" ||
           l == "return to main chat";
}
// Weekday / date decoration for chats updated days ago
// (device log 2026-12-27: 確認Sat). End-anchored, so
// weekday words inside a title survive; attached to a
// non-letter or a separate trailing token only.
std::string stripWeekdayDateSuffix(std::string s) {
    static const char* kWeekdays[] = {
        "wednesday", "thursday", "saturday", "tuesday",
        "monday", "friday", "sunday", "thurs", "tues",
        "thur", "mon", "tue", "wed", "thu", "fri",
        "sat", "sun",
    };
    std::string t = s;
    if (!t.empty() && t.back() == '.')
        t = trimCopy(t.substr(0, t.size() - 1));
    for (const char* day : kWeekdays) {
        if (!endsWithCi(t, day)) continue;
        size_t cut = t.size() - strlen(day);
        if (cut == 0) break;
        unsigned char prev =
            (unsigned char)t[cut - 1];
        bool asciiLetter =
            (prev >= 'A' && prev <= 'Z') ||
            (prev >= 'a' && prev <= 'z');
        if (!asciiLetter)
            return trimCopy(t.substr(0, cut));
        break;
    }
    static const char* kJpWeekdays[] = {
        "月曜日", "火曜日", "水曜日", "木曜日",
        "金曜日", "土曜日", "日曜日", "月曜", "火曜",
        "水曜", "木曜", "金曜", "土曜", "日曜",
    };
    for (const char* day : kJpWeekdays)
        if (endsWithCi(s, day) &&
            s.size() > strlen(day))
            return trimCopy(
                s.substr(0, s.size() - strlen(day)));
    // Date: 12/25, 2026/12/25, 12月25日, Dec 25.
    auto trailingDigits = [](const std::string& v,
                             size_t& begin) {
        begin = v.size();
        while (begin > 0 && v[begin - 1] >= '0' &&
               v[begin - 1] <= '9')
            --begin;
        return begin < v.size();
    };
    size_t begin = 0;
    if (endsWithCi(s, "日")) {
        // digits月digits日
        {
            std::string head =
                s.substr(0, s.size() - strlen("日"));
            size_t b2 = 0;
            if (trailingDigits(head, b2) && b2 > 0 &&
                endsWithCi(head.substr(0, b2), "月")) {
                std::string head2 = head.substr(
                    0, b2 - strlen("月"));
                size_t b3 = 0;
                if (trailingDigits(head2, b3) &&
                    b3 > 0)
                    return trimCopy(
                        head2.substr(0, b3));
            }
        }
    }
    if (trailingDigits(s, begin) && begin > 0) {
        // Month name + day (+ year)
        std::string head = trimCopy(s.substr(0, begin));
        // Drop a trailing year after a comma/space.
        size_t hb = 0;
        std::string dayPart = s;
        if (s.size() - begin == 4 && !head.empty() &&
            (head.back() == ',' ||
             (head.size() > 1 &&
              head[head.size() - 2] == ','))) {
            dayPart = trimCopy(
                head.substr(0, head.find_last_of(',')));
            if (trailingDigits(dayPart, hb) && hb > 0)
                head = trimCopy(dayPart.substr(0, hb));
            else
                head.clear();
        }
        static const char* kMonths[] = {
            "september", "february", "november",
            "december", "january", "october", "august",
            "march", "april", "june", "july", "sept",
            "jan", "feb", "mar", "apr", "may", "jun",
            "jul", "aug", "sep", "oct", "nov", "dec",
        };
        std::string mh = head;
        if (!mh.empty() && mh.back() == '.')
            mh = trimCopy(mh.substr(0, mh.size() - 1));
        for (const char* mon : kMonths) {
            if (!endsWithCi(mh, mon)) continue;
            size_t cut = mh.size() - strlen(mon);
            if (cut == 0) break;
            unsigned char prev =
                (unsigned char)mh[cut - 1];
            bool asciiLetter =
                (prev >= 'A' && prev <= 'Z') ||
                (prev >= 'a' && prev <= 'z');
            if (!asciiLetter)
                return trimCopy(mh.substr(0, cut));
            break;
        }
        // Slash date.
        size_t pos = begin;
        int parts = 1;
        while (pos > 0 && s[pos - 1] == '/') {
            size_t b2 = pos - 1;
            size_t start = b2;
            while (start > 0 &&
                   s[start - 1] >= '0' &&
                   s[start - 1] <= '9')
                --start;
            if (start == b2) break;
            ++parts;
            pos = start;
            if (parts > 3) break;
        }
        if (parts >= 2 && parts <= 3 && pos > 0)
            return trimCopy(s.substr(0, pos));
    }
    return s;
}
}  // namespace

std::string stripChatDisplaySuffix(const std::string& name) {
    std::string s = trimCopy(name);
    static const char* kWordSuffixes[] = {
        "未読のアップデート", "未読の更新",
        "unread updates", "unread update",
        "たった今", "just now",
    };
    // Longest first so 週間 wins over 週-less units etc.
    static const char* kTimeUnits[] = {
        "minutes", "minute", "months", "month", "weeks",
        "week", "years", "year", "hours", "hour", "days",
        "day", "mins", "min", "週間", "か月", "ヶ月",
        "時間", "分", "日", "年", "mo", "m", "h", "d",
        "w", "y",
    };
    for (int pass = 0; pass < 6; ++pass) {
        std::string before = s;
        s = stripWeekdayDateSuffix(s);
        for (const char* suf : kWordSuffixes)
            if (endsWithCi(s, suf) && s.size() > strlen(suf))
                s = trimCopy(
                    s.substr(0, s.size() - strlen(suf)));
        // Relative time: digits + unit (+ 前 / ago).
        std::string t = s;
        if (endsWithCi(t, "ago"))
            t = trimCopy(t.substr(0, t.size() - 3));
        else if (endsWithCi(t, "前"))
            t = trimCopy(t.substr(0, t.size() - 3));
        for (const char* unit : kTimeUnits) {
            if (!endsWithCi(t, unit)) continue;
            size_t cut = t.size() - strlen(unit);
            while (cut > 0 && t[cut - 1] == ' ') --cut;
            size_t digitEnd = cut;
            while (cut > 0 && t[cut - 1] >= '0' &&
                   t[cut - 1] <= '9')
                --cut;
            if (cut < digitEnd && cut > 0) {
                s = trimCopy(t.substr(0, cut));
                break;
            }
        }
        if (s.empty()) s = before;
        if (s == before) break;
    }
    return s;
}

namespace {
int findEntryKey(const std::vector<ChatEntry>& entries,
                 const std::string& key) {
    for (size_t i = 0; i < entries.size(); ++i)
        if (chatEntryKey(entries[i]) == key) return (int)i;
    // A row entry that learned its id keeps the same chat:
    // match a row: key against the entry name too.
    if (key.rfind("row:", 0) == 0) {
        std::string name = key.substr(4);
        for (size_t i = 0; i < entries.size(); ++i)
            if (!entries[i].main && entries[i].name == name)
                return (int)i;
    }
    return -1;
}
}  // namespace

void ChatCandidateState::setEntries(
    std::vector<ChatEntry> entries,
    const std::string& currentId) {
    std::string keepKey;
    bool hadCandidate = candidateIndex_ >= 0 &&
                        candidateIndex_ < (int)entries_.size();
    if (hadCandidate)
        keepKey = chatEntryKey(entries_[(size_t)candidateIndex_]);
    // The current chat moved (creation adoption, manual
    // navigation, a landed switch) while the candidate
    // was simply sitting on the old current chat: follow
    // it, so the dock marks the new current chat at once
    // instead of leaving the candidate on the previous
    // one. A candidate the user cycled away from the
    // current chat is kept as before.
    bool followCurrent =
        currentId != currentId_ && hadCandidate &&
        chatEntryIsCurrent(
            entries_[(size_t)candidateIndex_], currentId_);
    entries_ = std::move(entries);
    currentId_ = currentId;
    candidateIndex_ = -1;
    if (hadCandidate && !followCurrent)
        candidateIndex_ = findEntryKey(entries_, keepKey);
    if (candidateIndex_ < 0) {
        for (size_t i = 0; i < entries_.size(); ++i)
            if (chatEntryIsCurrent(entries_[i], currentId_)) {
                candidateIndex_ = (int)i;
                break;
            }
    }
    if (candidateIndex_ < 0 && !entries_.empty())
        candidateIndex_ = 0;
}

std::string ChatCandidateState::candidateId() const {
    if (candidateIndex_ < 0 ||
        candidateIndex_ >= (int)entries_.size())
        return "";
    return entries_[(size_t)candidateIndex_].id;
}

void ChatCandidateState::cycle(int dir) {
    candidateIndex_ = cycleChatIndex(
        (int)entries_.size(), candidateIndex_, dir);
}

bool ChatCandidateState::candidateIsCurrent() const {
    return candidateIndex_ >= 0 &&
           candidateIndex_ < (int)entries_.size() &&
           chatEntryIsCurrent(
               entries_[(size_t)candidateIndex_], currentId_);
}

bool ChatCandidateState::confirmTarget(
    std::string& idOut) const {
    if (candidateIndex_ < 0 ||
        candidateIndex_ >= (int)entries_.size() ||
        candidateIsCurrent())
        return false;
    idOut = entries_[(size_t)candidateIndex_].id;
    return true;
}

bool ChatCandidateState::confirmTargetEntry(
    ChatEntry& entryOut) const {
    if (candidateIndex_ < 0 ||
        candidateIndex_ >= (int)entries_.size() ||
        candidateIsCurrent())
        return false;
    entryOut = entries_[(size_t)candidateIndex_];
    return true;
}

void ChatCandidateState::setCurrent(const std::string& id) {
    currentId_ = id;
    if (candidateIndex_ < 0) {
        for (size_t i = 0; i < entries_.size(); ++i)
            if (chatEntryIsCurrent(entries_[i], id)) {
                candidateIndex_ = (int)i;
                break;
            }
    }
}

bool applyChatSwitchAction(bool enabled,
                           ChatCandidateState& candidate,
                           ChatSwitchAction action,
                           std::string& switchTargetOut) {
    switchTargetOut.clear();
    if (!enabled) return false;
    switch (action) {
        case ChatSwitchAction::Next:
            candidate.cycle(+1);
            return false;
        case ChatSwitchAction::Previous:
            candidate.cycle(-1);
            return false;
        case ChatSwitchAction::Confirm:
            return candidate.confirmTarget(switchTargetOut);
    }
    return false;
}

bool applyChatSwitchAction(bool enabled,
                           ChatCandidateState& candidate,
                           ChatSwitchAction action,
                           ChatEntry& switchTargetOut) {
    switchTargetOut = ChatEntry{};
    if (!enabled) return false;
    switch (action) {
        case ChatSwitchAction::Next:
            candidate.cycle(+1);
            return false;
        case ChatSwitchAction::Previous:
            candidate.cycle(-1);
            return false;
        case ChatSwitchAction::Confirm:
            return candidate.confirmTargetEntry(
                switchTargetOut);
    }
    return false;
}

ChatSwitchOutcome chatSwitchOutcome(
    const std::string& requestedId,
    const std::string& landedId, bool pageKnown) {
    if (landedId == requestedId)
        return ChatSwitchOutcome::Landed;
    if (!pageKnown) return ChatSwitchOutcome::Pending;
    return ChatSwitchOutcome::FellBackToMain;
}

std::string ChatListScanResult::diag() const {
    int side = 0;
    for (const ChatEntry& e : entries)
        if (!e.main) ++side;
    return "CHAT-LIST: entries=" +
           std::to_string(entries.size()) +
           " side=" + std::to_string(side) +
           " strategy=" +
           (strategy.empty() ? "none" : strategy) +
           " selector=" + std::to_string(selectorCount) +
           " anchor=" + std::to_string(anchorCount) +
           " attr=" + std::to_string(attrCount) +
           " sidebar=" + std::to_string(sidebarCount) +
           " section=" + std::to_string(sectionCount) +
           " no-id=" + std::to_string(noIdCount) +
           " excluded=" + std::to_string(excludedCount);
}

std::string buildChatListScanJs(const std::string& selector,
                                bool openList) {
    std::string js = "(function(){var SEL=" +
                     jsonEscape(selector) +
                     ";var OPEN_LIST=" +
                     (openList ? "true" : "false") + ";";
    js += kChatProbeHelpersJs;
    js += R"JS(
function scanOnce(){
if(loginForm())
  return JSON.stringify({ok:true,loginLikely:true,
    url:location.href,entries:[],counts:{},noIdNames:[]});
var entries=[],seen={},noId=[],noIdSeen={};
var counts={selector:0,anchor:0,attr:0,sidebar:0,
            section:0,noId:0,excluded:0};
var diagDetail='';
function addEntry(id,name,src){
  if(!id||!/^[A-Za-z0-9_-]{1,128}$/.test(id)) return false;
  name=cleanChatName(name||'');
  if(seen[id]){
    // Fill in a name a later strategy knows.
    for(var i=0;i<entries.length;i++)
      if(entries[i].id===id&&!entries[i].name&&name)
        entries[i].name=name;
    return false;
  }
  seen[id]=1;
  entries.push({id:id,name:name,src:src});
  if(src!=='section') counts[src]=(counts[src]||0)+1;
  return true;
}
function consider(el,src,allowNoId){
  if(!el||entries.length>=120) return;
  var id='';
  try{ id=extractId(el); }catch(e){}
  var name='';
  try{ name=nameOf(el); }catch(e){}
  if(id){ addEntry(id,name,src); return; }
  if(!allowNoId||!visible(el)) return;
  if(excludedLabel(labelOf(el))){ counts.excluded++; return; }
  if(!name) return;
  if(!hasTimeSuffix(labelOf(el))&&actionLabel(name))
    return;
  if(name.length>80) return;
  if(!noIdSeen[name]){
    noIdSeen[name]=1;
    if(noId.length<50) noId.push(name);
  }
}
function visibleFirst(list){
  var vis=[],hid=[];
  for(var i=0;i<list.length;i++)
    (visible(list[i])?vis:hid).push(list[i]);
  return vis.concat(hid);
}
var CAND='button,[role="button"],a,li,[role="listitem"],'+
         '[role="treeitem"],[role="option"]';
// 0. The サイドチャット section (device-proven layout):
// rows are buttons with name+relative-time text and no
// id/href in the DOM, so they are entries by row text.
try{
  var sec=sideChatSection();
  diagDetail='section='+(sec.found?'found':'not-found')+
    ' rows='+sec.rows.length+
    (sec.endLabel?' end=['+sec.endLabel+']':'')+
    (sec.near.length?' near=['+sec.near.join(' | ')+']':'');
  if(sec.mainRow)
    entries.push({id:'',name:'',main:true,
                  row:sec.mainRow.raw,src:'section',
                  current:!!sec.mainRow.current});
  for(var q=0;q<sec.rows.length;q++){
    var row=sec.rows[q];
    counts.section++;
    if(row.id){ addEntry(row.id,row.name,'section');
      for(var z=0;z<entries.length;z++)
        if(entries[z].id===row.id){
          if(!entries[z].row) entries[z].row=row.raw;
          if(row.current) entries[z].current=true;
        } }
    else{
      entries.push({id:'',name:row.name,row:row.raw,
                    src:'section',current:!!row.current});
      if(noId.length<50) noId.push(row.name);
    }
  }
}catch(e){ diagDetail='section=error'; }
// 1. Configured selector first: it may name the list
// container or the entry elements themselves.
if(SEL){
  try{
    var selEls=Array.prototype.slice.call(
      document.querySelectorAll(SEL)).slice(0,200);
    for(var s=0;s<selEls.length;s++){
      consider(selEls[s],'selector',false);
      if(selEls[s].querySelectorAll){
        var kids=Array.prototype.slice.call(
          selEls[s].querySelectorAll(CAND)).slice(0,200);
        for(var k=0;k<kids.length;k++)
          consider(kids[k],'selector',false);
      }
    }
  }catch(e){}
}
// 2. Anchors whose href names a thread.
try{
  var anchors=visibleFirst(Array.prototype.slice.call(
    document.querySelectorAll('a[href*="/thread/"]'))
    .slice(0,300));
  for(var a=0;a<anchors.length;a++)
    consider(anchors[a],'anchor',false);
}catch(e){}
// 3. Elements carrying thread/chat id data attributes.
try{
  var attrEls=visibleFirst(Array.prototype.slice.call(
    document.querySelectorAll(
      '[data-thread-id],[data-chat-id],'+
      '[data-conversation-id],[data-thread],[data-chat]'))
    .slice(0,300));
  for(var t=0;t<attrEls.length;t++)
    consider(attrEls[t],'attr',false);
}catch(e){}
// 4. Sidebar / navigation rows. This is where names
// without ids show up (button rows with no href and no
// data id): counted and named in the result, never
// returned as switchable entries.
try{
  var containers=Array.prototype.slice.call(
    document.querySelectorAll(
      'aside,nav,[role="navigation"],'+
      '[role="complementary"],[role="list"],[role="tree"],'+
      '[class*="sidebar" i],[class*="side-panel" i],'+
      '[class*="chat-list" i],[class*="thread-list" i],'+
      '[id*="sidebar" i],[data-testid*="sidebar" i],'+
      '[data-testid*="chat-list" i]')).slice(0,24);
  var budget=600;
  for(var c=0;c<containers.length&&budget>0;c++){
    var rows=Array.prototype.slice.call(
      containers[c].querySelectorAll(CAND));
    for(var r=0;r<rows.length&&budget>0;r++,budget--)
      consider(rows[r],'sidebar',false);
  }
}catch(e){}
counts.noId=noId.length;
return JSON.stringify({ok:true,loginLikely:false,
  url:location.href,entries:entries,counts:counts,
  noIdNames:noId,diag:diagDetail});
}
if(loginForm()) return scanOnce();
// Section absent: the list is probably collapsed. Open
// it once and rescan; the diag says what happened so a
// device log can tell closed-list from missing-markup.
var first=JSON.parse(scanOnce());
var sideCount=0;
for(var i=0;i<first.entries.length;i++)
  if(!first.entries[i].main) sideCount++;
if(sideCount>0||!OPEN_LIST||
   (first.diag||'').indexOf('section=found')>=0)
  return JSON.stringify(first);
return ensureChatListOpen().then(function(openDiag){
  var second=JSON.parse(scanOnce());
  second.diag=((second.diag||'')+' '+openDiag).trim();
  return JSON.stringify(second);
});
})()
)JS";
    return js;
}

bool parseChatListScanResult(const std::string& json,
                             ChatListScanResult& out) {
    Json root;
    if (!parseJson(json, root) || !root.isObject()) return false;
    out = ChatListScanResult{};
    out.ok = root["ok"].asBool(false);
    out.loginLikely = root["loginLikely"].asBool(false);
    out.url = root["url"].asString();
    const Json& counts = root["counts"];
    out.selectorCount = (int)counts["selector"].asNumber(0);
    out.anchorCount = (int)counts["anchor"].asNumber(0);
    out.attrCount = (int)counts["attr"].asNumber(0);
    out.sidebarCount = (int)counts["sidebar"].asNumber(0);
    out.sectionCount = (int)counts["section"].asNumber(0);
    out.diagDetail = cleanName(root["diag"].asString(), 600);
    out.sectionFound =
        out.diagDetail.find("section=found") !=
        std::string::npos;
    out.noIdCount = (int)counts["noId"].asNumber(0);
    out.excludedCount = (int)counts["excluded"].asNumber(0);
    const Json& noId = root["noIdNames"];
    if (noId.isArray()) {
        for (const Json& n : noId.array) {
            std::string name = stripChatDisplaySuffix(
                cleanName(n.asString(), 96));
            if (!name.empty() && !excludedChatName(name) &&
                out.noIdNames.size() < 50)
                out.noIdNames.push_back(name);
        }
    }
    if ((int)out.noIdNames.size() > out.noIdCount)
        out.noIdCount = (int)out.noIdNames.size();
    // Main chat first, synthesized: name stays "" and the
    // UI labels it in its own language. Section rows with
    // no DOM id are entries too (rowText set, id learned
    // when a row click lands on /thread/<id>).
    out.entries.push_back(ChatEntry{"", "", true, ""});
    const Json& entries = root["entries"];
    if (entries.isArray()) {
        for (const Json& e : entries.array) {
            if (!e.isObject()) continue;
            std::string id = e["id"].asString();
            // Display name only: unread/time decorations
            // stripped here too (the JS strips them, this
            // is the belt to its braces); row text stays
            // exact for row-click matching.
            std::string name = stripChatDisplaySuffix(
                cleanName(e["name"].asString(), 96));
            std::string row =
                cleanName(e["row"].asString(), 160);
            if (excludedChatName(name)) continue;
            if (e["main"].asBool(false)) {
                if (!row.empty())
                    out.entries.front().rowText = row;
                if (e["current"].asBool(false))
                    out.entries.front().currentHint = true;
                continue;
            }
            if (!id.empty() && !validChatId(id)) continue;
            if (id.empty() && (name.empty() || row.empty()))
                continue;
            ChatEntry entry;
            entry.id = id;
            entry.name = name;
            entry.main = false;
            entry.rowText = row;
            entry.currentHint = e["current"].asBool(false);
            bool dup = false;
            for (ChatEntry& have : out.entries) {
                if (chatEntryKey(have) ==
                        chatEntryKey(entry) ||
                    (!entry.name.empty() &&
                     have.name == entry.name &&
                     (have.id.empty() || entry.id.empty()))) {
                    // Merge: a known id from another
                    // strategy fills a section row, and a
                    // section row fills rowText.
                    if (have.id.empty() && !entry.id.empty())
                        have.id = entry.id;
                    if (have.rowText.empty() &&
                        !entry.rowText.empty())
                        have.rowText = entry.rowText;
                    if (entry.currentHint)
                        have.currentHint = true;
                    dup = true;
                }
            }
            if (dup) continue;
            out.entries.push_back(entry);
            if (out.entries.size() >= 100) break;
        }
    }
    std::string strategy;
    auto addStrategy = [&](const char* name, int count) {
        if (count <= 0) return;
        if (!strategy.empty()) strategy += "+";
        strategy += name;
    };
    addStrategy("selector", out.selectorCount);
    addStrategy("anchor", out.anchorCount);
    addStrategy("attr", out.attrCount);
    addStrategy("sidebar", out.sidebarCount);
    addStrategy("section", out.sectionCount);
    out.strategy = strategy.empty() ? "none" : strategy;
    return true;
}

std::string chatListScanLogLine(
    const ChatListScanResult& scan) {
    std::string line = scan.diag() + " found:";
    for (const ChatEntry& e : scan.entries) {
        line += " ";
        line += e.main ? "main" : cleanName(e.name, 64);
        line += "<" +
                (e.id.empty() && !e.main
                     ? std::string("row")
                     : e.id) +
                ">";
    }
    if (!scan.noIdNames.empty()) {
        line += " names-without-id:";
        for (const std::string& n : scan.noIdNames)
            line += " [" + n + "]";
        int side = 0;
        for (const ChatEntry& e : scan.entries)
            if (!e.main) ++side;
        line += " (section rows without DOM ids; switch "
                "by row click, id captured from URL)";
    }
    if (!scan.diagDetail.empty())
        line += " " + scan.diagDetail;
    return line;
}

std::string buildCreateSideChatJs() {
    std::string js = "(function(){";
    js += kChatProbeHelpersJs;
    js += R"JS(
function result(clicked,detail,label,candidates){
  return JSON.stringify({ok:true,clicked:!!clicked,
    loginLikely:false,detail:detail,label:label||'',
    url:location.href,candidates:candidates||''});
}
if(loginForm())
  return JSON.stringify({ok:true,clicked:false,
    loginLikely:true,detail:'login-wait',label:'',
    url:location.href,candidates:''});
var SIDE_LABELS=['新しいサイドチャット','サイドチャットを作成',
  '新規サイドチャット','サイドチャットを新規作成',
  'サイドチャットを始める','new side chat',
  'create side chat','start side chat','start a side chat'];
var NEW_LABELS=['新しいチャット','チャットを作成','新規チャット',
  'new chat','create chat','start new chat'];
var SEC={found:false,rows:[],near:[]};
function attemptCreate(){
SEC=sideChatSection();
function nearSectionHeader(el){
  if(!SEC.found) return false;
  var els=Array.prototype.slice.call(document.querySelectorAll(
    'button,[role="button"],a,[role="menuitem"],h1,h2,h3,h4,[role="heading"]'))
    .filter(visible).slice(0,800);
  for(var i=0;i<els.length;i++){
    var l=normLow(labelOf(els[i]));
    if(l==='サイドチャット'||l==='side chats'){
      for(var j=Math.max(0,i-3);j<Math.min(els.length,i+4);j++)
        if(els[j]===el) return true;
      return false;
    }
  }
  return false;
}
function scoreCandidate(el){
  var l=normLow(labelOf(el));
  // A time-suffixed row is a chat, never the create
  // control, even if its title starts with the create
  // label (新しいサイドチャットをテストするたった今).
  if(hasTimeSuffix(l)) return 0;
  var r=rectOf(el);
  var role=el.getAttribute?
    (el.getAttribute('role')||''):'';
  var i;
  for(i=0;i<SIDE_LABELS.length;i++)
    if(l===SIDE_LABELS[i]&&
       (nearSectionHeader(el)||r.w<=64||
        role==='menuitem'))
      return 100;
  for(i=0;i<NEW_LABELS.length;i++)
    if(l===NEW_LABELS[i]&&
       (nearSectionHeader(el)||r.w<=64||
        role==='menuitem'||inSidebarChrome(el)))
      return 80;
  // Icon-only + button in the sidebar chrome, or any
  // create/add-labelled control near the section header
  // (device layout: header + サイドチャットオプション).
  if((l==='+'||l==='＋'||l==='plus'||l==='add'||
      l==='追加'||l==='作成')&&
     (inSidebarChrome(el)||nearSectionHeader(el)))
    return 60;
  if(nearSectionHeader(el)&&r.w<=64&&
     /(作成|追加|新規|new|create|add)/.test(l)&&
     !/(オプション|options|通話|call|mute)/.test(l))
    return 65;
  // Testid/class naming a new-chat control in the sidebar.
  var hint='';
  try{
    hint=((typeof el.className==='string'?el.className:'')+
      ' '+(el.getAttribute&&
        (el.getAttribute('data-testid')||'')||''))
      .toLowerCase();
  }catch(e){}
  if(/(new|create)[-_]?(side[-_]?)?chat/.test(hint)&&
     inSidebarChrome(el)&&
     !/(call|voice|mute)/.test(l))
    return 70;
  return 0;
}
function findCandidate(){
  var els=Array.prototype.slice.call(
    document.querySelectorAll('button,[role="button"],a'))
    .filter(visible).slice(0,600);
  var best=null,bestScore=0;
  for(var i=0;i<els.length;i++){
    var sc=scoreCandidate(els[i]);
    if(sc>bestScore){ bestScore=sc; best=els[i]; }
  }
  return best;
}
function findSidebarToggle(){
  var els=Array.prototype.slice.call(
    document.querySelectorAll('button,[role="button"]'))
    .filter(visible).slice(0,300);
  var labels=['menu','sidebar','open sidebar','show sidebar',
    'メニュー','サイドバー','サイドバーを開く','開く'];
  for(var i=0;i<els.length;i++){
    var l=normLow(labelOf(els[i]));
    if(hasTimeSuffix(l)) continue;
    for(var j=0;j<labels.length;j++)
      if(l===labels[j]) return els[i];
  }
  return null;
}
function candidateLabels(extra){
  var out=[];
  if(extra) out.push(extra);
  if(SEC.near.length)
    out.push('near-section: '+SEC.near.join(' | '));
  var els=Array.prototype.slice.call(
    document.querySelectorAll('button,[role="button"],a'))
    .filter(visible);
  for(var i=0;i<els.length&&out.length<24;i++){
    if(!inSidebarChrome(els[i])&&!nearSectionHeader(els[i]))
      continue;
    var l=labelOf(els[i]).slice(0,40);
    if(l&&out.indexOf(l)<0) out.push(l);
  }
  return out.join(' | ').slice(0,900);
}
function findOptionsButton(){
  var els=Array.prototype.slice.call(
    document.querySelectorAll('button,[role="button"],a'))
    .filter(visible).slice(0,600);
  for(var i=0;i<els.length;i++){
    var l=normLow(labelOf(els[i]));
    if(l==='サイドチャットオプション'||
       l==='side chat options'||l==='side chats options')
      return els[i];
  }
  return null;
}
function menuLabels(){
  var els=Array.prototype.slice.call(document.querySelectorAll(
    '[role="menuitem"],[role="menu"] button,'+
    '[role="menu"] [role="button"],[role="listbox"] [role="option"]'))
    .filter(visible).slice(0,60);
  var out=[];
  for(var i=0;i<els.length;i++){
    var l=labelOf(els[i]).slice(0,40);
    if(l&&out.indexOf(l)<0) out.push(l);
  }
  return out;
}
function clickAndSettle(el,detail){
  var label=labelOf(el).slice(0,60);
  el.click();
  return new Promise(function(resolve){
    setTimeout(function(){
      resolve(result(true,detail+':'+label,label,''));
    },900);
  });
}
// Device layout: the create control is the + mark to
// the right of the side-chat column collapse toggle,
// identified geometrically in sideChatSection(). That
// exact button wins over label heuristics (which kept
// missing it: icon-only, no useful label).
if(SEC.createEl)
  return clickAndSettle(SEC.createEl,'clicked-plus-button');
var target=findCandidate();
if(target) return clickAndSettle(target,'clicked');
// Device layout has サイドチャットオプション beside the
// section: the new-chat item may live in that menu.
var options=findOptionsButton();
if(options){
  options.click();
  return new Promise(function(resolve){
    setTimeout(function(){
      var labels=menuLabels();
      var retry=findCandidate();
      if(retry){
        clickAndSettle(retry,'clicked-via-options-menu')
          .then(resolve);
        return;
      }
      // Close the menu we opened (toggle it back).
      try{ options.click(); }catch(e){}
      resolve(result(false,'not-found-in-options-menu','',
        candidateLabels('menu: '+
          (labels.join(' | ')||'(empty)'))));
    },600);
  });
}
// Bounded second attempt: the list (and its new-chat
// control) may sit behind a collapsed sidebar.
var toggle=findSidebarToggle();
if(!toggle)
  return result(false,'not-found','',candidateLabels());
toggle.click();
return new Promise(function(resolve){
  setTimeout(function(){
    var retry=findCandidate();
    if(retry)
      clickAndSettle(retry,'clicked-via-sidebar-toggle')
        .then(resolve);
    else
      resolve(result(false,'not-found-after-sidebar-toggle',
                     '',candidateLabels()));
  },700);
});
}
// Section absent means the chat list is collapsed: open
// it first (the options menu / create control live in
// there), then run the bounded search above.
return ensureChatListOpen().then(function(openDiag){
  return Promise.resolve(attemptCreate()).then(
    function(json){
      var r=JSON.parse(json);
      if(!r.clicked)
        r.candidates=((r.candidates||'')+' '+openDiag)
          .trim().slice(0,900);
      return JSON.stringify(r);
    });
});
})()
)JS";
    return js;
}

bool parseCreateSideChatResult(const std::string& json,
                               CreateSideChatResult& out) {
    Json root;
    if (!parseJson(json, root) || !root.isObject()) return false;
    out = CreateSideChatResult{};
    out.ok = root["ok"].asBool(false);
    out.clicked = root["clicked"].asBool(false);
    out.loginLikely = root["loginLikely"].asBool(false);
    out.label = cleanName(root["label"].asString(), 96);
    out.detail = root["detail"].asString();
    out.url = root["url"].asString();
    out.candidates = root["candidates"].asString();
    return true;
}


std::string buildChatRowClickJs(const std::string& name,
                                const std::string& rowText) {
    std::string js = "(function(){var NAME=" +
                     jsonEscape(name) + ";var ROW=" +
                     jsonEscape(rowText) + ";";
    js += kChatProbeHelpersJs;
    js += R"JS(
function result(clicked,detail,label,candidates){
  return JSON.stringify({ok:true,clicked:!!clicked,
    loginLikely:false,detail:detail,label:label||'',
    url:location.href,candidates:candidates||''});
}
if(loginForm())
  return JSON.stringify({ok:true,clicked:false,
    loginLikely:true,detail:'login-wait',label:'',
    url:location.href,candidates:''});
function attemptRowClick(){
var sec=sideChatSection();
var rows=sec.rows.slice();
if(sec.mainRow) rows.unshift(sec.mainRow);
var exact=null,byName=[];
for(var i=0;i<rows.length;i++){
  if(ROW&&rows[i].raw===ROW) exact=rows[i];
  if(rows[i].name===NAME) byName.push(rows[i]);
}
var target=exact||(byName.length===1?byName[0]:null);
if(!target){
  var seen=[];
  for(var j=0;j<rows.length&&seen.length<20;j++)
    seen.push(rows[j].raw.slice(0,60));
  return result(false,
    byName.length>1?'row-ambiguous':'row-not-found','',
    'section rows: '+seen.join(' | '));
}
var label=target.raw.slice(0,60);
target.el.click();
return new Promise(function(resolve){
  setTimeout(function(){
    resolve(result(true,'row-clicked:'+label,label,''));
  },900);
});
}
function backToMainControl(){
  var els=Array.prototype.slice.call(document.querySelectorAll(
    'button,[role="button"],a')).filter(visible).slice(0,600);
  for(var i=0;i<els.length;i++){
    var l=normLow(labelOf(els[i]));
    if(l==='メインチャットに戻る'||l==='back to main chat'||
       l==='return to main chat')
      return els[i];
  }
  return null;
}
return ensureChatListOpen().then(function(){
  return attemptRowClick();
}).then(function(first){
  // On the /thread/new page the side-chat section (and
  // its rows) is absent, so an id-less row cannot be
  // clicked there (device 2026-12-27: cancelling a new
  // chat back to the previous one failed). Go back to
  // the main chat first, where the section exists, then
  // click the row. One detour, bounded.
  var r;
  try{ r=JSON.parse(first); }catch(e){ return first; }
  if(r.clicked||r.detail!=='row-not-found') return first;
  var back=backToMainControl();
  if(!back) return first;
  back.click();
  return new Promise(function(resolve){
    setTimeout(function(){
      ensureChatListOpen().then(function(){
        return attemptRowClick();
      }).then(function(second){
        var r2;
        try{ r2=JSON.parse(second); }
        catch(e){ resolve(second); return; }
        r2.detail='via-main:'+r2.detail;
        resolve(JSON.stringify(r2));
      });
    },900);
  });
});
})()
)JS";
    return js;
}

bool parseChatRowClickResult(const std::string& json,
                             ChatRowClickResult& out) {
    return parseCreateSideChatResult(json, out);
}

// --- ChatSwitchTracker ---

ChatSwitchTracker::ChatSwitchTracker() {
    entries_.push_back(ChatEntry{"", "", true});
    status_ = "CHAT-SWITCH: OFF";
}

ChatSwitchSnapshot ChatSwitchTracker::snapshot() const {
    ChatSwitchSnapshot s;
    s.enabled = enabled_;
    s.selectedId = selectedId_;
    s.currentId = currentId_;
    s.status = status_;
    s.entries = entries_;
    s.knownIds = knownIds_;
    s.haveCurrent = haveCurrent_;
    s.provisionalNewChat = provisional_;
    s.currentName = currentName();
    return s;
}

std::string ChatSwitchTracker::currentName() const {
    if (provisional_) return "";
    if (!currentName_.empty()) return currentName_;
    for (const ChatEntry& e : entries_)
        if (!e.main && chatEntryIsCurrent(e, currentId_))
            return e.name;
    return "";
}

std::string ChatSwitchTracker::currentEntryId() const {
    for (const ChatEntry& e : entries_)
        if (!e.main && chatEntryIsCurrent(e, currentId_))
            return e.id;
    return "";
}

void ChatSwitchTracker::bindEntry(const std::string& name,
                                  const std::string& id) {
    if (name.empty() || !validChatId(id)) return;
    knownIds_[name] = id;
    for (ChatEntry& e : entries_)
        if (!e.main && e.name == name) e.id = id;
    if (bindNameOnLand_ == name) bindNameOnLand_.clear();
}

void ChatSwitchTracker::refreshIdleStatus() {
    if (specialStatus_ || pending_ ||
        createPhase_ != CreatePhase::None)
        return;
    if (!enabled_) {
        status_ = "CHAT-SWITCH: OFF";
        return;
    }
    status_ = "CHAT-SWITCH: READY chats=" +
              std::to_string(entries_.size()) +
              " current=" + shortId(currentId_);
}

bool ChatSwitchTracker::setSwitching(
    bool enabled, const std::string& selectedId) {
    std::string id = validChatId(selectedId) ? selectedId : "";
    if (enabled == enabled_ && id == selectedId_) return false;
    enabled_ = enabled;
    selectedId_ = id;
    pending_ = false;
    mismatchCount_ = 0;
    specialStatus_ = false;
    refreshIdleStatus();
    return true;
}

void ChatSwitchTracker::setKnownIds(
    const std::map<std::string, std::string>& known) {
    for (const auto& [name, id] : known) {
        // Older builds may have persisted a name with the
        // unread marker still attached; normalize on load
        // so it matches the stripped entry names.
        std::string clean = stripChatDisplaySuffix(name);
        if (!clean.empty() && validChatId(id))
            knownIds_[clean] = id;
    }
    for (ChatEntry& e : entries_) {
        auto it = knownIds_.find(e.name);
        if (!e.main && e.id.empty() && it != knownIds_.end())
            e.id = it->second;
    }
}

bool ChatSwitchTracker::requestSwitchRow(
    const ChatEntry& entry) {
    if (!enabled_) {
        setSpecialStatus("CHAT-SWITCH: DISABLED");
        return false;
    }
    if (entry.main || entry.name.empty()) return false;
    provisional_ = false;
    provisionalId_.clear();
    bindNameOnLand_.clear();
    pendingRow_ = true;
    pendingRowName_ = entry.name;
    pendingFromId_ = currentId_;
    pending_ = false;
    specialStatus_ = false;
    status_ = "CHAT-SWITCH: SWITCHING BY ROW";
    return true;
}

void ChatSwitchTracker::beginPendingRow(
    const std::string& name, double now) {
    pending_ = true;
    pendingRow_ = true;
    pendingRowName_ = name;
    pendingSince_ = now;
    mismatchCount_ = 0;
    lastMismatchId_.clear();
    specialStatus_ = false;
    status_ = "CHAT-SWITCH: SWITCHING BY ROW";
}

void ChatSwitchTracker::noteRowClickFailed(
    const std::string& detail) {
    pending_ = false;
    pendingRow_ = false;
    setSpecialStatus("CHAT-SWITCH: ROW CLICK FAILED (" +
                     detail + ")");
}

bool ChatSwitchTracker::requestSwitch(const std::string& id) {
    if (!enabled_) {
        setSpecialStatus("CHAT-SWITCH: DISABLED");
        return false;
    }
    if (!id.empty() && !validChatId(id)) {
        setSpecialStatus("CHAT-SWITCH: INVALID ID");
        return false;
    }
    provisional_ = false;
    provisionalId_.clear();
    bindNameOnLand_.clear();
    selectedId_ = id;
    pending_ = false;
    pendingRow_ = false;
    mismatchCount_ = 0;
    specialStatus_ = false;
    status_ = "CHAT-SWITCH: SWITCHING TO " + shortId(id);
    return true;
}

void ChatSwitchTracker::beginPending(const std::string& id,
                                     double now) {
    pending_ = true;
    pendingId_ = id;
    pendingSince_ = now;
    mismatchCount_ = 0;
    lastMismatchId_.clear();
    specialStatus_ = false;
    status_ = "CHAT-SWITCH: SWITCHING TO " + shortId(id);
}

void ChatSwitchTracker::noteNavigateFailed(
    const std::string& id) {
    pending_ = false;
    setSpecialStatus("CHAT-SWITCH: NAVIGATE FAILED TO " +
                     shortId(id));
}

void ChatSwitchTracker::noteWaitingForCallEnd() {
    if (!pending_)
        setSpecialStatus(
            "CHAT-SWITCH: WAITING FOR CALL END");
}

void ChatSwitchTracker::noteDisconnected() {
    haveCurrent_ = false;
    pending_ = false;
    mismatchCount_ = 0;
    if (createPhase_ == CreatePhase::Clicked) {
        createPhase_ = CreatePhase::None;
        if (provisionalId_.empty()) provisional_ = false;
        setSpecialStatus(provisional_
                             ? "CHAT-CREATE: OK (PROVISIONAL)"
                             : "CHAT-CREATE: UNVERIFIED "
                               "(DISCONNECTED)");
    } else if (createPhase_ == CreatePhase::Returning) {
        createPhase_ = CreatePhase::None;
    }
}

ChatPageNote ChatSwitchTracker::notePage(
    const std::string& url, bool pageKnown, double now) {
    ChatPageNote note;
    if (!pageKnown || url.empty()) return note;
    std::string landed = parseChatIdFromUrl(url);

    // Creation moved the page onto the new thread: it
    // becomes the provisional current chat and STAYS
    // (a call may start in it at once; starting one adds
    // it to the list as 無題のスレッド, a first message
    // titles it). noteScan adopts the materialized entry.
    if (provisional_ && validChatId(landed) &&
        landed != createReturnId_ &&
        (createPhase_ == CreatePhase::Clicked ||
         provisionalId_ == landed ||
         (provisionalId_.empty() &&
          now - createSince_ < 60.0))) {
        if (provisionalId_ != landed) {
            createdId_ = landed;
            provisionalId_ = landed;
            currentId_ = landed;
            haveCurrent_ = true;
            if (!bindNameOnLand_.empty())
                bindEntry(bindNameOnLand_, landed);
            currentName_.clear();
            if (enabled_) selectedId_ = landed;
            note.chatChanged = true;
            note.created = true;
            setSpecialStatus(
                "CHAT-CREATE: OK (PROVISIONAL)");
        }
        return note;
    }
    // Provisional page still showing the pre-create chat
    // (no navigation yet): nothing to adopt or drop.
    if (provisional_ && provisionalId_.empty() &&
        landed == createReturnId_ &&
        createPhase_ == CreatePhase::Clicked)
        return note;

    if (pending_ && pendingRow_) {
        if (validChatId(landed) &&
            landed != pendingFromId_) {
            // Row click landed: capture name -> id.
            knownIds_[pendingRowName_] = landed;
            for (ChatEntry& e : entries_)
                if (!e.main && e.name == pendingRowName_)
                    e.id = landed;
            note.landed = true;
            note.chatChanged = landed != currentId_;
            currentId_ = landed;
            haveCurrent_ = true;
            currentName_ = pendingRowName_;
            if (enabled_) selectedId_ = landed;
            pending_ = false;
            pendingRow_ = false;
            mismatchCount_ = 0;
            specialStatus_ = false;
            refreshIdleStatus();
            return note;
        }
        if (now - pendingSince_ < 3.0) return note;
        if (landed == lastMismatchId_)
            ++mismatchCount_;
        else {
            lastMismatchId_ = landed;
            mismatchCount_ = 1;
        }
        if (mismatchCount_ < 2 &&
            now - pendingSince_ < 20.0)
            return note;
        note.fellBack = true;
        fallbackPending_ = true;
        fallbackId_ = pendingRowName_;
        pending_ = false;
        pendingRow_ = false;
        currentId_ = landed;
        haveCurrent_ = true;
        if (enabled_) selectedId_ = landed;
        setSpecialStatus("CHAT-SWITCH: ROW SWITCH FELL BACK");
        return note;
    }
    if (pending_) {
        ChatSwitchOutcome outcome =
            chatSwitchOutcome(pendingId_, landed, true);
        if (outcome == ChatSwitchOutcome::Landed) {
            note.landed = true;
            note.chatChanged = landed != currentId_;
            currentId_ = landed;
            haveCurrent_ = true;
            if (enabled_) selectedId_ = landed;
            pending_ = false;
            mismatchCount_ = 0;
            if (createPhase_ == CreatePhase::Returning &&
                landed == createReturnId_) {
                createPhase_ = CreatePhase::None;
                setSpecialStatus("CHAT-CREATE: OK");
            } else {
                specialStatus_ = false;
                refreshIdleStatus();
            }
            return note;
        }
        // Mismatch: the pre-navigation page polls as the old
        // chat first, and a slow SPA redirect needs time.
        // Only settled, repeated mismatch readings count as
        // the deleted/archived-thread fallback.
        if (now - pendingSince_ < 3.0) return note;
        if (landed == lastMismatchId_)
            ++mismatchCount_;
        else {
            lastMismatchId_ = landed;
            mismatchCount_ = 1;
        }
        if (mismatchCount_ < 2 &&
            now - pendingSince_ < 20.0)
            return note;
        note.fellBack = true;
        note.chatChanged = landed != currentId_;
        fallbackPending_ = true;
        fallbackId_ = pendingId_;
        pending_ = false;
        mismatchCount_ = 0;
        currentId_ = landed;
        haveCurrent_ = true;
        // Selected follows where we actually landed, so
        // reconnect/auto-reload does not navigate back into
        // the thread that just redirected away.
        if (enabled_) selectedId_ = landed;
        if (createPhase_ == CreatePhase::Returning) {
            createPhase_ = CreatePhase::None;
            setSpecialStatus(
                "CHAT-CREATE: OK, RETURN FELL BACK TO " +
                shortId(landed));
        } else {
            setSpecialStatus("CHAT-SWITCH: FELL BACK TO " +
                             shortId(landed));
        }
        return note;
    }

    if (!haveCurrent_) {
        // Adoption after (re)connect: record where the page
        // is without overwriting the selected chat; the
        // adapter navigates if that differs from desired.
        currentId_ = landed;
        haveCurrent_ = true;
        if (!bindNameOnLand_.empty() && validChatId(landed)) {
            currentName_ = bindNameOnLand_;
            bindEntry(bindNameOnLand_, landed);
        }
        refreshIdleStatus();
        return note;
    }
    if (landed != currentId_) {
        // Manual navigation in the page itself. Follow it,
        // so a later reconnect does not yank the user back.
        // Leaving a provisional new chat before it joins
        // the list drops the provisional state.
        provisional_ = false;
        provisionalId_.clear();
        currentName_.clear();
        // An adopted entry that materialized before its
        // URL was captured binds to the id just landed on
        // (that landing IS the created chat arriving).
        if (!bindNameOnLand_.empty() && validChatId(landed)) {
            currentName_ = bindNameOnLand_;
            bindEntry(bindNameOnLand_, landed);
        }
        currentId_ = landed;
        note.chatChanged = true;
        if (enabled_ && createPhase_ == CreatePhase::None)
            selectedId_ = landed;
        specialStatus_ = false;
        refreshIdleStatus();
    }
    return note;
}

bool ChatSwitchTracker::noteScan(
    const ChatListScanResult& scan) {
    // /thread/new (just-created provisional chat) has no
    // サイドチャット section in the DOM (device log
    // 2026-12-27 scan#86-95): the scan returns main-only.
    // Replacing the known list with that erased every
    // side chat from the list/dock and made cancelling
    // back to the previous chat impossible. Retain the
    // last known list until a scan sees the section
    // again; present-but-empty still replaces (genuine
    // deletions reconcile then).
    int scanSide = 0;
    for (const ChatEntry& e : scan.entries)
        if (!e.main) ++scanSide;
    int knownSide = 0;
    for (const ChatEntry& e : entries_)
        if (!e.main) ++knownSide;
    retainedList_ = scanSide == 0 && knownSide > 0 &&
                    !scan.sectionFound;
    if (retainedList_) {
        // Stale current-row hints would mark the previous
        // chat current; the provisional chat is current.
        for (ChatEntry& e : entries_) e.currentHint = false;
        refreshIdleStatus();
        return false;
    }
    if (!scan.entries.empty()) {
        std::vector<ChatEntry> prevEntries = entries_;
        entries_ = scan.entries;
        for (ChatEntry& e : entries_) {
            if (e.main) continue;
            e.name = stripChatDisplaySuffix(e.name);
            if (!e.id.empty() && !e.name.empty())
                knownIds_[e.name] = e.id;
            else {
                auto it = knownIds_.find(e.name);
                if (it != knownIds_.end()) e.id = it->second;
            }
        }
        // A pending adoption binding whose id has since
        // been captured from the URL.
        if (!bindNameOnLand_.empty() &&
            validChatId(currentId_)) {
            currentName_ = bindNameOnLand_;
            bindEntry(bindNameOnLand_, currentId_);
        }
        // Rename of the bound current entry (無題のスレッド
        // -> テスト02 once titled, device log 2026-12-27
        // scan#6): the old name vanished and an unknown
        // name sits at the same list position. Rebind so
        // the row stays marked current and the persisted
        // mapping follows the new title.
        if (!provisional_ && haveCurrent_ &&
            validChatId(currentId_) &&
            currentEntryId().empty()) {
            int prevIndex = -1;
            std::string prevName;
            for (size_t i = 0; i < prevEntries.size(); ++i)
                if (!prevEntries[i].main &&
                    prevEntries[i].id == currentId_) {
                    prevIndex = (int)i;
                    prevName = prevEntries[i].name;
                    break;
                }
            bool prevStillListed = false;
            for (const ChatEntry& e : entries_)
                if (!e.main && e.name == prevName)
                    prevStillListed = true;
            if (prevIndex >= 0 && !prevStillListed &&
                prevIndex < (int)entries_.size()) {
                ChatEntry& cand =
                    entries_[(size_t)prevIndex];
                auto known = knownIds_.find(cand.name);
                if (!cand.main && cand.id.empty() &&
                    !cand.name.empty() &&
                    cand.name != prevName &&
                    (known == knownIds_.end() ||
                     known->second == currentId_)) {
                    auto old = knownIds_.find(prevName);
                    if (old != knownIds_.end() &&
                        old->second == currentId_)
                        knownIds_.erase(old);
                    bindEntry(cand.name, currentId_);
                    currentName_ = cand.name;
                }
            }
        }
        // Current-row hint: name tracking even when the
        // row has no DOM id / switching is disabled. The
        // URL stays authoritative for which chat is open;
        // a hint that contradicts a known URL id only
        // contributes when it matches that id (or the URL
        // id is not known yet).
        for (ChatEntry& e : entries_) {
            if (!e.currentHint) continue;
            if (e.main) {
                if (haveCurrent_ && currentId_.empty() &&
                    !provisional_)
                    currentName_.clear();
            } else if (!provisional_ &&
                       (e.id.empty() || !haveCurrent_ ||
                        e.id == currentId_ ||
                        currentId_.empty())) {
                currentName_ = e.name;
                if (haveCurrent_ &&
                    validChatId(currentId_) &&
                    (e.id.empty() || e.id == currentId_))
                    // The page marks this row open and the
                    // URL names the thread: bind them, so
                    // the list marks it current too.
                    bindEntry(e.name, currentId_);
            }
        }
        // Entry matching the URL id names the current chat
        // (covers title changes after adoption).
        if (!provisional_)
            for (const ChatEntry& e : entries_)
                if (!e.main &&
                    chatEntryIsCurrent(e, currentId_) &&
                    !e.name.empty())
                    currentName_ = e.name;
    }
    bool verified = false;
    if (provisional_ ||
        createPhase_ == CreatePhase::Clicked) {
        // The new chat materializes at the TOP of the list
        // once titled (first message) or as 無題のスレッド
        // (call started). Adopt the first side entry that
        // was not there before the click (count-aware, so
        // a second 無題のスレッド still counts), or the
        // entry whose id the creation navigation captured.
        std::map<std::string, int> seen;
        for (ChatEntry& e : entries_) {
            if (e.main) continue;
            std::string key = e.id.empty()
                                  ? "row:" + e.name
                                  : e.id;
            int nth = ++seen[key];
            int before = 0;
            auto it = createBeforeCounts_.find(key);
            if (it != createBeforeCounts_.end())
                before = it->second;
            bool isNew = nth > before;
            bool isCaptured = !provisionalId_.empty() &&
                              e.id == provisionalId_;
            if (!isNew && !isCaptured) continue;
            // The row usually has no DOM id; the thread id
            // is the one creation navigation captured from
            // the URL (provisionalId_ / currentId_). Bind
            // it to the row NOW: without this the adopted
            // chat was current by id but no list row
            // matched, so nothing was marked current until
            // switching away and back (device 2026-12-27).
            std::string boundId = e.id;
            if (boundId.empty()) boundId = provisionalId_;
            if (boundId.empty() &&
                validChatId(currentId_) &&
                currentId_ != createReturnId_)
                boundId = currentId_;
            createdId_ = boundId;
            provisional_ = false;
            provisionalId_.clear();
            createPhase_ = CreatePhase::None;
            currentName_ = e.name;
            if (!boundId.empty()) {
                currentId_ = boundId;
                haveCurrent_ = true;
                if (enabled_) selectedId_ = boundId;
                bindEntry(e.name, boundId);
            } else {
                // Materialized before the URL was captured:
                // bind on the landing reading instead.
                bindNameOnLand_ = e.name;
            }
            setSpecialStatus("CHAT-CREATE: OK");
            verified = true;
            break;
        }
    }
    refreshIdleStatus();
    return verified;
}

void ChatSwitchTracker::beginCreate(
    double now, const std::vector<std::string>& beforeIds,
    const std::string& returnId,
    const std::string& clickedLabel) {
    (void)clickedLabel;
    createPhase_ = CreatePhase::Clicked;
    createSince_ = now;
    createBeforeIds_ = beforeIds;
    createBeforeCounts_.clear();
    for (const std::string& k : beforeIds)
        ++createBeforeCounts_[k];
    createReturnId_ = returnId;
    // Remember the chat to cancel back to (entry form, so
    // an id-less previous chat can be row-clicked back).
    createReturnEntry_ = ChatEntry{"", "", true, ""};
    for (const ChatEntry& e : entries_) {
        if (returnId.empty() ? e.main
                             : (!e.main && e.id == returnId)) {
            createReturnEntry_ = e;
            break;
        }
    }
    if (!returnId.empty() &&
        createReturnEntry_.main) {
        createReturnEntry_.main = false;
        createReturnEntry_.id = returnId;
        createReturnEntry_.name = currentName_;
    }
    createdId_.clear();
    // Provisional current chat from the click on: the
    // page is (moving to) the new side chat, which only
    // joins the list once titled / called in.
    provisional_ = true;
    provisionalId_.clear();
    bindNameOnLand_.clear();
    currentName_.clear();
    setSpecialStatus("CHAT-CREATE: CLICKED (PROVISIONAL)");
}

void ChatSwitchTracker::noteCreateNotFound(
    const std::string& detail) {
    (void)detail;
    createPhase_ = CreatePhase::None;
    setSpecialStatus("CHAT-CREATE: CONTROL NOT FOUND");
}

void ChatSwitchTracker::noteCreateRefused(
    const std::string& reason) {
    setSpecialStatus("CHAT-CREATE: REFUSED (" + reason + ")");
}

bool ChatSwitchTracker::checkTimeouts(double now) {
    bool changed = false;
    if (pending_ && now - pendingSince_ > 30.0) {
        pending_ = false;
        pendingRow_ = false;
        setSpecialStatus("CHAT-SWITCH: TIMEOUT TO " +
                         shortId(pendingId_));
        changed = true;
    }
    if (createPhase_ == CreatePhase::Clicked &&
        now - createSince_ > 15.0) {
        createPhase_ = CreatePhase::None;
        if (provisional_ && provisionalId_.empty() &&
            currentId_ == createReturnId_) {
            // Clicked but the page never moved and nothing
            // joined the list: not a new chat after all.
            provisional_ = false;
            setSpecialStatus("CHAT-CREATE: UNVERIFIED");
        } else {
            // On the new chat page; provisional display
            // stays until it materializes or the user
            // switches away.
            setSpecialStatus(
                "CHAT-CREATE: OK (PROVISIONAL)");
        }
        changed = true;
    } else if (createPhase_ == CreatePhase::Returning &&
               now - createSince_ > 30.0) {
        createPhase_ = CreatePhase::None;
        setSpecialStatus("CHAT-CREATE: OK (RETURN UNVERIFIED)");
        changed = true;
    }
    return changed;
}

bool ChatSwitchTracker::takeFallback(std::string& failedId) {
    if (!fallbackPending_) return false;
    failedId = fallbackId_;
    fallbackPending_ = false;
    fallbackId_.clear();
    return true;
}

// --- ChatSwitchControl ---

void ChatSwitchControl::setSwitching(
    bool enabled, const std::string& selectedId) {
    std::string id = validChatId(selectedId) ? selectedId : "";
    std::lock_guard<std::mutex> lock(mutex_);
    if (haveRequested_ && enabled == requestedEnabled_ &&
        id == requestedSelectedId_)
        return;
    haveRequested_ = true;
    requestedEnabled_ = enabled;
    requestedSelectedId_ = id;
    ChatSwitchCommand cmd;
    cmd.type = ChatSwitchCommand::Type::SetSwitching;
    cmd.enabled = enabled;
    cmd.id = id;
    commands_.push_back(cmd);
}

void ChatSwitchControl::setSwitching(
    bool enabled, const std::string& selectedId,
    const std::map<std::string, std::string>& knownIds) {
    setSwitching(enabled, selectedId);
    std::lock_guard<std::mutex> lock(mutex_);
    ChatSwitchCommand cmd;
    cmd.type = ChatSwitchCommand::Type::SetSwitching;
    cmd.enabled = enabled;
    cmd.id = validChatId(selectedId) ? selectedId : "";
    cmd.knownIds = knownIds;
    commands_.push_back(cmd);
}

bool ChatSwitchControl::requestSwitchEntry(
    const ChatEntry& entry) {
    if (!entry.main && entry.id.empty() &&
        entry.name.empty())
        return false;
    if (!entry.id.empty() && !validChatId(entry.id))
        return false;
    std::lock_guard<std::mutex> lock(mutex_);
    if (!requestedEnabled_) return false;
    if (!entry.id.empty() || entry.main)
        requestedSelectedId_ = entry.id;
    ChatSwitchCommand cmd;
    cmd.type = ChatSwitchCommand::Type::Switch;
    cmd.enabled = true;
    cmd.id = entry.id;
    cmd.entry = entry;
    commands_.push_back(cmd);
    return true;
}

std::map<std::string, std::string>
ChatSwitchControl::knownIds() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return snapshot_.knownIds;
}

bool ChatSwitchControl::requestSwitch(const std::string& id) {
    if (!id.empty() && !validChatId(id)) return false;
    std::lock_guard<std::mutex> lock(mutex_);
    if (!requestedEnabled_) return false;
    requestedSelectedId_ = id;
    ChatSwitchCommand cmd;
    cmd.type = ChatSwitchCommand::Type::Switch;
    cmd.enabled = true;
    cmd.id = id;
    cmd.entry.id = id;
    cmd.entry.main = id.empty();
    commands_.push_back(cmd);
    return true;
}

void ChatSwitchControl::requestCreate() {
    std::lock_guard<std::mutex> lock(mutex_);
    ChatSwitchCommand cmd;
    cmd.type = ChatSwitchCommand::Type::Create;
    commands_.push_back(cmd);
}

void ChatSwitchControl::requestRescan() {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const ChatSwitchCommand& c : commands_)
        if (c.type == ChatSwitchCommand::Type::Rescan)
            return;  // coalesce
    ChatSwitchCommand cmd;
    cmd.type = ChatSwitchCommand::Type::Rescan;
    commands_.push_back(cmd);
}

// --- ChatListScanScheduler ---

ChatScanDecision ChatListScanScheduler::decide(
    double now, bool enabled, bool pageUsable,
    bool loginLikely, bool switchPending, bool inCall,
    bool createInProgress) const {
    if (!enabled) return ChatScanDecision::Disabled;
    if (!pageUsable || loginLikely)
        return ChatScanDecision::NotUsable;
    if (switchPending) return ChatScanDecision::Pending;
    if (immediate_) return ChatScanDecision::Run;
    if (now < nextDue_) return ChatScanDecision::NotDue;
    if (inCall && sideKnown_ && !createInProgress)
        return ChatScanDecision::InCallKnown;
    return ChatScanDecision::Run;
}

void ChatListScanScheduler::noteScanStarted(
    double now, bool inCall, bool createInProgress) {
    immediate_ = false;
    ++scanCount_;
    lastStart_ = now;
    double interval = createInProgress ? 1.0
                      : !sideKnown_    ? 2.0
                      : inCall         ? 10.0
                                       : 5.0;
    nextDue_ = now + interval;
}

void ChatListScanScheduler::noteScanResult(int sideEntries) {
    sideKnown_ = sideEntries > 0;
    // The scan that just found the list was armed at the
    // hunting cadence; stretch to the normal one.
    if (sideKnown_ && nextDue_ < lastStart_ + 5.0)
        nextDue_ = lastStart_ + 5.0;
}

bool ChatSwitchControl::requestedEnabled() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return requestedEnabled_;
}

std::vector<ChatSwitchCommand>
ChatSwitchControl::drainCommands() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<ChatSwitchCommand> out;
    out.swap(commands_);
    return out;
}

void ChatSwitchControl::publish(
    const ChatSwitchSnapshot& snapshot) {
    std::lock_guard<std::mutex> lock(mutex_);
    snapshot_ = snapshot;
}

void ChatSwitchControl::pushFallback(
    const std::string& failedId) {
    std::lock_guard<std::mutex> lock(mutex_);
    fallbacks_.push_back(failedId);
}

void ChatSwitchControl::holdStatus(const std::string& status) {
    std::lock_guard<std::mutex> lock(mutex_);
    heldStatus_ = status;
    heldUntil_ = steadySeconds() + 5.0;
}

std::vector<ChatEntry> ChatSwitchControl::entries() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (snapshot_.entries.empty())
        return {ChatEntry{"", "", true}};
    return snapshot_.entries;
}

std::string ChatSwitchControl::currentId() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return snapshot_.currentId;
}

bool ChatSwitchControl::haveCurrentChat() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return snapshot_.haveCurrent;
}

bool ChatSwitchControl::provisionalNewChat() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return snapshot_.provisionalNewChat;
}

std::string ChatSwitchControl::currentChatName() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return snapshot_.currentName;
}

std::string ChatSwitchControl::status() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!heldStatus_.empty() &&
        steadySeconds() < heldUntil_)
        return heldStatus_;
    if (snapshot_.status.empty()) return "CHAT-SWITCH: OFF";
    return snapshot_.status;
}

bool ChatSwitchControl::consumeFallback(
    std::string& failedId) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (fallbacks_.empty()) return false;
    failedId = fallbacks_.front();
    fallbacks_.erase(fallbacks_.begin());
    return true;
}

}  // namespace muse_voice
