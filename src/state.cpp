#include "muse_voice/state.hpp"

namespace muse_voice {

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
    if (talkHeld_) return "LISTENING... RELEASE TO SEND";
    if (active_) return "CONVERSATION OPEN - HOLD TALK";
    return "HOLD TALK OR PRESS START";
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
            if (talkHeld_ || muted_) return false;
            talkHeld_ = true;
            if (!active_) active_ = true;  // holding talk implicitly opens
            out = AdapterEvent::TalkStarted;
            return true;
        case UiEvent::TalkReleased:
            if (!talkHeld_) return false;
            talkHeld_ = false;
            out = AdapterEvent::TalkStopped;
            return true;
        case UiEvent::ToggleMute:
            muted_ = !muted_;
            if (muted_ && talkHeld_) talkHeld_ = false;
            out = muted_ ? AdapterEvent::MuteOn : AdapterEvent::MuteOff;
            return true;
        case UiEvent::AdapterSpeakingStarted:
            speaking_ = true;
            return false;
        case UiEvent::AdapterSpeakingStopped:
            speaking_ = false;
            return false;
        case UiEvent::Reset:
            *this = ConversationState{};
            return false;
    }
    return false;
}

}  // namespace muse_voice
