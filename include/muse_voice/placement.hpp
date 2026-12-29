#pragma once
#include <vector>

namespace muse_voice {

// Platform-independent 3D placement math for grabbing the panel and
// adjusting where it sits relative to the wrist controller.
// No OpenVR types here: the shell converts HmdMatrix34_t to and from
// Mat34, so this logic is unit-testable headlessly and reusable on
// Windows PC and Steam Frame standalone alike.

struct Vec3 {
    float x = 0, y = 0, z = 0;
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    float length() const;
    Vec3 normalized() const;
};

struct Quat {
    float x = 0, y = 0, z = 0, w = 1;  // identity
    Quat normalized() const;
    Quat conjugate() const { return {-x, -y, -z, w}; }
    // Hamilton product: applies `o` first, then this rotation.
    Quat operator*(const Quat& o) const;
    Vec3 rotate(const Vec3& v) const;
};

// Rigid transform: world = rotation * local + position.
struct Transform {
    Vec3 position;
    Quat rotation;
    static Transform identity() { return {}; }
    Transform inverse() const;
    // Composition: applies `o` first, then this transform.
    Transform operator*(const Transform& o) const;
    Vec3 apply(const Vec3& p) const { return rotation.rotate(p) + position; }
    bool approxEquals(const Transform& o, float eps = 1e-4f) const;
};

// Row-major 3x4 matrix, same layout as OpenVR's HmdMatrix34_t.
struct Mat34 {
    float m[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};
};
Transform transformFromMat34(const Mat34& m);
Mat34 mat34FromTransform(const Transform& t);

// Does the pointer controller's forward ray (-Z, OpenVR style)
// intersect the panel rectangle (width x height meters, centered on
// the panel transform)? `marginScale` > 1 grows the rectangle for
// enter/exit hysteresis. Used to request SteamVR laser-mouse mode
// ONLY while actually aiming at the panel (a6): leaving
// MakeOverlaysInteractiveIfVisible on permanently puts SteamVR in
// laser-mouse mode and gates all other controller input on the
// laser intersecting the panel.
bool rayIntersectsPanel(const Transform& pointer, const Transform& panel,
                        float widthMeters, float heightMeters,
                        float marginScale);

// a41: own-laser ray angle relative to the controller pose.
// SteamVR's dashboard laser does not leave along the raw
// controller -Z axis: it is pitched well down from it (the
// tracked forward points up the handle), which is why the a40
// beam felt off. Chromium's WebXR pointer synthesis uses the
// same -40 degree ergonomic angle for OpenVR controllers, so
// that is the default here. Pitch is positive = ray up, yaw
// positive = ray right; both are adjustable in the settings
// UI and stored in the config file.
constexpr float kLaserPitchDefaultDegrees = -40.0f;
constexpr float kLaserYawDefaultDegrees = 0.0f;
constexpr float kLaserPitchMinDegrees = -70.0f;
constexpr float kLaserPitchMaxDegrees = 30.0f;
constexpr float kLaserYawMinDegrees = -30.0f;
constexpr float kLaserYawMaxDegrees = 30.0f;
constexpr float kLaserAngleStepDegrees = 2.0f;
float clampLaserPitch(float degrees);
float clampLaserYaw(float degrees);
// Local rotation applied on top of the controller pose.
Quat laserLocalRotation(float pitchDegrees, float yawDegrees);
// Pointer pose with the laser angle applied (same origin).
Transform laserPointerPose(const Transform& pointer,
                           float pitchDegrees, float yawDegrees);

// a40: full ray hit for the app's own laser pointer. `u`/`v` are
// panel-local coordinates in [0,1] (u left->right, v top->bottom,
// matching texture pixels); `distance` is metres along the ray;
// `local` is the hit point in panel space (z ~ 0). Returns false
// when the ray misses the (margin-scaled) rectangle.
struct RayPanelHit {
    float u = 0, v = 0;
    float distance = 0;
    Vec3 local;
};
bool rayHitPanel(const Transform& pointer, const Transform& panel,
                 float widthMeters, float heightMeters,
                 float marginScale, RayPanelHit& hit);

// Chat-strip laser selection across both hands. Candidates
// are evaluated in order (the panel's pointer hand first,
// then the other hand); the first actual hit wins. A hit
// is also "near": the beam/cursor are gated on near, and
// before this helper a hit on the separated strip did not
// set near (the near check was skipped on the hit path),
// so no beam was drawn even though the ray was on the
// strip -- e.g. a left-hand log aimed at from the right
// hand showed no laser at all.
struct LaserCandidate {
    int device = -1;  // tracked-device index, -1 = absent
    Transform pose;
};
struct ChatLaserSelection {
    bool aiming = false;  // ray hits the strip content
    bool nearStrip = false;    // aiming, or within the near margin
    int device = -1;      // hand to draw the beam from
    RayPanelHit hit;
};
ChatLaserSelection selectChatLaser(
    const std::vector<LaserCandidate>& candidates,
    const Transform& chat, float widthMeters,
    float heightMeters, float pitchDegrees,
    float yawDegrees);

// a40: click edge gate for the own laser. A press only counts when
// it starts while aiming; if the trigger was already held when
// the ray moved onto the panel (e.g. held for the game), the press
// is ignored until released, so aiming never fires a stray click.
// Release edges are always reported so a started press (talk hold,
// grab) can end even after the ray leaves the panel.
class PointerClickGate {
public:
    struct Edges { bool pressed = false; bool released = false; };
    Edges update(bool aiming, bool down) {
        Edges e;
        if (down && !prevDown_ && aiming && armed_) e.pressed = true;
        if (!down && prevDown_) e.released = true;
        if (!down) armed_ = true;
        else if (!aiming) armed_ = false;
        prevDown_ = down;
        return e;
    }
    void reset() { prevDown_ = false; armed_ = true; }
private:
    bool prevDown_ = false;
    bool armed_ = true;
};

// Click and grab are separate inputs: the grab action (right grip by
// default) must never press panel buttons, and the click action
// (triggers) keeps its usual behaviour. Each gets its own edge gate
// so a press/release of one can never start or end the other's
// action (e.g. releasing the grip must not end a trigger-started
// grab or a held talk button).
class PointerActionGate {
public:
    struct Edges {
        bool clickPressed = false;
        bool clickReleased = false;
        bool grabPressed = false;
        bool grabReleased = false;
    };
    Edges update(bool aiming, bool clickDown, bool grabDown) {
        auto c = click_.update(aiming, clickDown);
        auto g = grab_.update(aiming, grabDown);
        return {c.pressed, c.released, g.pressed, g.released};
    }
    void reset() { click_.reset(); grab_.reset(); }
private:
    PointerClickGate click_;
    PointerClickGate grab_;
};

// The panel follows its follow target (a hand controller,
// or the HMD since a47). What the user can
// change by grabbing it is the panel's offset *relative to that
// controller* (position + orientation in controller space).
//
// While grabbing, the panel keeps the exact relative transform it had
// to the pointer controller when the grab started, so it follows the
// pointer hand rigidly (move the hand forward/back to change
// distance, twist to re-orient). A stick axis can additionally
// push/pull the panel along the pointer's forward direction via
// adjustDistance().
//
// On release, the panel's current absolute transform is converted
// into the wrist controller's coordinate frame and becomes the new
// wrist offset; from then on the panel keeps following the wrist
// with that offset. It is NOT pinned in the room.
class PanelPlacement {
public:
    static constexpr float kMinGrabDistance = 0.15f;  // meters from pointer
    static constexpr float kMaxGrabDistance = 2.5f;

