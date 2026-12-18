#pragma once
#include <cstdint>
#include <cmath>
#include <algorithm>

namespace r2w {
struct FreshMouse {
    int64_t marker = 0, x = 0, y = 0;
    float to_marker_yaw = 0, to_marker_pitch = 0;
};
inline bool fresh_marker_valid(int64_t marker, int64_t camera, int64_t now, int64_t hz) {
    return marker > 0 && marker == camera && now >= marker && now-marker <= hz/10;
}
// The first term brings the interpolated picture up to the rendered camera.
// The second term contains only input which that camera has not consumed.
inline bool fresh_rotation(const FreshMouse& ref, int64_t now, int64_t hz,
                           int64_t x, int64_t y, float sx, float sy,
                           float& yaw, float& pitch) {
    if (!fresh_marker_valid(ref.marker,ref.marker,now,hz)) return false;
    const float dx = float(double(x)-double(ref.x))*sx;
    const float dy = float(double(y)-double(ref.y))*sy;
    const float a = ref.to_marker_yaw+dx, b = ref.to_marker_pitch+dy;
    if (!std::isfinite(a) || !std::isfinite(b)) return false;
    yaw = a;
    pitch = b;
    return true;
}

// In a steady turn the picture camera already advances evenly. Stabilize
// only its angular correction, never the whole camera or the raw event stream.
struct FreshHistory {
    uint64_t frame = 0;
    int64_t stamp = 0;
    unsigned size = 0;
    float yaw = 0, pitch = 0, fov = 0;
};
inline void stabilize_fresh(const FreshHistory& prev, uint64_t frame, unsigned size,
                            int64_t now, int64_t hz, float fov, int strength,
                            float recent_x, float recent_y, float& yaw, float& pitch) {
    if (strength<=0 || !prev.stamp || frame!=prev.frame+1 || prev.size!=size ||
        now<prev.stamp || now-prev.stamp>hz/20 || std::fabs(fov-prev.fov)>.02f) return;
    // Never hold the previous direction through a reversal. With no recent
    // motion, let the camera catch up as it consumes the last mouse event.
    if (!(recent_x*prev.yaw+recent_y*prev.pitch>0) ||
        !(yaw*prev.yaw+pitch*prev.pitch>0)) return;
    const float dx=prev.yaw-yaw, dy=prev.pitch-pitch;
    const float distance=std::hypot(dx,dy);
    if (!(distance>0)) return;
    // Bound the deviation from the raw correction to the recent turn over
    // 8 ms, at most 0.45 degrees. Large flicks break out immediately.
    const float bound=std::min(.007854f,std::hypot(recent_x,recent_y));
    const float mix=std::min(.9f,strength*.01f)*std::min(1.f,bound/distance);
    yaw+=mix*dx;
    pitch+=mix*dy;
}
}
