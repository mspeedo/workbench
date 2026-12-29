#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <atomic>

namespace r2w::repeatwarp {
inline std::atomic<bool> enabled{false};
inline std::atomic<unsigned> filled{0},recovered{0};
// Producer only. Measure only the original slot of each consecutive MFG group.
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
        return std::clamp(sorted[count/2],2.,80.);
    }
};
struct Plan {
    int64_t original=0;
    double source_ms=0, spacing_ms=0;
    double threshold() const { return 1.25*source_ms; }
    double first(double elapsed_at_pick) const {
        return std::max(spacing_ms,threshold()-elapsed_at_pick);
    }
};
// Both the producer and the presenter can detect the same overdue original.
// The monotonic watermark survives a UI reset so that stall cannot count twice.
struct DeadlineCounter {
    std::atomic<int64_t> watermark{0};
    std::atomic<unsigned> missed{0};
    void check(const Plan& plan,double elapsed_ms) {
        if (plan.source_ms<=0 || elapsed_ms<=plan.threshold()) return;
        auto seen=watermark.load();
        while (seen<plan.original) {
            if (watermark.compare_exchange_weak(seen,plan.original)) {
                ++missed;
                break;
            }
        }
    }
};
inline DeadlineCounter deadlines{};
struct SourceClock {
    Cadence cadence{};
    Plan plan{};
    uint32_t last=0;
    Plan observe(int64_t now,int64_t frequency,uint32_t token,unsigned size,bool original) {
        if (size<2 || !frequency) { *this={}; return {}; }
        if (original && (!plan.original || token!=last)) {
            const double dt=plan.original && token==last+1u ?
                1000.*double(now-plan.original)/double(frequency) : 0.;
            plan.source_ms=cadence.add(dt);
            plan.original=now;
            last=token;
        }
        plan.spacing_ms=plan.source_ms/size;
        return plan;
    }
};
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
        if (!(limit>0 && dt_ms>0 && (repeat || dt_ms<50) && age_ms>=0) ||
            !std::isfinite(mouse.length()) || !std::isfinite(picture.length()) ||
            mouse.length()>.35f || picture.length()>.35f) return offset={};
        if (repeat) {
            // A long wait without mouse motion is valid. Integrate counts only.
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
