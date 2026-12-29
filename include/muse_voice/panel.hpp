#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "muse_voice/avatar.hpp"
#include "muse_voice/i18n.hpp"
#include "muse_voice/state.hpp"

namespace muse_voice {

// Call-state button row: before a call (and while
// connecting) one large StartCall button fills the row --
// the mute control cannot do anything until a call exists,
// so it only appears in call, next to the red hang-up
// (ToggleConversation) button. Pressing StartCall while
// connecting re-runs call start instead of toggling off,
// so a failed start never locks the user out. Talk is the
// in-call mute control (hold / toggle gate; b1: talking is
// the only way the mic opens).
enum class PanelButton {
    None,
    Talk,
    StartCall,
    ToggleConversation,
    GrabBar,        // drag handle: hold to move the panel
    ResetPlacement,  // reset wrist offset to the default
    // Chat-switch dock (side strip next to the main panel;
    // see PanelView::dockVisible). Prev/Next cycle the
    // candidate chat, Confirm switches to it, Create makes
    // a new side chat and switches to it.
    DockPrev,
    DockNext,
    DockConfirm,
    DockCreate
};

// Software-rendered wrist panel. Pure CPU RGBA rendering so the exact
// same code path feeds OpenVR's SetOverlayRaw on Windows/Linux/ARM64
// and can render a preview PNG headlessly.
//
// Hover is tracked per-button, NOT per-pixel: the highlight only
// depends on which button the laser is over, so feeding raw mouse
// coordinates into the view made every 1px hand tremor look like a
// visual change and re-uploaded the whole overlay texture at loop
// rate (~90 Hz), which made the panel flicker violently on device
// (v0.2 bug, fixed in v0.2.1).
struct PanelView {
    Status status = Status::Idle;
    // Call phase drives the pill and the button-row layout
    // (see deriveCallPhase). conversationActive is the
    // desired state behind it, kept for callers that only
    // need up/not-up.
    CallPhase phase = CallPhase::Standby;
    bool conversationActive = false;
    bool talkHeld = false;
    std::string subtitle;
    // Current chat name (localized by the shell: main /
    // loading / provisional new side chat / entry name),
    // shown above the centre state line. Always set.
    std::string currentChatName;
    PanelButton hover = PanelButton::None;  // button under the laser
    bool grabbing = false;  // panel is being dragged by its grip bar
    bool offsetCustomized = false;  // wrist offset differs from default
    std::string version;  // release label (VERSION file), shown in a corner
    // a17: ASCII display name of the connected Muse,
    // resolved by the shell; empty = plain "MUSE".
    std::string museName;
    // a24: connected Muse's avatar for the top-left icon;
    // null = generic Muse mark (not connected / fetch failed).
    AvatarImagePtr avatar;
    Language language = Language::English;  // a21: UI language
    TalkMode talkMode = TalkMode::Hold;  // a23: talk button label
    // a48: HMD-following panel is display-only: no grab bar
    // / reset, left box shows standby/in-call, talk box
    // shows muted/mic-input. Wrist panel talk box shows
    // unmute/mic-input. Both show hold/toggle badge.
    bool followHmd = false;
    // Chat-switch dock: a 300px strip beside the main
    // panel (right by default, or left) for picking the
    // chat to talk to. Hidden unless dockVisible. The
    // shell owns the chat list and feeds only the
    // candidate being previewed here.
    bool dockVisible = false;
    bool dockRight = true;  // false = dock on the left
    std::string dockCandidateName;  // may be empty (main)
    bool dockCandidateIsCurrent = false;
    std::string dockPositionText;  // e.g. "2 / 6", may be empty
    bool dockCandidateMain = false;  // empty name = main chat
    // HMD-following: the dock is display-only (the shell
    // sets this together with followHmd). Only the header
    // and a flat name box are drawn -- no arrows, confirm
    // or create button, nothing pressable-looking. The
    // candidate can still be cycled by controller, so a
    // pending candidate shows amber with the candidate
    // label; the current chat shows teal. Hit-testing
    // derives display-only from followHmd (already
    // returns None for the whole panel), so no separate
    // hitTest parameter is needed.
    bool dockDisplayOnly = false;
};

class Panel {
public:
    // Canvas: 640px main panel + 300px chat-switch dock.
    // With the dock hidden the main panel renders at x=0
    // exactly as the old 640px canvas and the dock area
    // stays transparent; the shell must size/place the
    // overlay for the full 940px (or crop) accordingly.
    static constexpr int kMainWidth = 640;
    static constexpr int kDockWidth = 300;
    static constexpr int kWidth = kMainWidth + kDockWidth;  // 940
    static constexpr int kHeight = 400;

