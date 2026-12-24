#pragma once
#include <memory>
#include <string>
#include <vector>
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
    // a14: second diagnostics line for the settings UI (browser
    // recovery / mic-gate detail). Empty when nothing to add.
    virtual std::string detailLine() const { return ""; }
    // a11: manual recovery from the settings UI (RELAUNCH BROWSER).
    // Only the browser adapter implements it; returns true when a
    // relaunch was queued.
    virtual bool relaunchBrowser() { return false; }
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
    // Tapped on MuteOn / MuteOff.
    Hotkey toggleMute;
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
