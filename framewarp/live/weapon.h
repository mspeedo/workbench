#pragma once
#include "abi.h"
#include "../cp_engine_math.h"

// Cyberpunk 2077 pose projection. No engine addresses or game objects cross the ABI.
namespace fw_engine::cp {
using Vec3f = FWVec3;
using Quatf = FWQuat;
enum TargetIdx : int {
    kTgtCam = 0,
    kTgtRHand,
    kTgtLHand,
    kTgtRFore,
    kTgtLFore,
    kTgtRWeap,
    kTgtLWeap,
    kTgtCount
};

inline Vec3f qrot(Quatf q, Vec3f v) {
    const float tx = 2.0f * (q.y * v.z - q.z * v.y);
    const float ty = 2.0f * (q.z * v.x - q.x * v.z);
    const float tz = 2.0f * (q.x * v.y - q.y * v.x);
    return {
        v.x + q.w * tx + (q.y * tz - q.z * ty),
        v.y + q.w * ty + (q.z * tx - q.x * tz),
        v.z + q.w * tz + (q.x * ty - q.y * tx),
    };
}

inline void project_sphere(Vec3f pt, float rad, float depth_radius, Vec3f cam, float sin_p, float cos_p,
                    float inv_2tx, float inv_2ty,
                    float& u0, float& v0, float& u1, float& v1, float& zmax, bool& any) {
    const float dx = pt.x - cam.x;
    const float dy = pt.y - cam.y;
    const float dz = pt.z - cam.z;
    const float cx = dx;
    const float cy = dy * cos_p + dz * sin_p;
    const float cz = -dy * sin_p + dz * cos_p;
    if (cy + rad <= 0.03f) return;
    const float ze = std::max(cy, 0.05f);
    const float cu = 0.5f + (cx / ze) * inv_2tx;
    const float cv = 0.5f - (cz / ze) * inv_2ty;
    const float du = (rad / ze) * inv_2tx;
    const float dv = (rad / ze) * inv_2ty;
    const float pu0 = cu - du, pu1 = cu + du;
    const float pv0 = cv - dv, pv1 = cv + dv;
    // Ignore spheres completely outside the screen frustum (e.g. holstered hands at sides).
    if (pu1 < 0.0f || pu0 > 1.0f || pv1 < 0.0f || pv0 > 1.0f) return;
    u0 = std::min(u0, std::clamp(pu0, 0.0f, 1.0f));
    v0 = std::min(v0, std::clamp(pv0, 0.0f, 1.0f));
    u1 = std::max(u1, std::clamp(pu1, 0.0f, 1.0f));
    v1 = std::max(v1, std::clamp(pv1, 0.0f, 1.0f));
    zmax = std::max(zmax, cy + depth_radius);
    any = true;
}

inline void bounds(const FWWeapon* input, FWBounds* out) {
    const auto& pose=*input;
    const bool has_aw=pose.has_rig!=0;
    const float vfov_rad=pose.vfov, aspect=pose.aspect, pitch_rad=pose.pitch;
    const float fov = (vfov_rad > 0.1f && vfov_rad < 2.8f) ? vfov_rad : 1.22f;
    const float asp = (aspect > 0.3f && aspect < 5.0f) ? aspect : (16.0f / 9.0f);
    const float tan_y = std::tan(fov * 0.5f);
    const float tan_x = tan_y * asp;
    const float inv_2ty = 0.5f / tan_y;
    const float inv_2tx = 0.5f / tan_x;
    const float sin_p = std::sin(pitch_rad);
    const float cos_p = std::cos(pitch_rad);

    float u0 = 1.0f, v0 = 1.0f, u1 = 0.0f, v1 = 0.0f, zmax = 0.0f;
    bool any = false;

    auto add = [&](Vec3f pt, float r) {
        project_sphere(pt, r, r, pose.cam, sin_p, cos_p, inv_2tx, inv_2ty, u0, v0, u1, v1, zmax, any);
    };

    if (pose.has_pt[kTgtRHand]) add(pose.pts[kTgtRHand], 0.14f);
    if (pose.has_pt[kTgtLHand]) add(pose.pts[kTgtLHand], 0.14f);
    if (pose.has_pt[kTgtRFore]) add(pose.pts[kTgtRFore], 0.12f);
    if (pose.has_pt[kTgtLFore]) add(pose.pts[kTgtLFore], 0.12f);
    if (pose.has_pt[kTgtRHand] && pose.has_pt[kTgtRFore]) {
        add({0.5f * (pose.pts[kTgtRHand].x + pose.pts[kTgtRFore].x),
             0.5f * (pose.pts[kTgtRHand].y + pose.pts[kTgtRFore].y),
             0.5f * (pose.pts[kTgtRHand].z + pose.pts[kTgtRFore].z)}, 0.12f);
    }
    if (pose.has_pt[kTgtLHand] && pose.has_pt[kTgtLFore]) {
        add({0.5f * (pose.pts[kTgtLHand].x + pose.pts[kTgtLFore].x),
             0.5f * (pose.pts[kTgtLHand].y + pose.pts[kTgtLFore].y),
             0.5f * (pose.pts[kTgtLHand].z + pose.pts[kTgtLFore].z)}, 0.12f);
    }
    if (pose.has_pt[kTgtRWeap]) add(pose.pts[kTgtRWeap], 0.14f);
    if (pose.has_pt[kTgtLWeap]) add(pose.pts[kTgtLWeap], 0.12f);

    if (has_aw && pose.has_pt[kTgtRWeap]) {
        // Pad the weapon's local AABB for muzzle adapters/suppressors (along barrel axis)
        // and optics/scopes (above receiver).
        Vec3f mn = pose.bmin, mx = pose.bmax;
        const float ex = mx.x - mn.x, ey = mx.y - mn.y, ez = mx.z - mn.z;
        constexpr float kMuzzlePad = 0.10f;
        constexpr float kOpticPad = 0.16f;
        if (ey >= ex && ey >= ez) {
            mn.y -= 0.08f; mx.y += kMuzzlePad;
            mn.z -= 0.06f; mx.z += kOpticPad;
            mn.x -= 0.06f; mx.x += 0.06f;
        } else if (ex >= ey && ex >= ez) {
            mn.x -= 0.08f; mx.x += kMuzzlePad;
            mn.z -= 0.06f; mx.z += kOpticPad;
            mn.y -= 0.06f; mx.y += 0.06f;
        } else {
            mn.z -= 0.08f; mx.z += kMuzzlePad;
            mn.y -= 0.08f; mx.y += kOpticPad;
            mn.x -= 0.06f; mx.x += 0.06f;
        }
        const float xs[2] = {mn.x, mx.x};
        const float ys[2] = {mn.y, mx.y};
        const float zs[2] = {mn.z, mx.z};
        for (int ix = 0; ix < 2; ++ix)
            for (int iy = 0; iy < 2; ++iy)
                for (int iz = 0; iz < 2; ++iz) {
                    const Vec3f r = qrot(pose.r_weap_rot, {xs[ix], ys[iy], zs[iz]});
                    const Vec3f origin = pose.pts[kTgtRWeap];
                    // Keep the screen-space coverage radius while tightening only corner depth.
                    project_sphere({origin.x + r.x, origin.y + r.y, origin.z + r.z},
                                   0.12f, 0.04f, pose.cam, sin_p, cos_p, inv_2tx, inv_2ty,
                                   u0, v0, u1, v1, zmax, any);
                }
        out->length = pose.length;
    } else if (any && pose.has_pt[kTgtRWeap]) {
        // Fallback when an equipped weapon rig is static or uses non-standard bone names
        // (e.g. iconic tech snipers like Rasetsu): infer barrel axis from WeaponRight -> LeftHand
        // for two-handed long guns, or project a compact pistol box along WeaponRight orientation.
        const Vec3f rw = pose.pts[kTgtRWeap];
        bool two_handed = false;
        if (pose.has_pt[kTgtLHand]) {
            const Vec3f lh = pose.pts[kTgtLHand];
            const float dx = lh.x - rw.x, dy = lh.y - rw.y, dz = lh.z - rw.z;
            const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (dist >= 0.16f && dist <= 0.85f) {
                two_handed = true;
                const float inv = 1.0f / dist;
                const Vec3f dir{dx * inv, dy * inv, dz * inv};
                const Vec3f up{0.0f, -sin_p, cos_p};
                const float total_len = dist + 0.90f;
                for (float d = 0.15f; d <= total_len + 0.01f; d += 0.25f) {
                    const Vec3f p{rw.x + dir.x * d, rw.y + dir.y * d, rw.z + dir.z * d};
                    add(p, 0.14f);
                    if (d <= dist + 0.35f)
                        add({p.x + up.x * 0.18f, p.y + up.y * 0.18f, p.z + up.z * 0.18f}, 0.12f);
                }
                out->length = total_len;
            }
        }
        if (!two_handed) {
            const float xs[2] = {-0.07f, 0.07f};
            const float ys[2] = {-0.08f, 0.42f};
            const float zs[2] = {-0.06f, 0.16f};
            for (int ix = 0; ix < 2; ++ix)
                for (int iy = 0; iy < 2; ++iy)
                    for (int iz = 0; iz < 2; ++iz) {
                        const Vec3f r = qrot(pose.r_weap_rot, {xs[ix], ys[iy], zs[iz]});
                        add({rw.x + r.x, rw.y + r.y, rw.z + r.z}, 0.12f);
                    }
            out->length = 0.42f;
        }
    } else {
        out->length = 0.0f;
    }

    if (!any || u1 <= u0 || v1 <= v0 || zmax <= 0.04f) {
        *out = {1,1,0,0,0,out->length,1};
        return;
    }
    *out = {u0,v0,u1,v1,r2w::cp_math::weapon_depth_limit(zmax,pose.max_limit),out->length,0};
}
}
