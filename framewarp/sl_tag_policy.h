#pragma once
#include <cstdint>

namespace r2w::sl_tag {
// Compatibility only for a missing nested sl::Resource identity. The caller
// separately checks ResourceTag, eTex2d, native D3D12 texture and its extent.
inline bool missing_id(const uint8_t (&guid)[16], uint64_t version, uint32_t type, uint32_t life) {
    if (version > 1 || life > 2 || !(type <= 2 || type == 23 || type == 69)) return false;
    for (auto byte : guid) if (byte) return false;
    return true;
}

enum class UiAction { skip, retain, snapshot };
inline UiAction ui_action(bool enabled, bool indexed, bool until_present, bool in_game, bool list) {
    if (!enabled || !indexed) return UiAction::skip;
    if (until_present) return UiAction::retain;
    return in_game && list ? UiAction::snapshot : UiAction::skip;
}

inline bool full_view(uint64_t width, uint32_t height, const uint32_t* area, uint32_t w, uint32_t h) {
    return w && h && width == w && height == h && !area[0] && !area[1] &&
        (!area[2] || area[2] == w) && (!area[3] || area[3] == h);
}

// Only called after checking the GPU fence. A consumed full-size source can
// be recycled once a later token arrives because the FG group owns its mask.
inline bool consumed(bool full_size, uint64_t read_until, uint32_t incoming, uint32_t stored) {
    const uint32_t advance = incoming - stored;
    return full_size && read_until && advance && advance < 0x80000000u;
}
}

#include <cmath>
#include <cstring>

namespace r2w::sl_tag {
// Normalize axis-permuted perspective projections. Keep conventional Z layouts
// on the original decoder (including its near/far and handedness handling).
inline bool remap_projection(float* p, float* view = nullptr) {
    if (std::fabs(p[15]) > 1e-5f) return false;
    for (int i = 0; i < 16; ++i) if (!std::isfinite(p[i])) return false;
    for (int transpose = 0; transpose <= 1; ++transpose) {
        const auto at = [=](int r, int c) { return transpose ? c*4+r : r*4+c; };
        for (int z = 0; z < 3; ++z) {
            if (std::fabs(std::fabs(p[at(z,3)])-1.f) > 1e-3f) continue;
            const int a = (z+1)%3, b = (z+2)%3;
            if (std::fabs(p[at(a,3)]) > 1e-5f || std::fabs(p[at(b,3)]) > 1e-5f ||
                std::fabs(p[at(a,2)]) > 1e-5f || std::fabs(p[at(b,2)]) > 1e-5f ||
                std::fabs(p[at(3,0)]) > 1e-5f || std::fabs(p[at(3,1)]) > 1e-5f ||
                std::fabs(p[at(3,2)]) < 1e-12f) continue;
            const int x = std::fabs(p[at(a,0)]) > std::fabs(p[at(b,0)]) ? a : b;
            const int y = x == a ? b : a;
            if (x==0 && y==1) return false;
            if (std::fabs(p[at(x,1)]) > 1e-5f || std::fabs(p[at(y,0)]) > 1e-5f ||
                std::fabs(p[at(x,0)]) <= .05f || std::fabs(p[at(y,1)]) <= .05f) continue;
            const int axis[4] = {x,y,z,3};
            float projection[16], world[16]{};
            for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) {
                projection[4*r+c] = p[at(axis[r],c)];
                if (view) world[4*r+c] = view[at(r,axis[c])];
            }
            std::memcpy(p, projection, sizeof(projection));
            if (view) std::memcpy(view, world, sizeof(world));
            return true;
        }
    }
    return false;
}

// Only the immediately preceding, same-thread legacy batch can acquire a
// camera token. Never carry a raw texture pointer across Streamline calls.
struct LegacyBatch {
    uint64_t id = 0, present = 0;
    uint32_t viewport = 0;
    int64_t start = 0;
    bool matches(uint32_t vp, uint64_t frame, int64_t now, int64_t hz) const {
        return id && frame == present && vp == viewport && now >= start &&
               hz > 0 && now - start <= hz / 250;
    }
};

inline bool usable_in_group(uint64_t batch, unsigned place, uint64_t tagged, uint64_t current) {
    return !batch || (!place && tagged == current);
}

inline bool prefer_tag(uint64_t batch, int64_t stamp, uint64_t selected, int64_t other) {
    return bool(batch) != bool(selected) ? !batch : stamp > other;
}

struct MainViewport {
    uint32_t current = ~0u, candidate = ~0u;
    int64_t last = 0, first = 0;
    // Allow a recreated viewport to take over after two valid observations.
    bool accept(uint32_t vp, int64_t now, int64_t hz) {
        if (vp == ~0u || hz <= 0) return false;
        if (current != ~0u && current != vp) {
            if (now <= last || now - last < hz/2) return false;
            if (candidate != vp || now <= first || now-first > hz/4) {
                candidate=vp; first=now;
                return false;
            }
        }
        current=vp; candidate=~0u;
        if (now>last) last=now;
        return true;
    }
};
}