    PanelPlacement() = default;
    explicit PanelPlacement(const Transform& defaultOffset)
        : defaultOffset_(defaultOffset), offset_(defaultOffset) {}

    bool grabbing() const { return grabbing_; }
    // Current panel offset relative to the wrist controller.
    const Transform& offset() const { return offset_; }
    bool isCustomized() const { return !offset_.approxEquals(defaultOffset_); }
    // Panel transform while grabbing (valid only when grabbing()).
    const Transform& grabTransform() const { return grabCurrent_; }

    // Set the wrist offset directly (e.g. restored from config).
    void setOffset(const Transform& offset) { offset_ = offset; }
    // a47: the default depends on the follow target (hand vs
    // HMD); switching target swaps both default and offset.
    void setDefaultOffset(const Transform& offset) {
        defaultOffset_ = offset;
    }
    // Back to the default offset (panel "RESET" button / reset action).
    void resetToDefault() {
        grabbing_ = false;
        offset_ = defaultOffset_;
    }

    // Start grabbing. `pointer` is the pointer controller's absolute
    // transform, `panel` the panel's current absolute transform.
    void beginGrab(const Transform& pointer, const Transform& panel);
    // Feed the pointer's current absolute transform each frame.
    // Returns the panel's new absolute transform.
    Transform updateGrab(const Transform& pointer);
    // Push/pull the panel along the pointer forward axis (-Z of the
    // pointer) by `deltaMeters` (positive = farther). Distance from
    // the pointer is clamped to [kMinGrabDistance, kMaxGrabDistance].
    // No-op when not grabbing. Returns the panel transform.
    Transform adjustDistance(float deltaMeters);
    // End the grab: convert the dropped panel transform into the
    // wrist controller's frame (`wrist` = its current absolute pose)
    // and adopt it as the new wrist offset. Returns the new offset.
    Transform endGrab(const Transform& wrist);
    // Cancel a grab (e.g. pointer lost): offset stays as it was.
    void cancelGrab();

private:
    Transform defaultOffset_ = Transform::identity();
    Transform offset_ = Transform::identity();
    bool grabbing_ = false;
    Transform grabOffset_ = Transform::identity();   // panel in pointer space
    Transform grabCurrent_ = Transform::identity();  // panel absolute, live
    Transform lastPointer_ = Transform::identity();
};

// b4: hide the wrist panel while it is not being looked
// at (hand following only; the shell never applies this
// while HMD-following). Two conditions, both required:
// the HMD sits on the panel's front side (angle between
// the panel normal, local +Z, and panel->HMD) and the HMD
// gaze (-Z) points toward the panel (angle between gaze
// and HMD->panel). Sensitivity 0..100 widens both angles:
// higher = the panel shows more readily. Default 50 gives
// front <= 60 deg and gaze <= 45 deg, a middle setting
// meant to be tuned on device.
constexpr int kPanelLookSensitivityDefault = 50;
constexpr int kPanelLookSensitivityStep = 10;
int clampPanelLookSensitivity(int sensitivity);
void panelLookThresholds(int sensitivity, float& frontDeg,
                         float& gazeDeg);
// Angles for one panel/HMD pose pair; false when the two
// positions coincide (no direction to judge).
bool panelLookAngles(const Transform& panel, const Transform& hmd,
                     float& frontDeg, float& gazeDeg);
bool panelLookedAt(const Transform& panel, const Transform& hmd,
                   int sensitivity, bool currentlyShown);
// Flicker guard: thresholds widen by a hysteresis band
// while shown, and a brief look-away (head tremor, a
// glance past the edge) keeps the panel up for a short
// hold instead of blinking it. Showing is immediate.
class PanelLookGate {
public:
    static constexpr double kHoldSeconds = 0.15;
    static constexpr float kHysteresisDegrees = 8.0f;
    bool shown() const { return shown_; }
    void reset(bool shown = false) {
        shown_ = shown;
        lastLookedAt_ = -1e9;
    }
    // forceShown covers grabbing / laser aiming / the
    // dashboard being open: never hide mid-operation.
    bool update(const Transform& panel, const Transform& hmd,
                int sensitivity, double now, bool forceShown);

private:
    bool shown_ = false;
    double lastLookedAt_ = -1e9;
};

// b5: smooth panel show/hide for hide-when-not-looking.
// The gate above decides shown/hidden; this eases the
// overlay alpha toward that decision over kFadeSeconds
// (smoothstep), so the panel fades in/out instead of
// popping. The shell keeps the overlay shown while
// alpha > 0 and hides it once the fade-out completes.
class PanelFade {
public:
    static constexpr double kFadeSeconds = 0.28;
    float alpha() const { return alpha_; }
    bool visible() const { return alpha_ > 0.001f; }
    bool fading() const {
        return (target_ && alpha_ < 1.0f) ||
               (!target_ && alpha_ > 0.0f);
    }
    void snap(bool shown) {
        target_ = shown;
        progress_ = shown ? 1.0f : 0.0f;
        alpha_ = progress_;
    }
    // Advance toward `shown`; returns the eased alpha.
    float update(bool shown, double dtSeconds);

private:
    bool target_ = true;
    float progress_ = 1.0f;
    float alpha_ = 1.0f;
};

// b5: delayed (lagged) follow for the separated chat log:
// the strip eases toward its follow target's transform
// instead of being rigidly attached, so head/hand motion
// feels softer. The easing is a critically damped spring
// (second order, exact integration for a constant target
// over dt): unlike a first-order exponential it keeps the
// strip's velocity continuous when the head starts, stops
// or reverses, and it rolls off predicted-pose jitter
// twice as fast, both of which otherwise show as uneven
// per-frame steps (a doubled/blurred strip) while moving.
// Speed 0..100 maps to a time constant of about
// 0.45 s (slow, floaty) .. 0.05 s (nearly rigid);
// the default 50 is about 0.15 s. The spring rate is
// omega = 2/tau, so the steady-state lag behind a target
// moving at constant speed is still tau seconds, exactly
// as the old exponential filter: the speed setting keeps
// its meaning. A jump farther than kSnapDistance
// (follow-target switch, tracking loss) snaps instead of
// gliding across the room.
constexpr int kChatLagSpeedDefault = 50;
constexpr int kChatLagSpeedStep = 10;
int clampChatLagSpeed(int speed);
double chatLagTimeConstantSeconds(int speed);
// Display-frame pacing for delayed follow. Unlike the rigid
// tracked-device-relative placement (which the compositor
// re-evaluates with a predicted pose every display frame),
// delayed follow submits an absolute transform from the app
// loop, so the loop must run once per display frame and the
// sampled pose must be predicted to when that frame is shown;
// otherwise the strip steps at the (slower, jittery) loop rate
// and looks blurred/juddery while the head moves, most
// noticeably on the standalone where loop work is a larger
// fraction of the frame. Unknown/implausible refresh rates
// fall back to 90 Hz; the period is capped at 120 Hz so a
// 144 Hz panel does not spin the loop (and battery) faster
// than the smoothing can benefit from.
double chatLagFramePeriodSeconds(double displayHz);
double chatLagPosePredictionSeconds(double displayHz);
// Pose prediction aligned to the display instant: a
// transform sampled `sinceVsyncSeconds` after a vsync is
// shown at the next vsync, i.e. one period minus the
// sample phase later, not a full period later. Predicting
// a fixed full period over-predicts by however much loop
// work ran before the sample, and that work varies frame
// to frame, turning into target jitter proportional to
// head velocity. The result is floored at half a period:
// a sample taken late in the frame may miss the
// compositor deadline and only show at the vsync after
// next, so predicting near zero would under-predict by
// almost a full frame in that case. Unknown phase
// (negative) falls back to the fixed one-period value.
double chatLagPosePredictionForPhaseSeconds(
    double sinceVsyncSeconds, double displayHz);

// Aggregated delayed-follow pacing diagnostics (b17): the
// remaining intermittent judder is suspected to be main-loop
// frame drops (loop work overrunning one display period, so
// the absolute transform misses a compositor deadline and
// the same pose shows for two frames). The shell feeds one
// sample per paced frame plus per-section timings for the
// heavy loop blocks, and logs one summary line every 10 s
// while delayed follow is on and the strip is shown, so a
// pasted log shows whether drops happen and which section
// caused the worst one. Pure aggregation: unit-testable.
enum class LagPacingSection {
    DeviceCheck = 0,
    DiagDump,
    ChatPresent,
    PanelPresent,
    DashPresent,
    Count,
};
const char* lagPacingSectionName(LagPacingSection section);
struct LagPacingStats {
    long frames = 0;
    long overrun = 0;      // loop work >= one display period
    long missedVsync = 0;  // vsync frame counter jumped >= 2
    double intervalMaxMs = 0.0;  // loop-top to loop-top
    double workMaxMs = 0.0;      // loop-top to pacing point
    double phaseMaxMs = 0.0;     // vsync phase at pacing
    double sectionMaxMs[(int)LagPacingSection::Count] = {};
    long sectionCount[(int)LagPacingSection::Count] = {};
    void reset() { *this = LagPacingStats(); }
    void addFrame(double intervalMs, double workMs,
                  double phaseMs, bool overran,
                  bool missed);
    void addSection(LagPacingSection section, double ms);
    LagPacingSection worstSection() const;
    double worstSectionMs() const;
};
class LaggedTransform {
public:
    static constexpr float kSnapDistanceMeters = 1.5f;
    bool initialized() const { return initialized_; }
    const Transform& current() const { return current_; }
    void reset() {
        initialized_ = false;
        velocity_ = {};
        angularVelocity_ = {};
    }
    void snap(const Transform& target) {
        current_ = target;
        velocity_ = {};
        angularVelocity_ = {};
        initialized_ = true;
    }
    // Ease toward `target`. Disabled (or first call)
    // snaps exactly, preserving the pre-b5 rigid follow.
    Transform update(const Transform& target, double dtSeconds,
                     int speed, bool enabled);

private:
    Transform current_ = Transform::identity();
    // Spring state: linear velocity (m/s) and angular
    // velocity (rad/s, world axis) of the strip itself.
    Vec3 velocity_;
    Vec3 angularVelocity_;
    bool initialized_ = false;
};

// a47: panel position adjustment from the settings window.
// The offset is relative to the follow target (left/right
// controller or HMD). Axes 0..2 move X/Y/Z by
// kPanelOffsetMoveStepMeters (1 cm); axes 3..5 rotate
// pitch (X) / yaw (Y) / roll (Z) by
// kPanelOffsetRotateStepDegrees (2 degrees) about the
// follow target's axes. `dir` is +1 or -1. Position is
// clamped per axis so the panel cannot be adjusted out of
// reach; rotation is unclamped (display wraps).
constexpr float kPanelOffsetMoveStepMeters = 0.01f;
constexpr float kPanelOffsetRotateStepDegrees = 2.0f;
constexpr float kPanelOffsetMaxMeters = 1.0f;
void adjustPanelOffset(Transform& offset, int axis, int dir);
// Pitch/yaw/roll in degrees for display, extracted as
// R = Ry(yaw) * Rx(pitch) * Rz(roll). Pitch is in
// [-90, 90], yaw/roll in [-180, 180].
Vec3 panelOffsetEulerDegrees(const Quat& rotation);

}  // namespace muse_voice
