#pragma once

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

// a40: click edge gate for the own laser. A press only counts when
// it starts while aiming; if the trigger/grip was already held when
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

// a31: temporal latch for laser-mouse mode. The spatial
// enter/exit hysteresis above was not enough on device: the
// laser appeared for an instant and vanished while the user was
// still aiming at the wrist panel. Two things can make the
// computed ray flicker out even though the user has not moved
// off the panel: the wrist panel moves with the other hand, and
// SteamVR's own laser direction is not exactly the controller
// -Z ray this app computes with. So once aiming is detected the
// interactive request is held for a short grace period after
// the last aiming hit, and while SteamVR itself reports the
// laser inside the overlay (mouse-move events, cleared by
// mouse-leave) the request is held regardless of the computed
// ray -- SteamVR's intersection test is authoritative. The
// request still drops promptly after the laser truly leaves
// (mouse-leave + grace expiry), so controller buttons are not
// gated on the laser the rest of the time (a6/a7).
class LaserLatch {
public:
    explicit LaserLatch(double holdSeconds = 2.0)
        : holdSeconds_(holdSeconds) {}
    // Feed once per frame. `aiming` is the computed-ray hit,
    // `mouseInside` is SteamVR's own laser-inside report.
    // Returns whether laser-mouse mode should be requested.
    bool update(double nowSeconds, bool aiming, bool mouseInside);
    void reset() {
        active_ = false;
        lastHit_ = -1e9;
    }
    bool active() const { return active_; }

private:
    double holdSeconds_;
    double lastHit_ = -1e9;
    bool active_ = false;
};

// The panel always follows the wrist controller. What the user can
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
    const Transform& defaultOffset() const { return defaultOffset_; }
    bool isCustomized() const { return !offset_.approxEquals(defaultOffset_); }
    // Panel transform while grabbing (valid only when grabbing()).
    const Transform& grabTransform() const { return grabCurrent_; }

    // Set the wrist offset directly (e.g. restored from config).
    void setOffset(const Transform& offset) { offset_ = offset; }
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

}  // namespace muse_voice
