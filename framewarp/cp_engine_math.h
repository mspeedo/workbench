// Platform-independent Cyberpunk 2077 engine math and state trackers:
//  * REDengine 4 Z-up quaternion / basis helpers and Draw Ahead lead computation
//  * 16-entry Draw Ahead handoff ring (matching Streamline constants & weapon plane camera)
//  * Native camera mode & third-person orbit profile tracker
//  * Live look-turn sensitivity + ADS zoom tracker
//
// Sign convention throughout reflex2warp:
//  * +yaw_right = turn right (clockwise from above in Z-up, i.e. -Z rotation in REDengine)
//  * +pitch_up  = look up (+X local right-axis rotation in REDengine)
//  * +yaw_deg_per_count > 0 turns right on +dx; pitch_deg_per_count < 0 looks down on +dy
//
// Camera profile / REDengine quaternion math adapted from chasmlol/reflex2-framewarp-reshade (MIT).
#pragma once
#include "cp_profile.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace r2w::cp_math {

// Pad the tracked weapon, but never let padding or the minimum rig
// depth override a shorter user-selected near exclusion distance.
inline float weapon_depth_limit(float rig_depth, float max_depth) {
    return std::min(std::max(0.f, max_depth), std::max(0.15f, rig_depth + 0.10f));
}

constexpr double kPi = 3.14159265358979323846;
constexpr double kDeg2Rad = kPi / 180.0;
constexpr double kRad2Deg = 180.0 / kPi;

struct Vec3 {
    double x = 0.0, y = 0.0, z = 0.0;
};

struct Axes {
    Vec3 right, up, fwd;
};

