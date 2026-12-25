#pragma once
#include <utility>
#include <string>
#include <vector>
#include "muse_voice/avatar.hpp"
#include "muse_voice/chat_log.hpp"  // ChatMessage (a25)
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
