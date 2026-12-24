#pragma once
#include <string>

namespace muse_voice {

// High-level status shown on the wrist panel.
// InCall (a11): conversation session open but nobody is talking
// right now. Before a11 this read IDLE while the button said END,
// which looked like a state bug on the settings screen.
enum class Status { Idle, InCall, Listening, Speaking, Muted };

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

    Status status() const;
    bool conversationActive() const { return active_; }
    bool talkHeld() const { return talkHeld_; }
    bool muted() const { return muted_; }
    bool speaking() const { return speaking_; }
    // Short ASCII status line for the panel subtitle area.
    std::string subtitle() const;

private:
    bool active_ = false;    // voice conversation session is open
    bool talkHeld_ = false;  // push-to-talk currently held
    bool muted_ = false;
    bool speaking_ = false;  // Muse is speaking (adapter feedback)
};

}  // namespace muse_voice
