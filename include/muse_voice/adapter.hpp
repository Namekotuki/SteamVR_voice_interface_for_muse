#pragma once
#include <utility>
#include <string>
#include <vector>
#include "muse_voice/avatar.hpp"
#include "muse_voice/chat_log.hpp"  // ChatMessage (a25)
#include "muse_voice/chat_switch.hpp"  // ChatEntry
#include "muse_voice/state.hpp"

namespace muse_voice {

// Integration adapter: the seam between the overlay UI and whatever
// actually carries the voice conversation with the user's Muse.
// The connections offered in the settings UI are the external
// browser (browser_adapter.hpp) and the embedded browser
// (embedded_adapter.hpp), both driving Muse web. The two adapters
// below are config-file-only (a19: not shown in the UI):
//   - LoggingAdapter: records events, talks to nothing.
//   - HotkeyAdapter:  sends configurable OS hotkeys.
class IAdapter {
public:
    virtual ~IAdapter() = default;
    virtual void onEvent(AdapterEvent ev) = 0;
    virtual std::string name() const = 0;
    // Feedback from the backend (e.g. browser adapter observing the
    // web page): speaking started/stopped. Called every frame by
    // the shell; default is no feedback.
    virtual void pollFeedback(std::vector<UiEvent>&) {}
    // Non-empty replaces the wrist-panel subtitle (browser status /
    // caption). ASCII only: the panel font has no other glyphs.
    virtual std::string subtitleOverride() const { return ""; }
    // Short status for the dashboard, e.g. "CONNECTED IN CALL".
    virtual std::string statusLine() const { return ""; }
    // a17: name of the connected Muse as detected on the web
    // page, empty when unknown/not applicable. The
    // shell resolves it against display_name config.
    virtual std::string museName() const { return ""; }
    // a24: avatar image of the connected Muse, fetched from the
    // web page (each Muse's design differs; nothing is bundled).
    // Null when not connected / not fetched yet / fetch failed:
    // the UI then shows the generic Muse mark instead.
    virtual AvatarImagePtr museAvatar() const { return nullptr; }
    // b1: the fetched avatar is provisional -- grabbed on
    // the first screen before the connected Muse's name was
    // known, where the page may still show a default avatar.
    // It is re-fetched once the name is known; until then it
    // must not be persisted to the avatar cache.
    virtual bool museAvatarProvisional() const { return false; }
    // b3: the fetched avatar is suspected to be the page's
    // default picture (see avatar.hpp). It is shown, but
    // re-fetched periodically and not persisted to the
    // cache; a differing cached avatar wins on screen.
    virtual bool museAvatarSuspectDefault() const {
        return false;
    }
    // Bounded acceptance settled a suspect picture (see
    // AvatarAcceptanceTracker): trusted enough to stop
    // re-checking, but a differing cached avatar (e.g.
    // recovered from a live frame) still wins over it.
    virtual bool museAvatarAcceptedSuspect() const {
        return false;
    }
    // Persisted bounded acceptance, restored at startup
    // and polled back for saving when it settles.
    virtual void setAvatarAcceptance(
        uint64_t /*fingerprint*/, const std::string& /*name*/,
        const std::string& /*source*/) {}
    virtual uint64_t avatarAcceptedFingerprint() const {
        return 0;
    }
    virtual std::string avatarAcceptedName() const {
        return {};
    }
    virtual std::string avatarAcceptedSource() const {
        return {};
    }
    // b2: live animated avatar frame from the call screen,
    // for the chat-log overlay's left column ONLY (panel /
    // settings / dashboard icons stay on the still avatar).
    // Null outside a call or when capture fails.
    virtual AvatarImagePtr liveAvatar() const { return nullptr; }
    // b2: call-audio volume 0-100 percent (Call tab). Web
    // adapters apply it to the page's call media elements.
    virtual void setCallVolume(int /*percent*/) {}
    // App UI language ("en" | "ja"), for adapters that
    // launch an external browser: the browser's own UI
    // language is chosen at launch time (--lang), so a
    // change only takes effect the next time that browser
    // process starts. An already-running browser that is
    // reused over CDP keeps its language until restarted;
    // nothing here kills it to force the change.
    virtual void setUiLanguage(const std::string& /*code*/) {}
    // a48: page shows a typing/generating indicator. False
    // unless positively seen, so the panel reads standby
    // rather than thinking whenever nothing is prepared.
    virtual bool museThinking() const { return false; }
    // a24: short avatar diagnostics for the log (b7:
    // log-only, not drawn in the settings UI).
    // ("AVATAR: OK (IMG)", "AVATAR: NOT FOUND", ...). Never
    // contains the image URL (it may be signed).
    virtual std::string avatarDiag() const { return ""; }
    // a14: second diagnostics line for the settings UI (browser
    // recovery detail; mic-gate state is log-only). Empty when
    // nothing to add.
    virtual std::string detailLine() const { return ""; }
    // a11: manual recovery from the settings UI (RELAUNCH BROWSER).
    // Only the browser adapter implements it; returns true when a
    // relaunch was queued.
    virtual bool relaunchBrowser() { return false; }
    // b4: manual avatar re-scan / re-fetch from the
    // settings UI (Display+Input tab). Web adapters queue
    // an immediate rescan at the current stage (named
    // stays named, so a suspect-default fetch is not
    // fixed/cached); returns true when queued.
    virtual bool requestAvatarRefetch() { return false; }
    // a25: chat messages currently visible on the Muse web
    // page (oldest first, tail only), for the chat-log popup
    // above the wrist panel. Empty when the page exposes no
    // readable transcript; the shell then falls back to the
    // live caption. Never read during login wait.
    virtual std::vector<ChatMessage> chatMessages() const {
        return {};
    }
    // a25: short chat-log diagnostics ("CHAT: 3 MSG (DOM)" /
    // "CHAT: NONE (CAPTION ONLY)"). No message text.
    virtual std::string chatDiag() const { return ""; }
    // a25: raw live caption text (not ASCII-truncated like
    // subtitleOverride), used as the popup fallback when no
    // transcript is readable. Empty when none / not in call.
    virtual std::string captionText() const { return ""; }
    // a44: actual page call state, when the adapter can see
    // it. Returns false when unknown (not connected, login
    // wait, adapter without a page). transitionPending is
    // true while the adapter is still converging the page to
    // the state the user asked for; the shell keeps showing
    // the desired state then, and syncs its UI to the page
    // state otherwise (external start/end, gave-up retries),
    // so the panel never claims "ended" over a live call.
    virtual bool pageCallState(bool& inCall,
                               bool& transitionPending) const {
        (void)inCall;
        (void)transitionPending;
        return false;
    }
    // Chat switching (side chats). Disabled by default;
    // while disabled the adapters navigate to the plain
    // base URL exactly as before. setChatSwitching stores
    // enabled + selected chat ("" = main); when it changes
    // and the page is connected, the adapter navigates to
    // the effective URL (deferred while a call is up, since
    // navigating would drop it). Call it once right after
    // constructing the adapter so the first navigation
    // already targets the selected chat; repeat calls with
    // unchanged values are cheap no-ops.
    virtual void setChatSwitching(bool /*enabled*/,
                                  const std::string& /*selectedId*/) {}
    virtual void setChatSwitching(
        bool enabled, const std::string& selectedId,
        const std::map<std::string, std::string>& /*knownIds*/) {
        setChatSwitching(enabled, selectedId);
    }
    // Discovered chats, main first (id ""), then switchable
    // side chats. Just the main chat until discovery runs.
    virtual std::vector<ChatEntry> chatEntries() const {
        return {};
    }
    // Chat the page is currently on ("" = main / unknown).
    virtual std::string currentChatId() const { return {}; }
    // Current-chat name tracking (always on, even while
    // switching is disabled): whether a page reading has
    // identified the open chat, its entry name ("" for
    // main / unknown), and whether it is a provisional
    // just-created side chat not yet in the list.
    virtual bool haveCurrentChat() const { return false; }
    virtual std::string currentChatName() const { return {}; }
    virtual bool provisionalNewChat() const { return false; }
    // Switch to a chat ("" = main). Returns true when the
    // switch was queued/accepted; false when switching is
    // disabled or the id is invalid.
    virtual bool requestChatSwitch(const std::string& /*id*/) {
        return false;
    }
    // Switch to a discovered entry; entries without a
    // known id are switched by clicking their sidebar row.
    virtual bool requestChatSwitchEntry(const ChatEntry& entry) {
        return requestChatSwitch(entry.id);
    }
    virtual std::map<std::string, std::string>
    chatKnownIds() const {
        return {};
    }
    // Create a new side chat; the page moves to it and
    // stays (provisional current chat, call may start).
    // Returns true when queued; false when disabled, not
    // connected, or a call is up (creation is refused then
    // rather than risking the call). Adoption once it
    // joins the list is reported through
    // chatSwitchStatus().
    virtual bool requestCreateSideChat() { return false; }
    // Ask for an immediate chat-list rescan (list tab
    // opened, dock shown, feature just enabled).
    virtual void requestChatListRescan() {}
    // Short ASCII diag/status line ("CHAT-SWITCH: READY
    // ...", "CHAT-CREATE: UNVERIFIED", ...).
    virtual std::string chatSwitchStatus() const { return {}; }
    // A requested switch redirected to a different chat
    // (deleted/archived thread): returns true once, with
    // the failed chat id, so the shell can tell the user
    // and re-save the selection that actually landed.
    virtual bool consumeChatSwitchFallback(
        std::string& /*failedId*/) {
        return false;
    }
};

class LoggingAdapter : public IAdapter {
public:
    void onEvent(AdapterEvent ev) override;
    std::string name() const override { return "logging"; }
    const std::vector<AdapterEvent>& history() const { return history_; }
private:
    std::vector<AdapterEvent> history_;
};

// A parsed hotkey like "ctrl+shift+k" or "f9".
struct Hotkey {
    bool ctrl = false, alt = false, shift = false, win = false;
    std::string key;  // single char a-z0-9, or f1..f12, space, enter, esc
    bool valid() const { return !key.empty(); }
};
bool parseHotkey(const std::string& text, Hotkey& out);
std::string toString(const Hotkey& hk);

struct HotkeyConfig {
    // Held down while push-to-talk is held (key-down on TalkStarted,
    // key-up on TalkStopped). Leave empty to disable.
    Hotkey talk;
    // Tapped on ConversationStarted / ConversationStopped.
    Hotkey toggleConversation;
};

// Sends OS-level hotkeys. Real SendInput implementation on Windows;
// on Linux/SteamOS it currently logs what it *would* send.
class HotkeyAdapter : public IAdapter {
public:
    explicit HotkeyAdapter(HotkeyConfig cfg) : cfg_(std::move(cfg)) {}
    void onEvent(AdapterEvent ev) override;
    std::string name() const override { return "hotkey"; }
private:
    void tap(const Hotkey& hk, const char* what);
    void setHeld(const Hotkey& hk, bool down, const char* what);
    HotkeyConfig cfg_;
};

}  // namespace muse_voice
