#pragma once
#include <cstdint>
#include <string>

namespace muse_voice {

// Legacy (pre-SteamVR-Input) controller polling, a5.
//
// Why: SteamVR Input action sets at overlay-global priority take the
// bound buttons away from the scene app (the game stops seeing the
// left bumper / dpad while this app is running). Legacy polling via
// IVRSystem::GetControllerState only *reads* button state and does
// not consume it, so the game keeps every button -- this is how
// overlay tools such as OVR Advanced Settings can react to buttons
// without stealing them.
//
// Caveat (Valve, openvr issue #1102): legacy state is only delivered
// to apps that never call IVRInput::SetActionManifestPath. So legacy
// mode must skip the action manifest entirely; switching modes needs
// an app restart (the dashboard says so).
//
// Button ids mirror vr::EVRButtonId so the shell can pass the raw
// ulButtonPressed mask straight in.
enum LegacyButton {
    kLegacySystem = 0,
    kLegacyAppMenu = 1,
    kLegacyGrip = 2,
    kLegacyDpadLeft = 3,
    kLegacyDpadUp = 4,
    kLegacyDpadRight = 5,
    kLegacyDpadDown = 6,
    kLegacyA = 7,
    kLegacyAxis0 = 32,  // touchpad / stick click on many controllers
    kLegacyAxis1 = 33,  // trigger click
    kLegacyAxis2 = 34,
    kLegacyAxis3 = 35,  // Index joystick click
    kLegacyAxis4 = 36,
};

struct LegacyControllerState {
    bool connected = false;
    bool ok = false;          // GetControllerState returned true
    uint32_t packetNum = 0;   // frozen at 0 = legacy lane delivers nothing
    uint64_t pressed = 0;   // ulButtonPressed
    uint64_t touched = 0;   // ulButtonTouched
    float axisX[5] = {};
    float axisY[5] = {};
    bool down(int button) const { return (pressed >> button) & 1ull; }
};

// What the conversation/panel logic needs, derived from raw states.
// `wrist` is the hand the panel follows (conversation buttons),
// `pointer` is the other hand (grab). Frame-controller legacy mapping
// is not documented, so several likely ids are accepted per action
// and the dashboard shows the raw pressed names for identification.
struct LegacyActions {
    bool talk = false;     // hold
    bool toggle = false;   // momentary
    bool mute = false;     // momentary
    bool reset = false;    // momentary
    bool grab = false;     // hold (pointer hand)
    float grabDistanceAxis = 0.0f;  // pointer stick Y, -1..1
};

LegacyActions mapLegacyActions(const LegacyControllerState& wrist,
                               const LegacyControllerState& pointer);

// Human-readable names of pressed buttons, e.g. "L:APP_MENU+DPAD_UP
// R:TRIGGER". Empty hands show "-". Used by dashboard diagnostics so
// the real Frame-controller mapping can be identified on device.
std::string describeLegacyPressed(const LegacyControllerState& left,
                                  const LegacyControllerState& right);
const char* legacyButtonName(int button);  // nullptr if unnamed

}  // namespace muse_voice
