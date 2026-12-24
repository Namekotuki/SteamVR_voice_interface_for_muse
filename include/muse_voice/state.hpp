#pragma once
#include <string>

namespace muse_voice {

// High-level status shown on the wrist panel.
// InCall (a11): conversation session open but nobody is talking
// right now. Before a11 this read IDLE while the button said END,
// which looked like a state bug on the settings screen.
enum class Status { Idle, InCall, Listening, Speaking, Muted };

// a23: how the talk button opens the mic gate.
//   Hold   = push-to-talk: open while held, closed on release.
//   Toggle = each press flips the gate open/closed; releasing
//            the button does nothing.
enum class TalkMode { Hold, Toggle };

// "toggle" -> Toggle; "hold"/anything else -> Hold.
TalkMode parseTalkMode(const std::string& value);
const char* talkModeCode(TalkMode mode);  // "hold" | "toggle"

// Events coming from controller buttons / panel clicks / adapter feedback.
enum class UiEvent {
    ToggleConversation,  // start or end the voice conversation
    TalkPressed,         // push-to-talk button went down
    TalkReleased,        // push-to-talk button went up
    ToggleMute,
    AdapterSpeakingStarted,  // feedback from a real voice backend (future)
    AdapterSpeakingStopped,
    Reset
};

// Events emitted towards the integration adapter (Muse bridge).
enum class AdapterEvent {
    ConversationStarted,
    ConversationStopped,
    TalkStarted,   // user started talking to Muse
    TalkStopped,   // user stopped talking
    MuteOn,
    MuteOff
};

const char* toString(Status s);
const char* toString(AdapterEvent e);

// Pure, platform-independent conversation state machine.
// No OpenVR / OS dependency so it can be unit-tested headlessly and
// reused unchanged on Windows PC and on Steam Frame (SteamOS/ARM64).
class ConversationState {
public:
    // Apply a UI event. If the event should be forwarded to the adapter,
    // returns true and writes it to `out`.
    bool apply(UiEvent ev, AdapterEvent& out);

    // a23: switch hold/toggle. Switching toggle->hold while the
    // gate is open closes it (returns true, TalkStopped in `out`)
    // so the mic cannot stay open with nothing held. Switching
    // hold->toggle while held keeps the gate open; the next press
    // closes it. Same mode is a no-op (returns false).
    bool setTalkMode(TalkMode mode, AdapterEvent& out);
    TalkMode talkMode() const { return talkMode_; }

    Status status() const;
    bool conversationActive() const { return active_; }
    // a44: sync the displayed conversation state to the
    // page's actual state (external start/end in the browser
    // window, or enforcement that gave up). Emits no adapter
    // event: the page is already there. Returns true when
    // the state changed. Ending also closes the talk gate
    // and clears speaking, like ToggleConversation does.
    bool syncConversationActive(bool active);
    bool talkHeld() const { return talkHeld_; }
    bool muted() const { return muted_; }
    bool speaking() const { return speaking_; }
    // Short ASCII status line for the panel subtitle area.
    std::string subtitle() const;

private:
    bool active_ = false;    // voice conversation session is open
    TalkMode talkMode_ = TalkMode::Hold;
    // Talk gate open (held in Hold mode, latched on in Toggle
    // mode). The mic is open only while this is true AND the
    // explicit mute latch below is off.
    bool talkHeld_ = false;
    bool muted_ = false;  // explicit mute latch (wins over talk)
    bool speaking_ = false;  // Muse is speaking (adapter feedback)
};

}  // namespace muse_voice
