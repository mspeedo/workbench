#pragma once
#include <cwchar>
#include <cmath>
#include <algorithm>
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

// One camera writer under g_mutex. Readers access only published medians.
struct Estimate {
    float samples[15]{};
    unsigned used=0, next=0;
    std::atomic<float> published{0};
    void clear() { used=next=0; published.store(0); }
    void add(float value) {
        samples[next]=value;
        next=(next+1)%15;
        if (used<15) ++used;
        if (used<5) return;
        float sorted[15];
        std::copy_n(samples,used,sorted);
        std::sort(sorted,sorted+used);
        const float mid=sorted[used/2];
        unsigned agree=0;
        for (unsigned i=0;i<used;++i)
            agree+=std::fabs(sorted[i]-mid)<=0.12f*std::fabs(mid);
        if (agree>=4 && agree*3>=used*2) published.store(mid);
    }
};
struct Zoom {
    std::atomic<float> fov{0};
    Estimate x,y;
    void reset(float v) {
        fov.store(0);
        x.clear(); y.clear();
        fov.store(v);
    }
};
struct Optic {
    std::atomic<float> reference{0};
    Zoom bank[8];
    unsigned next=0;
    void reset_zoom() {
        for (auto& level:bank) level.reset(0);
        next=0;
    }
    void add(float v,bool horizontal,float value) {
        if (!valid(v) || !std::isfinite(value)) return;
        for (auto& level:bank) {
            if (std::fabs(v-level.fov.load())<0.003f) {
                (horizontal?level.x:level.y).add(value);
                return;
            }
        }
        auto& level=bank[next];
        next=(next+1)%8;
        level.reset(v);
        (horizontal?level.x:level.y).add(value);
    }
    static float refine(float prediction,float sample) {
        return std::fabs(sample-prediction)<=0.5f*std::fabs(prediction) ? sample : prediction;
    }
    void apply(float current,float& x,float& y,bool learn) const {
        const float k=scale(reference.load(),current);
        if (k==1.f) return;
        x*=k; y*=k;
        if (!learn) return;
        for (const auto& level:bank) {
            const float key=level.fov.load();
            if (std::fabs(current-key)>=0.003f) continue;
            const float sx=std::fabs(level.x.published.load()), sy=level.y.published.load();
            if (level.fov.load()!=key) return;
            x=refine(x,sx);
            y=refine(y,sy);
            return;
        }
    }
};
inline Optic optic;

struct Candidate {
    uint64_t res=0;
    unsigned alpha=0;
    void draw(bool good) {
        if (!good) res=0;
        else ++alpha;
    }
    bool ready(uint64_t texture, uint32_t before, uint32_t after) const {
        return res && res==texture && alpha>=3 && before==4 && after==0xc0;
    }
};
void snapshot(uint64_t cmd,uint64_t texture,unsigned draws);
inline std::atomic<unsigned> captured{0};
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
