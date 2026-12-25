#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "muse_voice/avatar.hpp"
#include "muse_voice/i18n.hpp"
#include "muse_voice/state.hpp"

namespace muse_voice {

// a43: no mute button on the wrist panel -- outside talking
// the mic is always muted (PTT gate), so it was redundant.
// b1: the controller mute operation is gone too; talking
// (hold / toggle) is the only way the mic opens.
enum class PanelButton {
    None,
    Talk,
    ToggleConversation,
    GrabBar,        // drag handle: hold to move the panel
    ResetPlacement  // reset wrist offset to the default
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
    bool conversationActive = false;
    bool talkHeld = false;
    std::string subtitle;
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
};

class Panel {
public:
    static constexpr int kWidth = 640;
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
    static PanelButton hitTest(int x, int y,
                               bool followHmd = false);
    // Button rectangles (x, y, w, h) — shared by render + hitTest + tests.
    struct Rect { int x, y, w, h; bool contains(int px, int py) const; };
    static Rect talkRect();
    static Rect conversationRect();
    static Rect grabRect();   // bottom grip bar (drag handle)
    static Rect resetRect();  // "RESET" button inside the grip bar
    static Rect rectFor(PanelButton b);  // zero rect for None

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
    int x() const { return x_; }
    int y() const { return y_; }
    // Feed a MouseMove position; true => hovered button changed.
    bool update(int x, int y, bool followHmd = false);
    // Feed a MouseLeave; true => hovered button changed.
    bool clear();

private:
    PanelButton button_ = PanelButton::None;
    int x_ = -1, y_ = -1;
};

// Writes an RGBA buffer as a PNG file (stored-block zlib, no deps).
bool writePng(const std::string& path, const uint8_t* rgba, int w, int h);

}  // namespace muse_voice
