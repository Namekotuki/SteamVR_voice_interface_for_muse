#include "muse_voice/state.hpp"

namespace muse_voice {

TalkMode parseTalkMode(const std::string& value) {
    return value == "toggle" ? TalkMode::Toggle : TalkMode::Hold;
}

const char* talkModeCode(TalkMode mode) {
    return mode == TalkMode::Toggle ? "toggle" : "hold";
}

const char* toString(Status s) {
    switch (s) {
        case Status::Idle: return "IDLE";
        case Status::InCall: return "IN CALL";
        case Status::Listening: return "LISTENING";
        case Status::Speaking: return "SPEAKING";
        case Status::Muted: return "MUTED";
    }
    return "?";
}

const char* toString(AdapterEvent e) {
    switch (e) {
        case AdapterEvent::ConversationStarted: return "ConversationStarted";
        case AdapterEvent::ConversationStopped: return "ConversationStopped";
        case AdapterEvent::TalkStarted: return "TalkStarted";
        case AdapterEvent::TalkStopped: return "TalkStopped";
        case AdapterEvent::MuteOn: return "MuteOn";
        case AdapterEvent::MuteOff: return "MuteOff";
    }
    return "?";
}

Status ConversationState::status() const {
    if (muted_) return Status::Muted;
    if (speaking_) return Status::Speaking;
    if (talkHeld_) return Status::Listening;
    if (active_) return Status::InCall;
    return Status::Idle;
}

std::string ConversationState::subtitle() const {
    if (muted_) return "MIC MUTED - TAP MIC TO UNMUTE";
    if (speaking_) return "MUSE IS SPEAKING...";
    if (talkHeld_)
        return talkMode_ == TalkMode::Toggle
                   ? "LISTENING... TAP TALK TO STOP"
                   : "LISTENING... RELEASE TO SEND";
    if (talkMode_ == TalkMode::Toggle)
        return active_ ? "CONVERSATION OPEN - TAP TALK"
                       : "TAP TALK OR PRESS START";
    if (active_) return "CONVERSATION OPEN - HOLD TALK";
    return "HOLD TALK OR PRESS START";
}

bool ConversationState::syncConversationActive(bool active) {
    if (active_ == active) return false;
    active_ = active;
    if (!active_) {
        talkHeld_ = false;
        speaking_ = false;
    }
    return true;
}

bool ConversationState::setTalkMode(TalkMode mode, AdapterEvent& out) {
    if (mode == talkMode_) return false;
    talkMode_ = mode;
    if (mode == TalkMode::Hold && talkHeld_) {
        // Nothing is being held in the new mode, so an open gate
        // would stick. Close it; the user presses again to talk.
        talkHeld_ = false;
        out = AdapterEvent::TalkStopped;
        return true;
    }
    return false;
}

bool ConversationState::apply(UiEvent ev, AdapterEvent& out) {
    switch (ev) {
        case UiEvent::ToggleConversation:
            active_ = !active_;
            if (!active_ && talkHeld_) talkHeld_ = false;
            out = active_ ? AdapterEvent::ConversationStarted
                          : AdapterEvent::ConversationStopped;
            return true;
        case UiEvent::TalkPressed:
            // Explicit mute wins in both modes: talk never opens
            // the mic while the mute latch is on. Unmute first.
            if (muted_) return false;
            if (talkMode_ == TalkMode::Toggle && talkHeld_) {
                talkHeld_ = false;
                out = AdapterEvent::TalkStopped;
                return true;
            }
            if (talkHeld_) return false;  // hold: repeat press
            talkHeld_ = true;
            if (!active_) active_ = true;  // talk implicitly opens
            out = AdapterEvent::TalkStarted;
            return true;
        case UiEvent::TalkReleased:
            // Toggle mode: releasing does nothing; the next press
            // closes the gate.
            if (talkMode_ == TalkMode::Toggle) return false;
            if (!talkHeld_) return false;
            talkHeld_ = false;
            out = AdapterEvent::TalkStopped;
            return true;
        case UiEvent::ToggleMute:
            muted_ = !muted_;
            if (muted_) {
                // Muting cancels talk in both modes, so unmuting
                // later cannot resume an open mic by surprise.
                talkHeld_ = false;
                out = AdapterEvent::MuteOn;
            } else {
                // a23: clearing the explicit mute latch does not
                // open the mic by itself; the talk gate is closed
                // (muting cancelled it), so re-assert the closed
                // gate instead of MuteOff. The mic opens again
                // only via talk (hold or toggle press). Before
                // a23 this sent MuteOff, which opened the mic
                // even with no talk held and desynced toggle
                // talk from the actual mic state.
                out = AdapterEvent::TalkStopped;
            }
            return true;
        case UiEvent::AdapterSpeakingStarted:
            speaking_ = true;
            return false;
        case UiEvent::AdapterSpeakingStopped:
            speaking_ = false;
            return false;
        case UiEvent::Reset: {
            TalkMode mode = talkMode_;
            *this = ConversationState{};
            talkMode_ = mode;  // a setting, not session state
            return false;
        }
    }
    return false;
}

}  // namespace muse_voice
