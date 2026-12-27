#pragma once
#include <cwchar>
#include <cmath>
#include <atomic>
#include <cstdint>

namespace r2w::stalker2 {
inline bool matches(const wchar_t* name) {
    return !_wcsicmp(name, L"Stalker2-Win64-Shipping.exe") ||
           !_wcsicmp(name, L"Stalker2-WinGDK-Shipping.exe");
}

inline bool full_view(uint64_t width, uint32_t height, const uint32_t* area,
                      uint32_t screen_w, uint32_t screen_h) {
    return screen_w && screen_h && width == screen_w && height == screen_h &&
           !area[0] && !area[1] && (!area[2] || area[2] == width) &&
           (!area[3] || area[3] == height);
}

inline std::atomic<bool> trace_requested{false};
bool enabled();
bool detected();

// The reference is learned from actual mouse turns, never menu projection data.
inline bool valid(float v) { return v > 0.05f && v < 3.0f; }
inline float scale(float base, float current) {
    if (!valid(base) || !valid(current) || std::fabs(base-current) < 0.002f) return 1.f;
    const float ratio = std::tan(current * 0.5f) / std::tan(base * 0.5f);
    return ratio > 0.025f && ratio < 2.f ? ratio : 1.f;
}

struct Optic {
    std::atomic<float> reference{0};
    std::atomic<float> fov{0}, yaw{0}, pitch{0};
    std::atomic<int> nx{0}, ny{0};

    void reset_zoom(float v) {
        fov.store(0);
        nx.store(0);
        ny.store(0);
        fov.store(v);
    }

    // Do not let a noisy optic measurement replace a reliable prediction.
    static float refine(float prediction, float sample, int n) {
        return n >= 5 && std::fabs(sample-prediction) <= 0.15f*std::fabs(prediction)
            ? sample : prediction;
    }
    void apply(float current, float& x, float& y, bool learn) const {
        const float k = scale(reference.load(),current);
        if (k == 1.f) return;
        x *= k;
        y *= k;
        if (learn && std::fabs(current-fov.load()) < 0.002f) {
            x = refine(x, std::fabs(yaw.load()), nx.load());
            y = refine(y, pitch.load(), ny.load());
        }
    }
};
inline Optic optic;

// A ring slot is borrowed, not retained. The capture serial changes even if the
// game reuses the same texture twice during a single presentation.
struct DepthGroup {
    uint64_t serial=0, first=0;
    uint32_t token=0, size=0;
    int slot=-1;
    float vfov=0;
    bool matches(uint32_t id, uint32_t count, uint32_t place, uint64_t frame,
                 float v, uint64_t capture) const {
        return slot>=0 && serial && capture==serial && token==id && count==size &&
            place>0 && place<size && frame>=first && frame-first==place &&
            valid(v) && std::fabs(vfov-v)<0.002f;
    }
};
}