    Panel()
        : pixels_(kWidth * kHeight * 4, 0),
          scratch_(kWidth * kHeight * 4, 0) {}
    // Renders the view. Returns true only if the resulting pixels
    // differ from the previous render, i.e. the caller actually
    // needs to re-upload the overlay texture (SetOverlayRaw).
    // Re-uploading an identical texture every frame is what made
    // the panel flicker when the laser pointer touched it.
    bool render(const PanelView& view);
    const uint8_t* data() const { return pixels_.data(); }
    // Hit-test in panel pixel coordinates (origin top-left).
    // The button row depends on the call phase: StartCall
    // fills it while standby/connecting; in call it splits
    // into hang-up (ToggleConversation) + Talk. HMD-following
    // has no operable buttons.
    // Dock buttons are hit only when dockVisible (and
    // never while HMD-following: followHmd implies the
    // display-only dock, so the whole panel returns
    // None). DockConfirm is not hit
    // while the candidate is the current chat
    // (dockCandidateIsCurrent), matching its flat
    // "current chat" rendering.
    static PanelButton hitTest(int x, int y, CallPhase phase,
                               bool followHmd = false,
                               bool dockVisible = false,
                               bool dockRight = true,
                               bool dockCandidateIsCurrent = false);
    // Button rectangles (x, y, w, h) — shared by render + hitTest + tests.
    struct Rect { int x, y, w, h; bool contains(int px, int py) const; };
    // Main-panel rects are in main-panel coordinates
    // (origin at the main panel's top-left): add
    // mainOffsetX() for canvas coordinates when the dock
    // is on the left.
    static Rect startRect();  // large start/connecting button
    static Rect endRect();    // in-call hang-up button
    static Rect talkRect();   // in-call mute-control button
    static Rect grabRect();   // bottom grip bar (drag handle)
    static Rect resetRect();  // "RESET" button inside the grip bar
    // Main-panel buttons only; dock buttons and None get
    // a zero rect (use the dock*Rect helpers for those).
    static Rect rectFor(PanelButton b);
    // Chat-switch dock geometry in canvas coordinates.
    static int mainOffsetX(bool dockVisible, bool dockRight) {
        return dockVisible && !dockRight ? kDockWidth : 0;
    }
    // Overlay-quad centre shift (metres, panel-local +x)
    // that keeps the MAIN panel exactly where the placement
    // offset puts it: the 940px canvas centre sits half a
    // dock to the right of the main panel when the dock is
    // hidden or on the right, and half a dock to its left
    // when the dock is on the left.
    static float quadShiftMeters(float panelWidthMeters,
                                 bool dockVisible,
                                 bool dockRight) {
        float halfDock = panelWidthMeters *
                         (float)kDockWidth /
                         (2.0f * (float)kMainWidth);
        return dockVisible && !dockRight ? -halfDock : halfDock;
    }
    static Rect dockRect(bool dockRight);
    static Rect dockPrevRect(bool dockRight);
    static Rect dockNextRect(bool dockRight);
    static Rect dockConfirmRect(bool dockRight);
    static Rect dockCreateRect(bool dockRight);

private:
    std::vector<uint8_t> pixels_;   // last rendered frame
    std::vector<uint8_t> scratch_;  // frame being rendered
    bool hasFrame_ = false;
};

// Whether hover highlights may be drawn for a surface presented
// through the given texture path. A persistent GPU texture (D3D11
// shared handle on Windows, OpenGL via EGL on Linux/SteamOS) is
// updated in place, so a hover change is seamless. The
// SetOverlayRaw fallback makes SteamVR allocate a brand-new
// texture on every call, so the whole surface blinks out for a
// frame whenever the pixels change -- on the Steam Frame
// standalone (which had no GPU path until the EGL one landed)
// the dashboard settings screen flickered every time the laser
// touched a button (b8 device report). On the fallback the shell
// therefore strips hover from the view before rendering: the
// pixel-diff frame gate then sees no change for hover-only
// updates and nothing is re-uploaded. Genuine content changes
// still present (one blink, unavoidable on that path).
inline bool hoverHighlightEnabled(bool persistentGpuTexture) {
    return persistentGpuTexture;
}

// While a dock side/visibility transition is pending, the
// regular panel present must not run: the toggle event is
// handled after the transform block in the loop, so a
// same-iteration present would show the new-side texture
// at the old quad shift for one frame (device report:
// brief offset on dock switch). The atomic transition
// block presents + transforms together next iteration.
inline bool panelPresentDeferred(bool dockTransitionPending) {
    return dockTransitionPending;
}

// Present bookkeeping for one overlay surface (panel / dashboard).
//
// Two failure modes this guards against (b8 Steam Frame report:
// the dashboard settings screen stayed frozen while clicks still
// changed the settings underneath):
//
//  - A present that SteamVR rejects or drops must be retried.
//    render() has already swapped the new pixels in as the frame
//    gate's baseline by then, so without a retry every later
//    render of the same view reports "unchanged" and the stale
//    texture stays on screen forever. presented(false) therefore
//    latches a forced re-present of the current pixels.
//  - A hidden surface must not render/present at all. The
//    dashboard used to re-rasterise its 1024x884 canvas and
//    re-upload it (a fresh SetOverlayRaw allocation on the
//    fallback path) for every status/countdown/diag change even
//    while the dashboard was closed -- pure load on the
//    standalone, and uploads into a hidden dashboard overlay are
//    exactly the kind a compositor may drop. Dirty state is kept
//    while hidden and presented when the surface shows again;
//    requestForce() covers the show transition itself, where the
//    pixels may be unchanged since the last (possibly dropped)
//    upload but the compositor still needs a fresh copy.
struct SurfacePresentGate {
    bool forcePresent = false;
    bool due(bool dirty, bool visible) const {
        return visible && (dirty || forcePresent);
    }
    void requestForce() { forcePresent = true; }
    // Record the outcome of a present attempt: success clears the
    // forced retry, failure keeps it latched for the next attempt.
    void presented(bool success) { forcePresent = !success; }
};

// Tracks which panel button the laser pointer is over, from raw
// mouse-move coordinates. update()/clear() return true only when
// the hovered button actually changes, so the caller can skip
// re-rendering for the constant stream of MouseMove events a
// jittering hand produces. A small hysteresis margin keeps the
// highlight from toggling when the laser sits on a button edge.
class HoverTracker {
public:
    static constexpr int kHysteresisPx = 6;
    PanelButton button() const { return button_; }
    // Feed a MouseMove position; true => hovered button changed.
    bool update(int x, int y, CallPhase phase,
                bool followHmd = false,
                bool dockVisible = false,
                bool dockRight = true,
                bool dockCandidateIsCurrent = false);
    // Feed a MouseLeave; true => hovered button changed.
    bool clear();

private:
    PanelButton button_ = PanelButton::None;
    int x_ = -1, y_ = -1;
};

// Writes an RGBA buffer as a PNG file (stored-block zlib, no deps).
bool writePng(const std::string& path, const uint8_t* rgba, int w, int h);

}  // namespace muse_voice
