#pragma once
#include <cstdint>
#include <cmath>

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
}