inline Vec3 vec3(const float v[3]) { return {double(v[0]), double(v[1]), double(v[2])}; }
inline double dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 sub(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 add(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 mul(Vec3 a, double t) { return {a.x * t, a.y * t, a.z * t}; }
inline double norm(Vec3 v) { return std::sqrt(dot(v, v)); }
inline double apart(Vec3 a, Vec3 b) { return norm(sub(a, b)); }
inline Vec3 local(const Axes& a, Vec3 v) { return {dot(v, a.right), dot(v, a.fwd), dot(v, a.up)}; }
inline Vec3 world(const Axes& a, Vec3 v) { return add(add(mul(a.right, v.x), mul(a.fwd, v.y)), mul(a.up, v.z)); }

// Quaternion multiplication (x, y, z, w).
inline void quat_mul(const double a[4], const double b[4], double out[4]) {
    out[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    out[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
    out[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
    out[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
}

// REDengine 4 quaternion (x, y, z, w) -> Z-up basis (right = +X, fwd = +Y, up = +Z).
inline Axes axes_from_quat(const double q[4]) {
    const double x = q[0], y = q[1], z = q[2], w = q[3];
    return {
        {1.0 - 2.0 * (y * y + z * z), 2.0 * (x * y + w * z), 2.0 * (x * z - w * y)},
        {2.0 * (x * z + w * y), 2.0 * (y * z - w * x), 1.0 - 2.0 * (x * x + y * y)},
        {2.0 * (x * y - w * z), 1.0 - 2.0 * (x * x + z * z), 2.0 * (y * z + w * x)},
    };
}

inline double heading_of(Vec3 fwd) { return std::atan2(-fwd.x, fwd.y); }
inline double pitch_of(Vec3 fwd) { return std::asin(std::clamp(fwd.z, -1.0, 1.0)); }

inline double wrap_rad(double a) {
    while (a > kPi) a -= 2.0 * kPi;
    while (a < -kPi) a += 2.0 * kPi;
    return a;
}

// Apply a Draw Ahead lead (in reflex2warp sign convention: +yaw_right turns right, +pitch_up looks up)
// to a REDengine 4 quaternion: world-Z yaw first, then camera-local-X pitch.
inline void apply_draw_ahead_quat(const double q[4], double lead_yaw_right, double lead_pitch_up, double out_q[4]) {
    const double lead_z = -lead_yaw_right;
    const double lead_x = lead_pitch_up;
    const double about_up[4] = {0.0, 0.0, std::sin(lead_z * 0.5), std::cos(lead_z * 0.5)};
    const double about_right[4] = {std::sin(lead_x * 0.5), 0.0, 0.0, std::cos(lead_x * 0.5)};
    double half[4];
    quat_mul(about_up, q, half);
    quat_mul(half, about_right, out_q);
}

// Equivalent basis rotation to apply_draw_ahead_quat (used to compute third-person orbit translation).
inline Axes turned_axes(const Axes& own, double lead_yaw_right, double lead_pitch_up) {
    const double lead_z = -lead_yaw_right;
    const double cz = std::cos(lead_z), sz = std::sin(lead_z);
    const auto rot_z = [cz, sz](Vec3 v) -> Vec3 {
        return {v.x * cz - v.y * sz, v.x * sz + v.y * cz, v.z};
    };
    const Vec3 r1 = rot_z(own.right);
    const Vec3 u1 = rot_z(own.up);
    const Vec3 f1 = rot_z(own.fwd);
    const double cp = std::cos(lead_pitch_up), sp = std::sin(lead_pitch_up);
    return {
        r1,
        sub(mul(u1, cp), mul(f1, sp)),
        add(mul(f1, cp), mul(u1, sp)),
    };
}

// --- Native camera mode & third-person orbit profiles (from chasmlol camera_profiles.h) ---

enum CamMode : unsigned { CamFirst = 0, CamFoot = 1, CamDrive = 2, CamHold = 3 };
constexpr const char* kCamModeNames[4] = {"First person", "Third person", "Driving", "Transition"};

struct CamPose {
    CamMode mode = CamFirst;
    uintptr_t id = 0;
    Vec3 arm = {};  // anchor -> eye in the camera's basis (with shoulder offset)
    bool valid = false;
    bool orbit() const { return mode == CamFoot || mode == CamDrive; }
    bool pause() const { return mode == CamHold || (orbit() && !valid); }
};

inline Vec3 orbit_delta(const CamPose& p, const Axes& from, const Axes& to) {
    return sub(world(to, p.arm), world(from, p.arm));
}

// Shift Cyberpunk's 1/131072-metre fixed-point render camera eye to follow third-person orbit.
inline bool translate_eye(const CamPose& pose, const Axes& from, const Axes& to, int32_t xyz[3]) {
    const Vec3 d = orbit_delta(pose, from, to);
    const double offsets[3] = {d.x, d.y, d.z};
    int32_t out[3];
    for (int k = 0; k < 3; ++k) {
        const double n = std::round(double(xyz[k]) + offsets[k] * cp_profile::abi251::fixedScale);
        if (!(n >= double(INT32_MIN) && n <= double(INT32_MAX))) return false;
        out[k] = static_cast<int32_t>(n);
    }
    std::memcpy(xyz, out, sizeof(out));
    return true;
}

struct CamSample {
    CamPose pose;
    Vec3 eye;
    Axes axes;
    uint64_t us = 0;
};

struct CamMatcher {
    CamSample samples[16]{};
    unsigned count = 0;
    CamMode last = CamFirst;
    uintptr_t previous = 0;

    void record(const CamSample& s) { samples[count++ % 16] = s; }

    CamPose select(const Axes& axes, Vec3 eye, uint64_t now_us) {
        CamPose result;
        bool matched = false, external = false;
        for (unsigned j = 0; j < count && j < 16; ++j) {
            const CamSample& s = samples[(count - 1 - j) % 16];
            if (now_us < s.us || now_us - s.us > 100000) continue;
            external |= s.pose.orbit() || s.pose.mode == CamHold;
            if (!(apart(s.eye, eye) <= 0.001 && apart(s.axes.fwd, axes.fwd) <= 0.00018 &&
                  apart(s.axes.right, axes.right) <= 0.00018))
                continue;
            if (!matched) {
                result = s.pose;
                matched = true;
            } else if (s.pose.mode != result.mode || s.pose.id != result.id) {
                result = {CamHold};
            }
        }
        count = 0;
        if (!matched && (external || last != CamFirst)) result = {CamHold};
        if (result.mode != CamHold) {
            if (result.orbit() && (last != result.mode || previous != result.id)) result.valid = false;
            last = result.mode;
            previous = result.id;
        } else {
            previous = 0;
        }
        return result;
    }
};

// --- Draw Ahead handoff ring (16 recent frames) ---

struct HandedEntry {
    Axes drawn;
    double own_q[4] = {0.0, 0.0, 0.0, 1.0};
    double pos[3] = {};
    double lead_yaw_right = 0.0;
    double lead_pitch_up = 0.0;
    int64_t handed_qpc = 0;
    CamPose profile;
};

struct DrawAheadRing {
    HandedEntry entries[16]{};
    uint64_t count = 0;

    void push(const HandedEntry& e) { entries[count++ % 16] = e; }

    // Match Streamline sl::Constants (fwd, right, pos) against recent handoffs.
    // Returns true if matched; fills lead_yaw_right, lead_pitch_up (radians), handed_qpc, and CamMode.
    bool match_streamline(const float fwd[3], const float right[3], const float pos[3], bool pos_ok,
                          float& lead_yaw_right, float& lead_pitch_up, int64_t& handed_qpc, int& mode) const {
        const Vec3 f = vec3(fwd), r = vec3(right);
        const Vec3 p = pos_ok ? vec3(pos) : Vec3{};
        double nearest = 2e-3;
        bool matched = false;
        const HandedEntry* best = nullptr;
        for (uint64_t n = 0; n < 16 && n < count; ++n) {
            const HandedEntry& h = entries[(count - 1 - n) % 16];
            if (apart(h.drawn.fwd, f) < 5e-5 && apart(h.drawn.right, r) < 5e-5) {
                if (!matched) {
                    best = &h;
                    matched = true;
                }
                if (pos_ok) {
                    const double d = apart({h.pos[0], h.pos[1], h.pos[2]}, p);
                    if (d < nearest) {
                        nearest = d;
                        best = &h;
                    }
                }
            }
        }
        if (!best) return false;
        lead_yaw_right = float(best->lead_yaw_right);
        lead_pitch_up = float(best->lead_pitch_up);
        handed_qpc = best->handed_qpc;
        mode = int(best->profile.mode);
        return true;
    }

    // Match on_plane_cameras scene camera against recent handoffs.
    // Returns: 2 = first-person drawn ahead (restore weapon plane to out_own_q),
    //          1 = matched non-led or non-FP, 3 = matched un-predicted own, 0 = unmatched.
    int match_plane_camera(const Axes& scene_axes, double out_own_q[4]) const {
        for (uint64_t n = 0; n < 16 && n < count; ++n) {
            const HandedEntry& h = entries[(count - 1 - n) % 16];
            const bool led = h.lead_yaw_right != 0.0 || h.lead_pitch_up != 0.0;
            if (apart(h.drawn.fwd, scene_axes.fwd) < 5e-5 && apart(h.drawn.right, scene_axes.right) < 5e-5) {
                std::memcpy(out_own_q, h.own_q, 4 * sizeof(double));
                return (led && h.profile.mode == CamFirst) ? 2 : 1;
            }
            if (led) {
                const Axes own = axes_from_quat(h.own_q);
                if (apart(own.fwd, scene_axes.fwd) < 5e-5 && apart(own.right, scene_axes.right) < 5e-5)
                    return 3;
            }
        }
        return 0;
    }
};

// --- Live sensitivity & ADS zoom tracker from Cyberpunk's look function ---

struct LookSensTracker {
    bool yaw_known = false, pitch_known = false;
    double yaw_deg_per_count = 0.0;    // > 0 turns right on +dx
    double pitch_deg_per_count = 0.0;  // < 0 looks down on +dy (non-inverted)
    double zoom_at_yaw = 1.0, zoom_at_pitch = 1.0;
    double zoom = 1.0;
    uint32_t calls_this_frame = 0;
    bool mouse_listed = false;
    double stick_speed_yaw = 0.0;    // rad/s (+ right)
    double stick_speed_pitch = 0.0;  // rad/s (+ up)
    int64_t last_look_qpc = 0;
    int64_t mouse_at_look_x = 0, mouse_at_look_y = 0;
    bool has_mouse_at_look = false;

    // Record one call to Cyberpunk's look function:
    //  * out_heading_deg = out[2] (negative = right in REDengine Z-up)
    //  * out_pitch_deg   = out[1] (positive = up)
    //  * mouse_x         = CameraMouseX (+dx)
    //  * mouse_y         = CameraMouseY (-dy, inverted relative to raw Y!)
    void on_look(double out_heading_deg, double out_pitch_deg, double mouse_x, double mouse_y,
                 bool stick_active, double dt_sec, double current_zoom,
                 int64_t qpc, int64_t raw_x, int64_t raw_y) {
        ++calls_this_frame;
        last_look_qpc = qpc;
        mouse_at_look_x = raw_x;
        mouse_at_look_y = raw_y;
        has_mouse_at_look = true;
        if (current_zoom > 0.0 && std::isfinite(current_zoom)) zoom = current_zoom;
        if (mouse_x != 0.0 || mouse_y != 0.0) mouse_listed = true;
        if (!stick_active) {
            stick_speed_yaw = 0.0;
            stick_speed_pitch = 0.0;
            if (std::fabs(mouse_x) >= 1.0 && std::isfinite(out_heading_deg)) {
                const double r = -out_heading_deg / mouse_x;
                if (std::isfinite(r) && std::fabs(r) > 1e-6 && std::fabs(r) < 5.0) {
                    yaw_deg_per_count = r;
                    zoom_at_yaw = zoom;
                    yaw_known = true;
                }
            }
            if (std::fabs(mouse_y) >= 1.0 && std::isfinite(out_pitch_deg)) {
                // CameraMouseY = -dy, so out_pitch_deg / dy = -out_pitch_deg / mouse_y.
                const double r = -out_pitch_deg / mouse_y;
                if (std::isfinite(r) && std::fabs(r) > 1e-6 && std::fabs(r) < 5.0) {
                    pitch_deg_per_count = r;
                    zoom_at_pitch = zoom;
                    pitch_known = true;
                }
            }
        } else if (dt_sec > 1e-4 && dt_sec < 0.25) {
            // Stick-driven turn rate in reflex2warp sign convention (rad/s).
            const double yaw_rad = -out_heading_deg * kDeg2Rad;
            const double pitch_rad = out_pitch_deg * kDeg2Rad;
            stick_speed_yaw = std::clamp(yaw_rad / dt_sec, -10.0, 10.0);
            stick_speed_pitch = std::clamp(pitch_rad / dt_sec, -10.0, 10.0);
        }
    }

    // Current zoom-adjusted sensitivity in reflex2warp deg/count.
    bool current_sensitivity(float& yaw_deg, float& pitch_deg) const {
        if (!yaw_known) return false;
        const double scale_y = (zoom_at_yaw > 1.0 && zoom > 1.0) ? (zoom_at_yaw / zoom) : 1.0;
        yaw_deg = float(yaw_deg_per_count * scale_y);
        if (pitch_known) {
            const double scale_p = (zoom_at_pitch > 1.0 && zoom > 1.0) ? (zoom_at_pitch / zoom) : 1.0;
            pitch_deg = float(pitch_deg_per_count * scale_p);
        } else {
            pitch_deg = -std::fabs(yaw_deg);
        }
        return std::isfinite(yaw_deg) && std::isfinite(pitch_deg) && std::fabs(yaw_deg) > 1e-6f;
    }

    // Consume per-frame look state at camera handoff; returns true if look ran exactly once this frame.
    bool consume_frame(double& stick_yaw_rate, double& stick_pitch_rate,
                       int64_t& look_x, int64_t& look_y, bool& has_look_mouse) {
        const bool single = (calls_this_frame == 1);
        stick_yaw_rate = single ? stick_speed_yaw : 0.0;
        stick_pitch_rate = single ? stick_speed_pitch : 0.0;
        look_x = mouse_at_look_x;
        look_y = mouse_at_look_y;
        has_look_mouse = single && has_mouse_at_look;
        calls_this_frame = 0;
        mouse_listed = false;
        return single;
    }
};

// Compute Draw Ahead lead angles (radians, +yaw_right, +pitch_up).
inline void compute_draw_ahead_lead(double share, double reach_sec,
                                    double unread_x, double unread_y,
                                    double vel_x, double vel_y,
                                    double yaw_rad_per_count, double pitch_rad_per_count,
                                    double stick_yaw_rate, double stick_pitch_rate,
                                    double current_pitch_rad,
                                    double& out_lead_yaw, double& out_lead_pitch) {
    out_lead_yaw = 0.0;
    out_lead_pitch = 0.0;
    if (!(share > 0.0) || !(reach_sec >= 0.001 && reach_sec <= 0.100)) return;
    constexpr double kMaxMouseLead = 0.35;
    constexpr double kMaxStickLead = 0.50;
    constexpr double kSteepest = 1.40;
    const double ahead_sec = std::clamp(share, 0.0, 1.5) * reach_sec;
    double ly = 0.0, lp = 0.0;
    if (std::isfinite(yaw_rad_per_count) && std::fabs(yaw_rad_per_count) > 1e-8) {
        const double cx = unread_x + vel_x * ahead_sec;
        ly = std::clamp(cx * yaw_rad_per_count, -kMaxMouseLead, kMaxMouseLead);
    }
    if (std::isfinite(pitch_rad_per_count) && std::fabs(pitch_rad_per_count) > 1e-8) {
        const double cy = unread_y + vel_y * ahead_sec;
        lp = std::clamp(cy * pitch_rad_per_count, -kMaxMouseLead, kMaxMouseLead);
    }
    if (stick_yaw_rate != 0.0 || stick_pitch_rate != 0.0) {
        ly = std::clamp(ly + stick_yaw_rate * ahead_sec, -kMaxStickLead, kMaxStickLead);
        lp = std::clamp(lp + stick_pitch_rate * ahead_sec, -kMaxStickLead, kMaxStickLead);
    }
    lp = std::clamp(current_pitch_rad + lp, -kSteepest, kSteepest) - current_pitch_rad;
    if (std::fabs(ly) < 1e-6 && std::fabs(lp) < 1e-6) {
        ly = lp = 0.0;
    }
    out_lead_yaw = ly;
    out_lead_pitch = lp;
}

}  // namespace r2w::cp_math
