#pragma once
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace muse_voice {

// Chat switching (side chats): the Muse web page addresses a
// side chat as /thread/<id> on the same origin as the main
// chat (which lives at the origin root). This module is the
// platform-independent core shared by the CDP browser adapter
// and the embedded WebView2 adapter: id/URL rules, the dock
// candidate state the UI cycles through, the in-page chat-list
// discovery / new-side-chat probe scripts (the page DOM is not
// an API, so discovery is heuristic and heavily logged), and
// the switch/create tracking state machine both adapters drive
// from their worker threads. Everything is inert while chat
// switching is disabled (the default): the effective URL is
// then the configured base URL, byte for byte.

struct ChatEntry {
    std::string id;    // "" = main, or not yet known
    std::string name;  // display name (time suffix stripped)
    bool main = false;
    // Exact sidebar row text (name + relative-time suffix)
    // for rows discovered in the サイドチャット section.
    // Device log 2026-12-26 proved those rows carry no id
    // or href anywhere in the DOM, so switching to one
    // clicks its row and captures the id from the URL.
    std::string rowText;
    // The page marks this row as the open chat
    // (aria-current / selected styling). Lets the current
    // name be tracked even when the row has no DOM id and
    // switching is disabled (manual browser navigation).
    bool currentHint = false;
};
// Stable identity across scans: main, known id, else the
// display name (row text changes as relative time ticks).
std::string chatEntryKey(const ChatEntry& e);
bool chatEntryIsCurrent(const ChatEntry& e,
                        const std::string& currentId);
// Display name with sidebar decorations removed: the
// relative-time suffix and the unread marker
// (未読のアップデート / unread updates), in either order
// and combined with a time (名前未読のアップデート2h,
// 名前2h未読のアップデートたった今). Row text is never
// passed through this: it stays exact for row clicking.
std::string stripChatDisplaySuffix(const std::string& name);

struct ChatSwitchSettings {
    bool enabled = false;
    bool dockVisible = true;
    bool dockRight = true;
    std::string selectedId;  // "" = main chat
    // Learned display-name -> thread id mappings, captured
    // when a row click lands on /thread/<id>. Persisted so
    // reconnect/restart can navigate directly.
    std::map<std::string, std::string> knownIds;
};

// A thread id as it may appear in /thread/<id>: URL-safe
// token, 1..128 chars. The empty string is the main-chat
// sentinel, not a valid thread id.
bool validChatId(const std::string& id);
// "" for the main chat (and for an invalid id, which must
// never reach a URL), else "/thread/<id>".
std::string chatPathForId(const std::string& id);
// The URL the adapters navigate to. Disabled, or an empty /
// invalid selected id, returns baseUrl unchanged. Otherwise
// origin + /thread/<id>: any path/query/fragment the base
// URL carried is stripped, so a base saved while a side chat
// was open cannot pin the app to that chat.
std::string effectiveChatUrl(const std::string& baseUrl,
                             bool enabled,
                             const std::string& selectedId);
// Thread id from a page URL (full or relative), "" for the
// root and for any non-/thread/<id> path.
std::string parseChatIdFromUrl(const std::string& url);
// Next candidate index when cycling a dock of `count`
// entries from `current` by `dir` (+1 / -1; other magnitudes
// wrap by modulo, 0 keeps a valid current). Wraps around;
// count <= 0 returns -1. An out-of-range current enters at
// the first entry going forward, the last going backward.
int cycleChatIndex(int count, int current, int dir);
// Index of `id` in entries, -1 when absent.
int findChatIndex(const std::vector<ChatEntry>& entries,
                  const std::string& id);

// Dock candidate state: cycling moves only the candidate;
// the current chat changes only when the UI confirms a
// different candidate (confirmTarget) and the switch lands
// (setCurrent / a fresh setEntries).
class ChatCandidateState {
public:
    // Replace the entry list and the current chat. The
    // candidate is kept when it is still present, else it
    // falls back to the current chat when present, else to
    // the first entry (none when the list is empty).
    void setEntries(std::vector<ChatEntry> entries,
                    const std::string& currentId);
    const std::vector<ChatEntry>& entries() const {
        return entries_;
    }
    std::string currentId() const { return currentId_; }
    // Candidate id, "" when there is no candidate -- note ""
    // is also the main chat's id; candidateIndex() < 0 is
    // what distinguishes "no candidate".
    std::string candidateId() const;
    int candidateIndex() const { return candidateIndex_; }
    void cycle(int dir);
    bool candidateIsCurrent() const;
    // False when there is no candidate or the candidate is
    // already the current chat; otherwise idOut receives
    // the chat to switch to.
    bool confirmTarget(std::string& idOut) const;
    bool confirmTargetEntry(ChatEntry& entryOut) const;
    void setCurrent(const std::string& id);

private:
    std::vector<ChatEntry> entries_;
    std::string currentId_;
    int candidateIndex_ = -1;
};

enum class ChatSwitchOutcome {
    Pending,         // page not known yet; keep waiting
    Landed,          // landed on the requested chat
    FellBackToMain,  // known page, different chat: the
                     // requested thread redirected away
                     // (deleted / archived / no access)
};
// requestedId "" is the main chat: it has Landed exactly
// when landedId is also "".
ChatSwitchOutcome chatSwitchOutcome(
    const std::string& requestedId,
    const std::string& landedId, bool pageKnown);

// Controller / dock chat-switch actions. Next/Previous
// cycle the candidate only (no web navigation); Confirm
// asks for a switch to the candidate. While chat switching
// is disabled every action is a complete no-op: no
// candidate change, no switch target, nothing for the
// caller to act on (user-confirmed requirement).
enum class ChatSwitchAction { Next, Previous, Confirm };
bool applyChatSwitchAction(bool enabled,
                           ChatCandidateState& candidate,
                           ChatSwitchAction action,
                           std::string& switchTargetOut);
bool applyChatSwitchAction(bool enabled,
                           ChatCandidateState& candidate,
                           ChatSwitchAction action,
                           ChatEntry& switchTargetOut);

// --- Chat-list discovery (shared in-page probe) ---

// Result of one discovery scan. entries always starts with
// the synthesized main chat (id "", name "", main=true),
// followed by side chats in page order, deduped, capped at
// 100. Rows from the サイドチャット section are entries
// even when their id is nowhere in the DOM (rowText set;
// switching clicks the row). noIdNames lists only those
// section rows, not unrelated page labels.
struct ChatListScanResult {
    bool ok = false;
    bool loginLikely = false;
    std::string url;
    std::vector<ChatEntry> entries;
    std::string strategy;  // contributing strategies, or "none"
    int selectorCount = 0; // switchable via configured selector
    int anchorCount = 0;   // switchable via /thread/ anchors
    int attrCount = 0;     // switchable via data-* attributes
    int sidebarCount = 0;  // switchable via sidebar rows
    int noIdCount = 0;     // named rows with no id anywhere
    int excludedCount = 0; // nav items skipped by label
    int sectionCount = 0;  // rows from the side-chat section
    // The サイドチャット section was present in the DOM.
    // Absent on the /thread/new page (device 2026-12-27):
    // a scan there returns main-only, which must NOT
    // replace a known list. Present-but-empty is a genuine
    // empty list (deletions reconcile).
    bool sectionFound = false;
    std::vector<std::string> noIdNames;
    // Bounded diagnostic: section found/rows/end marker and
    // controls near the section header (label/aria/title).
    std::string diagDetail;
    // One-line diagnostic (counts + strategy).
    std::string diag() const;
};

// Builds the discovery script. `selector` is the optional
// browser_chat_list_selector config value; when set it is
// tried first (it may point at the list container or at the
// entry elements). The script returns a JSON string for
// parseChatListScanResult, never clicks, and bails out
// immediately on a sign-in form (login wait rules).
// openList=false is the name-tracking-only scan used
// while switching is disabled: it never clicks the
// collapsed-list toggle, it only reads what is shown.
std::string buildChatListScanJs(const std::string& selector,
                                bool openList = true);
bool parseChatListScanResult(const std::string& json,
                             ChatListScanResult& out);
// Log line listing what a scan found ("name<id> ..."), for
// the adapters' change-only discovery logging. Chat names
// are the user's own and the log is local, like the button
// label diagnostics the probe already logs.
std::string chatListScanLogLine(const ChatListScanResult& scan);

// --- New side chat creation (shared in-page probe) ---

struct CreateSideChatResult {
    bool ok = false;
    bool clicked = false;
    bool loginLikely = false;
    std::string label;   // control that was clicked
    std::string detail;  // clicked:... / not-found / login-wait
    std::string url;     // page URL after the click settled
    std::string candidates;  // labels seen, when not found
};

// Builds the creation script: one bounded click on the
// new-side-chat control (Japanese/English labels, then a
// +/plus icon button in the sidebar chrome; if none is
// visible it opens the sidebar once via its toggle and
// retries). Returns a JSON string for
// parseCreateSideChatResult. Never clicks on a sign-in form
// or a call control.
std::string buildCreateSideChatJs();
bool parseCreateSideChatResult(const std::string& json,
                               CreateSideChatResult& out);

// Row-click switch for a section row without a known id:
// clicks the exact row text (else a unique stripped-name
// match) in the サイドチャット section, waits, and
// reports the resulting URL for id capture. Bounded, one
// click, never on a sign-in form or call control.
std::string buildChatRowClickJs(const std::string& name,
                                const std::string& rowText);
using ChatRowClickResult = CreateSideChatResult;
bool parseChatRowClickResult(const std::string& json,
                             ChatRowClickResult& out);

// Chat-list scan scheduling, shared by both adapters.
// Device log 2026-12-26 (b8740bc0): the only scan ran
// before navigation completed (section not in the DOM
// yet) and identical later results were log-suppressed,
// so it looked -- and effectively was -- one early scan
// with an empty list forever. The scheduler therefore
// (a) never scans before the page is usable, (b) rescans
// promptly on usable/name/navigation edges and on UI
// request (list tab opened, dock shown, feature enabled,
// before create/switch), and (c) keeps a short cadence
// until side entries are known. Times are monotonic
// seconds supplied by the caller (pure, unit-testable).
enum class ChatScanDecision {
    Run,
    Disabled,
    NotUsable,   // page still loading / login / error
    Pending,     // a switch is landing; scan after
    NotDue,      // cadence not reached yet
    InCallKnown  // in a call with a known list; slow down
};
class ChatListScanScheduler {
public:
    // Ask for a scan at the next opportunity (edge/UI
    // trigger). Repeated requests coalesce.
    void requestImmediate() { immediate_ = true; }
    bool immediatePending() const { return immediate_; }
    // Decide whether a scan may start now. On Run the
    // caller must call noteScanStarted() (which arms the
    // next cadence slot); other decisions leave the
    // immediate request armed so an edge is never lost
    // to a busy script slot or a loading page.
    ChatScanDecision decide(double now, bool enabled,
                            bool pageUsable, bool loginLikely,
                            bool switchPending, bool inCall,
                            bool createInProgress) const;
    void noteScanStarted(double now, bool inCall,
                         bool createInProgress);
    // Feed a finished scan: side entries known switches
    // the cadence from "hunting" (2 s) to normal.
    void noteScanResult(int sideEntries);
    bool sideKnown() const { return sideKnown_; }
    int scanCount() const { return scanCount_; }
    double nextDue() const { return nextDue_; }

private:
    bool immediate_ = true;  // first scan once usable
    bool sideKnown_ = false;
    int scanCount_ = 0;
    double nextDue_ = 0;
    double lastStart_ = 0;
};

// --- Adapter-side tracking (worker thread) ---

struct ChatSwitchSnapshot {
    bool enabled = false;
    std::string selectedId;
    std::string currentId;
    std::string status;  // short ASCII diag/status line
    std::vector<ChatEntry> entries;
    std::map<std::string, std::string> knownIds;
    // Current-chat name tracking (always on, even while
    // switching is disabled): haveCurrent=false until a
    // page reading identifies the open chat;
    // provisionalNewChat is a just-created side chat that
    // has not joined the list yet (display name is the
    // localized "new side chat"); currentName is the
    // entry name when known ("" for main / unknown).
    bool haveCurrent = false;
    bool provisionalNewChat = false;
    std::string currentName;
};

// What one page reading changed, so the adapter can clear
// cached chat messages / navigate back after creation.
struct ChatPageNote {
    bool chatChanged = false;   // current chat is another one
    bool landed = false;        // pending switch landed
    bool fellBack = false;      // pending switch redirected
    bool navigateBack = false;  // creation moved the page;
                                // return to the previous chat
    bool created = false;       // creation verified by URL
};

// Switch/create state machine shared by both web adapters.
// Times are monotonic seconds supplied by the caller (pure
// and unit-testable). The adapter owns navigation: it asks
// desiredId(), navigates when the page is known to be
// elsewhere, then calls beginPending(); page readings come
// back through notePage().
class ChatSwitchTracker {
public:
    ChatSwitchTracker();

    bool enabled() const { return enabled_; }
    std::string selectedId() const { return selectedId_; }
    // Chat the page should show: the selected chat while
    // enabled, the main chat while disabled.
    std::string desiredId() const {
        return enabled_ ? selectedId_ : std::string();
    }
    std::string currentId() const { return currentId_; }
    // A page reading has identified the current chat since
    // the last (dis)connect. Before that, currentId() is
    // stale and must not be "corrected" by navigation.
    bool haveCurrent() const { return haveCurrent_; }
    bool provisionalNewChat() const { return provisional_; }
    // Display name of the open chat from the entry list /
    // current-row hint ("" for main, unknown, and while a
    // provisional new chat is up: the UI labels that).
    std::string currentName() const;
    // Id bound to the current chat's list entry, "" when
    // the entry is not (yet) bound. After creation
    // adoption this must equal currentId(), or the list
    // cannot mark the row current (device log
    // 2026-12-27: adopted 無題のスレッド row stayed
    // unmarked until switching away and back).
    std::string currentEntryId() const;
    bool pending() const { return pending_; }
    // Last scan had no side-chat section (e.g. the
    // /thread/new page) and the previous known list was
    // retained instead of being replaced by main-only.
    bool retainedList() const { return retainedList_; }
    // Chat that was open before creation began: cancelling
    // a provisional new chat is switching back to it.
    ChatEntry createReturnEntry() const {
        return createReturnEntry_;
    }
    bool createInProgress() const {
        return createPhase_ != CreatePhase::None;
    }
    const std::vector<ChatEntry>& entries() const {
        return entries_;
    }
    std::string status() const { return status_; }
    ChatSwitchSnapshot snapshot() const;

    // Apply enabled/selected (settings UI / config). True
    // when anything changed, i.e. the adapter should
    // navigate to the (new) effective URL once connected.
    bool setSwitching(bool enabled,
                      const std::string& selectedId);
    void setKnownIds(
        const std::map<std::string, std::string>& known);
    const std::map<std::string, std::string>& knownIds()
        const {
        return knownIds_;
    }
    bool rowSwitchPending() const { return pendingRow_; }
    // Switch by clicking a sidebar row (id not yet known).
    bool requestSwitchRow(const ChatEntry& entry);
    void beginPendingRow(const std::string& name, double now);
    void noteRowClickFailed(const std::string& detail);
    // User confirmed a switch to `id` ("" = main). False
    // (with a status line) when disabled or the id is
    // invalid; the adapter navigates on true.
    bool requestSwitch(const std::string& id);
    // Navigation to `id` was dispatched; watch page
    // readings for the landing / fallback.
    void beginPending(const std::string& id, double now);
    void noteNavigateFailed(const std::string& id);
    // Switch is deferred because a call is up (navigating
    // would drop it); status line only.
    void noteWaitingForCallEnd();
    // Connection lost / reconnecting: the next page reading
    // is an adoption, not a manual switch, so it must not
    // overwrite the selected chat.
    void noteDisconnected();

    // One page reading. pageKnown must be false for login
    // wait, error pages and non-Muse URLs: those readings
    // say nothing about which chat is open. A mismatch
    // against a pending switch only counts after a settle
    // grace (the pre-navigation page still polls as the old
    // chat) and two consecutive readings, so a deleted
    // thread's redirect to main is told apart from a slow
    // navigation.
    ChatPageNote notePage(const std::string& url,
                          bool pageKnown, double now);
    // Feed one discovery scan. Returns true when the scan
    // verified a creation (a new id appeared in the list).
    bool noteScan(const ChatListScanResult& scan);
    // Creation click dispatched and reported clicked.
    // beforeIds are the entry keys known before the click
    // (id, or "row:<name>"); returnId is the chat that was
    // open before. The page moves to the new chat and
    // STAYS there (provisional current chat, call may
    // start at once); when the chat materializes in the
    // list (first message titles it, a call adds it as
    // 無題のスレッド) noteScan adopts it. Switching away
    // before then drops the provisional state.
    void beginCreate(double now,
                     const std::vector<std::string>& beforeIds,
                     const std::string& returnId,
                     const std::string& clickedLabel);
    void noteCreateNotFound(const std::string& detail);
    void noteCreateRefused(const std::string& reason);
    // Periodic timeout checks (pending switch, creation
    // verification). True when the status changed.
    bool checkTimeouts(double now);
    // Move a pending fallback notice out (the adapter
    // republishes it through ChatSwitchControl so the UI
    // can consume it exactly once).
    bool takeFallback(std::string& failedId);

private:
    enum class CreatePhase { None, Clicked, Returning };
    void refreshIdleStatus();
    // Bind a list entry (by display name) to a thread id:
    // entry id + persisted name->id mapping, so the list
    // marks it current and rescans keep the binding.
    void bindEntry(const std::string& name,
                   const std::string& id);
    void setSpecialStatus(const std::string& status) {
        status_ = status;
        specialStatus_ = true;
    }

    bool enabled_ = false;
    std::string selectedId_;
    std::string currentId_;
    bool haveCurrent_ = false;
    std::vector<ChatEntry> entries_;
    std::string status_;
    bool specialStatus_ = false;
    bool pending_ = false;
    bool pendingRow_ = false;
    std::string pendingRowName_;
    std::string pendingFromId_;
    std::map<std::string, std::string> knownIds_;
    std::string pendingId_;
    double pendingSince_ = 0;
    int mismatchCount_ = 0;
    std::string lastMismatchId_;
    bool fallbackPending_ = false;
    std::string fallbackId_;
    CreatePhase createPhase_ = CreatePhase::None;
    double createSince_ = 0;
    std::string createReturnId_;
    ChatEntry createReturnEntry_;
    bool retainedList_ = false;
    std::vector<std::string> createBeforeIds_;
    std::string createdId_;
    bool provisional_ = false;
    std::string provisionalId_;
    std::string currentName_;
    // Adopted entry name still waiting for its thread id
    // (materialized in the list before the page URL was
    // captured); bound on the next page/scan reading.
    std::string bindNameOnLand_;
    std::map<std::string, int> createBeforeCounts_;
};

// Thread-safe bridge between the UI thread (IAdapter calls)
// and an adapter worker thread: queued commands in, published
// snapshot + fallback notices out. Both web adapters own one.
struct ChatSwitchCommand {
    enum class Type { SetSwitching, Switch, Create, Rescan };
    Type type = Type::SetSwitching;
    bool enabled = false;
    std::string id;  // selected / switch target
    ChatEntry entry;  // Switch target (row click if no id)
    std::map<std::string, std::string> knownIds;
};

class ChatSwitchControl {
public:
    // Queue an enabled/selected change (deduped against the
    // last requested values, so a per-frame call is cheap).
    void setSwitching(bool enabled,
                      const std::string& selectedId);
    void setSwitching(
        bool enabled, const std::string& selectedId,
        const std::map<std::string, std::string>& knownIds);
    // Queue a switch; false when switching was not requested
    // enabled or the id is invalid ("" = main is fine).
    bool requestSwitch(const std::string& id);
    bool requestSwitchEntry(const ChatEntry& entry);
    std::map<std::string, std::string> knownIds() const;
    void requestCreate();
    // Queue an immediate chat-list rescan (list tab opened,
    // dock shown, ...). No-op while switching is disabled.
    void requestRescan();
    bool requestedEnabled() const;
    std::vector<ChatSwitchCommand> drainCommands();

    void publish(const ChatSwitchSnapshot& snapshot);
    void pushFallback(const std::string& failedId);
    // A refusal the worker would otherwise overwrite on its
    // next publish (e.g. create refused during a call, seen
    // on the UI thread) is held for a few seconds.
    void holdStatus(const std::string& status);
    std::vector<ChatEntry> entries() const;
    std::string currentId() const;
    bool haveCurrentChat() const;
    bool provisionalNewChat() const;
    std::string currentChatName() const;
    std::string status() const;
    bool consumeFallback(std::string& failedId);

private:
    mutable std::mutex mutex_;
    bool requestedEnabled_ = false;
    std::string requestedSelectedId_;
    bool haveRequested_ = false;
    std::vector<ChatSwitchCommand> commands_;
    ChatSwitchSnapshot snapshot_;
    std::vector<std::string> fallbacks_;
    std::string heldStatus_;
    double heldUntil_ = 0;  // steady-clock seconds
};

}  // namespace muse_voice
