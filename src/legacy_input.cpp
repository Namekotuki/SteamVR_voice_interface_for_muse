#include "muse_voice/legacy_input.hpp"
#include <cmath>

namespace muse_voice {

const char* legacyButtonName(int button) {
    switch (button) {
        case kLegacySystem: return "SYSTEM";
        case kLegacyAppMenu: return "APP_MENU";
        case kLegacyGrip: return "GRIP";
        case kLegacyDpadLeft: return "DPAD_LEFT";
        case kLegacyDpadUp: return "DPAD_UP";
        case kLegacyDpadRight: return "DPAD_RIGHT";
        case kLegacyDpadDown: return "DPAD_DOWN";
        case kLegacyA: return "A";
        case 31: return "PROXIMITY";
        case kLegacyAxis0: return "AXIS0";
        case kLegacyAxis1: return "TRIGGER";
        case kLegacyAxis2: return "AXIS2";
        case kLegacyAxis3: return "AXIS3";
        case kLegacyAxis4: return "AXIS4";
        default: return nullptr;
    }
}

LegacyActions mapLegacyActions(const LegacyControllerState& wrist,
                               const LegacyControllerState& pointer) {
    LegacyActions a;
    if (wrist.connected) {
        // Talk (hold): the Frame bumper has no documented legacy id.
        // SteamVR's legacy translation most often surfaces shoulder /
        // menu-class buttons as ApplicationMenu, and face buttons as
        // A; accept both. Grip is deliberately NOT talk: it is held
        // constantly in many games.
        a.talk = wrist.down(kLegacyAppMenu) || wrist.down(kLegacyA);
        // Start/end and mute: real dpad ids exist in the legacy enum,
        // so dpad up/down are the primary guess.
        a.toggle = wrist.down(kLegacyDpadUp);
        a.mute = wrist.down(kLegacyDpadDown);
        a.reset = wrist.down(kLegacyDpadLeft);
    }
    if (pointer.connected) {
        // Grab the grip bar with trigger or grip (either is fine; the
        // grab only starts while the laser is on the grip bar).
        a.grab = pointer.down(kLegacyAxis1) || pointer.down(kLegacyGrip);
        // Stick Y for grab distance: joystick is axis 2 on Touch-like
        // layouts, axis 0 on Vive-like; take whichever is deflected.
        float y = pointer.axisY[2];
        if (std::fabs(pointer.axisY[0]) > std::fabs(y))
            y = pointer.axisY[0];
        a.grabDistanceAxis = y;
    }
    return a;
}

static std::string describeHand(const LegacyControllerState& s) {
    if (!s.connected) return "OFF";
    std::string out;
    for (int b = 0; b < 64; ++b) {
        if (!s.down(b)) continue;
        if (!out.empty()) out += "+";
        const char* name = legacyButtonName(b);
        out += name ? name : ("BTN" + std::to_string(b));
    }
    return out.empty() ? "-" : out;
}

std::string describeLegacyPressed(const LegacyControllerState& left,
                                  const LegacyControllerState& right) {
    return "L:" + describeHand(left) + " R:" + describeHand(right);
}

}  // namespace muse_voice
