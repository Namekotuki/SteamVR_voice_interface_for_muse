#include "muse_voice/placement.hpp"
#include <algorithm>
#include <cmath>

namespace muse_voice {

float Vec3::length() const { return std::sqrt(x * x + y * y + z * z); }
Vec3 Vec3::normalized() const {
    float l = length();
    if (l < 1e-8f) return {0, 0, 0};
    return {x / l, y / l, z / l};
}

Quat Quat::normalized() const {
    float l = std::sqrt(x * x + y * y + z * z + w * w);
    if (l < 1e-8f) return {};
    return {x / l, y / l, z / l, w / l};
}
Quat Quat::operator*(const Quat& o) const {
    return {
        w * o.x + x * o.w + y * o.z - z * o.y,
        w * o.y - x * o.z + y * o.w + z * o.x,
        w * o.z + x * o.y - y * o.x + z * o.w,
        w * o.w - x * o.x - y * o.y - z * o.z,
    };
}
Vec3 Quat::rotate(const Vec3& v) const {
    // v' = q * v * q^-1, expanded.
    Vec3 qv{x, y, z};
    Vec3 t = Vec3{qv.y * v.z - qv.z * v.y,
                  qv.z * v.x - qv.x * v.z,
                  qv.x * v.y - qv.y * v.x} *
             2.0f;
    Vec3 cross{qv.y * t.z - qv.z * t.y,
               qv.z * t.x - qv.x * t.z,
               qv.x * t.y - qv.y * t.x};
    return v + t * w + cross;
}

Transform Transform::inverse() const {
    Quat inv = rotation.normalized().conjugate();
    return {inv.rotate(position * -1.0f), inv};
}
Transform Transform::operator*(const Transform& o) const {
    return {apply(o.position),
            (rotation * o.rotation).normalized()};
}

bool Transform::approxEquals(const Transform& o, float eps) const {
    auto near = [eps](float a, float b) { return std::fabs(a - b) < eps; };
    // q and -q are the same rotation.
    float sign = (rotation.x * o.rotation.x + rotation.y * o.rotation.y +
                      rotation.z * o.rotation.z + rotation.w * o.rotation.w <
                  0)
                     ? -1.0f
                     : 1.0f;
    return near(position.x, o.position.x) && near(position.y, o.position.y) &&
           near(position.z, o.position.z) &&
           near(rotation.x, sign * o.rotation.x) &&
           near(rotation.y, sign * o.rotation.y) &&
           near(rotation.z, sign * o.rotation.z) &&
           near(rotation.w, sign * o.rotation.w);
}

Transform transformFromMat34(const Mat34& m) {
    Transform t;
    t.position = {m.m[0][3], m.m[1][3], m.m[2][3]};
    // Rotation matrix -> quaternion (standard branch method).
    float r00 = m.m[0][0], r01 = m.m[0][1], r02 = m.m[0][2];
    float r10 = m.m[1][0], r11 = m.m[1][1], r12 = m.m[1][2];
    float r20 = m.m[2][0], r21 = m.m[2][1], r22 = m.m[2][2];
    float trace = r00 + r11 + r22;
    Quat q;
    if (trace > 0) {
        float s = std::sqrt(trace + 1.0f) * 2.0f;
        q = {(r21 - r12) / s, (r02 - r20) / s, (r10 - r01) / s, 0.25f * s};
    } else if (r00 > r11 && r00 > r22) {
        float s = std::sqrt(1.0f + r00 - r11 - r22) * 2.0f;
        q = {0.25f * s, (r01 + r10) / s, (r02 + r20) / s, (r21 - r12) / s};
    } else if (r11 > r22) {
        float s = std::sqrt(1.0f + r11 - r00 - r22) * 2.0f;
        q = {(r01 + r10) / s, 0.25f * s, (r12 + r21) / s, (r02 - r20) / s};
    } else {
        float s = std::sqrt(1.0f + r22 - r00 - r11) * 2.0f;
        q = {(r02 + r20) / s, (r12 + r21) / s, 0.25f * s, (r10 - r01) / s};
    }
    t.rotation = q.normalized();
    return t;
}

Mat34 mat34FromTransform(const Transform& t) {
    Quat q = t.rotation.normalized();
    float x = q.x, y = q.y, z = q.z, w = q.w;
    Mat34 m;
    m.m[0][0] = 1 - 2 * (y * y + z * z);
    m.m[0][1] = 2 * (x * y - z * w);
    m.m[0][2] = 2 * (x * z + y * w);
    m.m[0][3] = t.position.x;
    m.m[1][0] = 2 * (x * y + z * w);
    m.m[1][1] = 1 - 2 * (x * x + z * z);
    m.m[1][2] = 2 * (y * z - x * w);
    m.m[1][3] = t.position.y;
    m.m[2][0] = 2 * (x * z - y * w);
    m.m[2][1] = 2 * (y * z + x * w);
    m.m[2][2] = 1 - 2 * (x * x + y * y);
    m.m[2][3] = t.position.z;
    return m;
}


float clampLaserPitch(float degrees) {
    return std::clamp(degrees, kLaserPitchMinDegrees,
                      kLaserPitchMaxDegrees);
}
float clampLaserYaw(float degrees) {
    return std::clamp(degrees, kLaserYawMinDegrees,
                      kLaserYawMaxDegrees);
}
Quat laserLocalRotation(float pitchDegrees, float yawDegrees) {
    const float deg = 3.14159265f / 180.0f;
    float ph = clampLaserPitch(pitchDegrees) * deg * 0.5f;
    // Positive yaw = ray right: rotation about +Y by -yaw
    // (a +Y rotation turns -Z to the left).
    float yh = -clampLaserYaw(yawDegrees) * deg * 0.5f;
    Quat pitch{std::sin(ph), 0, 0, std::cos(ph)};
    Quat yaw{0, std::sin(yh), 0, std::cos(yh)};
    return (yaw * pitch).normalized();
}
Transform laserPointerPose(const Transform& pointer,
                           float pitchDegrees, float yawDegrees) {
    Transform out = pointer;
    out.rotation =
        (pointer.rotation * laserLocalRotation(pitchDegrees, yawDegrees))
            .normalized();
    return out;
}

bool rayHitPanel(const Transform& pointer, const Transform& panel,
                 float widthMeters, float heightMeters,
                 float marginScale, RayPanelHit& hit) {
    Vec3 origin = pointer.position;
    Vec3 dir = pointer.rotation.rotate({0, 0, -1}).normalized();
    // Panel plane: normal is panel local +Z (facing the viewer).
    Vec3 normal = panel.rotation.rotate({0, 0, 1}).normalized();
    float denom = dir.x * normal.x + dir.y * normal.y + dir.z * normal.z;
    if (std::fabs(denom) < 1e-6f) return false;  // ray parallel to panel
    Vec3 toPanel = panel.position - origin;
    float t = (toPanel.x * normal.x + toPanel.y * normal.y +
               toPanel.z * normal.z) /
              denom;
    if (t < 0.05f || t > 4.0f) return false;  // behind / too far
    Vec3 point = origin + dir * t;
    Vec3 local = panel.inverse().apply(point);
    if (std::fabs(local.x) > widthMeters * 0.5f * marginScale ||
        std::fabs(local.y) > heightMeters * 0.5f * marginScale)
        return false;
    hit.u = local.x / widthMeters + 0.5f;
    hit.v = 0.5f - local.y / heightMeters;
    hit.distance = t;
    hit.local = local;
    return true;
}

bool rayIntersectsPanel(const Transform& pointer, const Transform& panel,
                        float widthMeters, float heightMeters,
                        float marginScale) {
    RayPanelHit hit;
    return rayHitPanel(pointer, panel, widthMeters, heightMeters,
                       marginScale, hit);
}

ChatLaserSelection selectChatLaser(
    const std::vector<LaserCandidate>& candidates,
    const Transform& chat, float widthMeters,
    float heightMeters, float pitchDegrees,
    float yawDegrees) {
    ChatLaserSelection out;
    for (const LaserCandidate& cand : candidates) {
        if (cand.device < 0) continue;
        Transform laser = laserPointerPose(cand.pose, pitchDegrees,
                                           yawDegrees);
        RayPanelHit hit;
        if (rayHitPanel(laser, chat, widthMeters, heightMeters,
                        1.0f, hit)) {
            out.aiming = true;
            out.nearStrip = true;  // a hit always shows the beam
            out.device = cand.device;
            out.hit = hit;
            return out;
        }
        if (!out.nearStrip &&
            rayIntersectsPanel(laser, chat, widthMeters,
                               heightMeters, 2.1f)) {
            out.nearStrip = true;
            out.device = cand.device;
        }
    }
    return out;
}


int clampPanelLookSensitivity(int sensitivity) {
    return std::clamp(sensitivity, 0, 100);
}

void panelLookThresholds(int sensitivity, float& frontDeg,
                         float& gazeDeg) {
    float t = clampPanelLookSensitivity(sensitivity) / 100.0f;
    // 0: strict (35/25), 50: middle (60/45),
    // 100: loose (85/65).
    frontDeg = 35.0f + 50.0f * t;
    gazeDeg = 25.0f + 40.0f * t;
}

namespace {
float angleDegrees(const Vec3& a, const Vec3& b) {
    Vec3 na = a.normalized(), nb = b.normalized();
    float d = std::clamp(na.x * nb.x + na.y * nb.y + na.z * nb.z,
                         -1.0f, 1.0f);
    return std::acos(d) * 180.0f / 3.14159265f;
}
}  // namespace

bool panelLookAngles(const Transform& panel, const Transform& hmd,
                     float& frontDeg, float& gazeDeg) {
    Vec3 toHmd = hmd.position - panel.position;
    if (toHmd.length() < 1e-4f) return false;
    Vec3 normal = panel.rotation.rotate({0, 0, 1});
    Vec3 gaze = hmd.rotation.rotate({0, 0, -1});
    frontDeg = angleDegrees(normal, toHmd);
    gazeDeg = angleDegrees(gaze, toHmd * -1.0f);
    return true;
}

bool panelLookedAt(const Transform& panel, const Transform& hmd,
                   int sensitivity, bool currentlyShown) {
    float front = 0, gaze = 0;
    if (!panelLookAngles(panel, hmd, front, gaze)) return true;
    float frontMax = 0, gazeMax = 0;
    panelLookThresholds(sensitivity, frontMax, gazeMax);
    if (currentlyShown) {
        frontMax += PanelLookGate::kHysteresisDegrees;
        gazeMax += PanelLookGate::kHysteresisDegrees;
    }
    return front <= frontMax && gaze <= gazeMax;
}

bool PanelLookGate::update(const Transform& panel,
                           const Transform& hmd, int sensitivity,
                           double now, bool forceShown) {
    if (forceShown ||
        panelLookedAt(panel, hmd, sensitivity, shown_)) {
        shown_ = true;
        lastLookedAt_ = now;
        return true;
    }
    if (shown_ && now - lastLookedAt_ < kHoldSeconds)
        return true;
    shown_ = false;
    return false;
}

float PanelFade::update(bool shown, double dtSeconds) {
    target_ = shown;
    double dt = std::clamp(dtSeconds, 0.0, 0.1);
    float step = (float)(dt / kFadeSeconds);
    progress_ = shown ? std::min(1.0f, progress_ + step)
                      : std::max(0.0f, progress_ - step);
    // Smoothstep: gentle at both ends, no hard pop.
    alpha_ = progress_ * progress_ * (3.0f - 2.0f * progress_);
    return alpha_;
}

int clampChatLagSpeed(int speed) {
    return std::clamp(speed, 0, 100);
}

double chatLagTimeConstantSeconds(int speed) {
    double t = clampChatLagSpeed(speed) / 100.0;
    // Exponential map: 0 -> 0.45 s, 50 -> ~0.18 s,
    // 100 -> 0.05 s (equal feel per step).
    return 0.45 * std::pow(0.05 / 0.45, t);
}

double chatLagFramePeriodSeconds(double displayHz) {
    double hz = (displayHz >= 30.0 && displayHz <= 240.0)
                    ? displayHz
                    : 90.0;
    return 1.0 / std::min(hz, 120.0);
}

double chatLagPosePredictionSeconds(double displayHz) {
    // One display frame: the transform submitted this loop
    // iteration is composited for the next vsync, so sample
    // the follow pose as it will be then, not as it is now.
    return chatLagFramePeriodSeconds(displayHz);
}

double chatLagPosePredictionForPhaseSeconds(
    double sinceVsyncSeconds, double displayHz) {
    double period = chatLagFramePeriodSeconds(displayHz);
    if (!(sinceVsyncSeconds >= 0.0)) return period;
    double phase = std::fmod(sinceVsyncSeconds, period);
    // Time until the next vsync, floored at half a period
    // (late samples may miss the compositor deadline and
    // show one vsync later still; see placement.hpp).
    return std::clamp(period - phase, 0.5 * period, period);
}

const char* lagPacingSectionName(LagPacingSection section) {
    switch (section) {
        case LagPacingSection::DeviceCheck: return "deviceCheck";
        case LagPacingSection::DiagDump: return "diagDump";
        case LagPacingSection::ChatPresent: return "chatPresent";
        case LagPacingSection::PanelPresent: return "panelPresent";
        case LagPacingSection::DashPresent: return "dashPresent";
        case LagPacingSection::Count: break;
    }
    return "none";
}

void LagPacingStats::addFrame(double intervalMs, double workMs,
                              double phaseMs, bool overran,
                              bool missed) {
    ++frames;
    if (overran) ++overrun;
    if (missed) ++missedVsync;
    if (intervalMs > intervalMaxMs) intervalMaxMs = intervalMs;
    if (workMs > workMaxMs) workMaxMs = workMs;
    if (phaseMs > phaseMaxMs) phaseMaxMs = phaseMs;
}

void LagPacingStats::addSection(LagPacingSection section,
                                double ms) {
    int i = (int)section;
    if (i < 0 || i >= (int)LagPacingSection::Count) return;
    ++sectionCount[i];
    if (ms > sectionMaxMs[i]) sectionMaxMs[i] = ms;
}

LagPacingSection LagPacingStats::worstSection() const {
    int worst = 0;
    for (int i = 1; i < (int)LagPacingSection::Count; ++i)
        if (sectionMaxMs[i] > sectionMaxMs[worst]) worst = i;
    return (LagPacingSection)worst;
}

double LagPacingStats::worstSectionMs() const {
    return sectionMaxMs[(int)worstSection()];
}

namespace {
// Rotation vector (axis * angle, shortest path) of q.
Vec3 quatToRotationVector(const Quat& qIn) {
    Quat q = qIn.normalized();
    if (q.w < 0) q = {-q.x, -q.y, -q.z, -q.w};
    float s = std::sqrt(std::max(
        0.0f, q.x * q.x + q.y * q.y + q.z * q.z));
    if (s < 1e-6f) return {2.0f * q.x, 2.0f * q.y, 2.0f * q.z};
    float angle = 2.0f * std::atan2(s, q.w);
    float scale = angle / s;
    return {q.x * scale, q.y * scale, q.z * scale};
}
Quat quatFromRotationVector(const Vec3& r) {
    float angle = r.length();
    if (angle < 1e-8f)
        return Quat{r.x * 0.5f, r.y * 0.5f, r.z * 0.5f, 1.0f}
            .normalized();
    float half = angle * 0.5f;
    float scale = std::sin(half) / angle;
    return {r.x * scale, r.y * scale, r.z * scale,
            std::cos(half)};
}
// One exact critically-damped-spring step for a scalar
// error e (target - current) whose derivative is eDot:
// e'' = -omega^2 e - 2 omega e'. Exact for a constant
// target over dt, so the result does not depend on the
// frame rate or on dt jitter beyond the sample timing
// itself. Returns the new error; eDot is updated in place.
double springStepError(double e, double& eDot, double omega,
                       double dt) {
    double decay = std::exp(-omega * dt);
    double a = eDot + omega * e;
    double eNew = (e + a * dt) * decay;
    eDot = (eDot - omega * a * dt) * decay;
    return eNew;
}
}  // namespace

Transform LaggedTransform::update(const Transform& target,
                                  double dtSeconds, int speed,
                                  bool enabled) {
    if (!enabled || !initialized_) {
        snap(target);
        return current_;
    }
    Vec3 delta = target.position - current_.position;
    if (delta.length() > kSnapDistanceMeters) {
        snap(target);
        return current_;
    }
    double dt = std::clamp(dtSeconds, 0.0, 0.1);
    if (dt <= 0.0) return current_;
    // omega = 2/tau keeps the constant-speed lag at tau
    // seconds, matching the old exponential filter (see
    // placement.hpp), while the velocity state keeps the
    // strip's motion continuous across head start/stop/
    // reversal and attenuates predicted-pose jitter more.
    double omega = 2.0 / chatLagTimeConstantSeconds(speed);
    {
        // Position: error e = target - current, e' = -v
        // (target treated as constant over this step; it
        // is re-sampled, predicted to display time, every
        // frame).
        double eDot[3] = {-velocity_.x, -velocity_.y,
                          -velocity_.z};
        double e[3] = {delta.x, delta.y, delta.z};
        for (int i = 0; i < 3; ++i)
            e[i] = springStepError(e[i], eDot[i], omega, dt);
        current_.position = {target.position.x - (float)e[0],
                             target.position.y - (float)e[1],
                             target.position.z - (float)e[2]};
        velocity_ = {(float)-eDot[0], (float)-eDot[1],
                     (float)-eDot[2]};
    }
    {
        // Rotation: same spring on the world-frame
        // rotation-vector error log(qTarget * qCurrent^-1),
        // whose derivative is -angularVelocity for a fixed
        // target. Rebuilt from the target each step, so
        // no quaternion drift accumulates.
        Quat qTarget = target.rotation.normalized();
        Vec3 err = quatToRotationVector(
            qTarget * current_.rotation.conjugate());
        double eDot[3] = {-angularVelocity_.x,
                          -angularVelocity_.y,
                          -angularVelocity_.z};
        double e[3] = {err.x, err.y, err.z};
        for (int i = 0; i < 3; ++i)
            e[i] = springStepError(e[i], eDot[i], omega, dt);
        Vec3 errNew{(float)e[0], (float)e[1], (float)e[2]};
        current_.rotation =
            (quatFromRotationVector(errNew * -1.0f) * qTarget)
                .normalized();
        angularVelocity_ = {(float)-eDot[0], (float)-eDot[1],
                            (float)-eDot[2]};
    }
    return current_;
}

void PanelPlacement::beginGrab(const Transform& pointer,
                               const Transform& panel) {
    grabbing_ = true;
    lastPointer_ = pointer;
    grabOffset_ = pointer.inverse() * panel;
    grabCurrent_ = panel;
}

Transform PanelPlacement::updateGrab(const Transform& pointer) {
    if (!grabbing_) return grabCurrent_;
    lastPointer_ = pointer;
    grabCurrent_ = pointer * grabOffset_;
    return grabCurrent_;
}

Transform PanelPlacement::adjustDistance(float deltaMeters) {
    if (!grabbing_ || deltaMeters == 0.0f) return grabCurrent_;
    // Move along pointer forward (-Z in pointer space, OpenVR style).
    Vec3 forward = lastPointer_.rotation.rotate({0, 0, -1});
    Vec3 toPanel = grabCurrent_.position - lastPointer_.position;
    float dist = toPanel.length();
    float target = std::clamp(dist + deltaMeters, kMinGrabDistance,
                              kMaxGrabDistance);
    if (target == dist) return grabCurrent_;
    // Solve |toPanel + forward*t| = target for t (the panel may be
    // offset sideways from the pointer axis, so t != target - dist).
    float dpar = toPanel.x * forward.x + toPanel.y * forward.y +
                 toPanel.z * forward.z;
    float disc = dpar * dpar - dist * dist + target * target;
    float t;
    if (disc < 0.0f) {
        // Panel is too far sideways to reach the target distance by
        // sliding along the forward axis; pull it straight toward the
        // pointer instead.
        grabCurrent_.position =
            lastPointer_.position + toPanel.normalized() * target;
        grabOffset_ = lastPointer_.inverse() * grabCurrent_;
        return grabCurrent_;
    } else {
        float root = std::sqrt(disc);
        float t1 = -dpar + root, t2 = -dpar - root;
        // Pick the root in the requested direction, nearer to delta.
        t = (std::fabs(t1 - deltaMeters) < std::fabs(t2 - deltaMeters))
                ? t1
                : t2;
    }
    if (t == 0.0f) return grabCurrent_;
    grabCurrent_.position = grabCurrent_.position + forward * t;
    // Re-derive the offset so subsequent updateGrab() keeps the new
    // distance instead of snapping back.
    grabOffset_ = lastPointer_.inverse() * grabCurrent_;
    return grabCurrent_;
}

Transform PanelPlacement::endGrab(const Transform& wrist) {
    if (!grabbing_) return offset_;
    grabbing_ = false;
    // The dropped spot becomes the new offset in wrist-controller
    // space; the panel keeps following the wrist from there.
    offset_ = wrist.inverse() * grabCurrent_;
    return offset_;
}

void PanelPlacement::cancelGrab() { grabbing_ = false; }

void adjustPanelOffset(Transform& offset, int axis, int dir) {
    if (dir == 0) return;
    float sign = dir > 0 ? 1.0f : -1.0f;
    if (axis >= 0 && axis <= 2) {
        float* comp = axis == 0   ? &offset.position.x
                      : axis == 1 ? &offset.position.y
                                  : &offset.position.z;
        *comp = std::clamp(*comp + sign * kPanelOffsetMoveStepMeters,
                           -kPanelOffsetMaxMeters,
                           kPanelOffsetMaxMeters);
        return;
    }
    if (axis < 3 || axis > 5) return;
    const float half = sign * kPanelOffsetRotateStepDegrees *
                       3.14159265f / 360.0f;
    float sn = std::sin(half), cs = std::cos(half);
    Quat delta = axis == 3   ? Quat{sn, 0, 0, cs}
                 : axis == 4 ? Quat{0, sn, 0, cs}
                             : Quat{0, 0, sn, cs};
    // Premultiply: rotate about the follow target's axes,
    // so pitch always tilts the panel up/down relative to
    // the hand/HMD regardless of its current orientation.
    offset.rotation = (delta * offset.rotation).normalized();
}

Vec3 panelOffsetEulerDegrees(const Quat& rotation) {
    Mat34 m = mat34FromTransform(
        Transform{Vec3{}, rotation.normalized()});
    const float rad2deg = 180.0f / 3.14159265f;
    float pitch = std::asin(std::clamp(-m.m[1][2], -1.0f, 1.0f));
    float yaw = std::atan2(m.m[0][2], m.m[2][2]);
    float roll = std::atan2(m.m[1][0], m.m[1][1]);
    return {pitch * rad2deg, yaw * rad2deg, roll * rad2deg};
}

}  // namespace muse_voice
