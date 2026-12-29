#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <atomic>

namespace r2w::repeatwarp {
inline std::atomic<bool> enabled{false};
inline std::atomic<unsigned> filled{0},recovered{0};
// Producer only. Collect every MFG picture including generated ones.
// A long isolated interval must not move the next deadline.
struct Cadence {
    double intervals[9]{};
    unsigned count=0,cursor=0;
    double add(double ms) {
        if (!(ms>0 && ms<100)) { *this={}; return 0; }
        intervals[cursor]=ms;
        cursor=(cursor+1)%9;
        if (count<9) ++count;
        if (count<5) return 0;
        double sorted[9];
        std::copy_n(intervals,count,sorted);
        std::sort(sorted,sorted+count);
        return std::clamp(sorted[count/2],2.,32.);
    }
};
inline double deadline(double cadence_ms,unsigned attempts) {
    return cadence_ms*(1.25+attempts);
}
inline std::atomic<unsigned> threshold_us{0};
struct Turn {
    float yaw=0, pitch=0;
    float length() const { return std::hypot(yaw,pitch); }
};
struct Correction {
    Turn offset{};
    // 'mouse' is movement since the last overlay submission, never the entire
    // input tail from the simulation marker. 'picture' is the actual camera step.
    Turn update(bool repeat,double age_ms,double dt_ms,Turn mouse,Turn picture,float limit) {
        if (!(limit>0 && dt_ms>0 && dt_ms<50 && age_ms>=0) ||
            !std::isfinite(mouse.length()) || !std::isfinite(picture.length()) ||
            mouse.length()>.35f || picture.length()>.35f) return offset={};
        if (repeat) {
            // Freeze the bounded offset on long stalls. Never integrate velocity.
            if (age_ms>32) return offset;
            offset.yaw+=mouse.yaw;
            offset.pitch+=mouse.pitch;
        } else {
            // Ordinary new pictures start unmodified. On recovery subtract the
            // turn already present in the new picture, then release the residue.
            const float carried=offset.length();
            if (carried==0) return {};
            offset.yaw+=mouse.yaw-picture.yaw;
            offset.pitch+=mouse.pitch-picture.pitch;
            const float keep=std::exp(-float(dt_ms)/12.f);
            limit=std::min(limit,carried)*keep;
            offset.yaw*=keep;
            offset.pitch*=keep;
        }
        const float m=offset.length();
        if (m<.000015f) return offset={};
        if (m>limit) {
            offset.yaw*=limit/m;
            offset.pitch*=limit/m;
        }
        return offset;
    }
};
}
