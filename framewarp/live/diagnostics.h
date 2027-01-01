#pragma once
#include "abi.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <mutex>

namespace fw_live {
// The settings UI stays on the presentation side. Camera hooks read a
// single published bit mask, including before the first active prediction.
inline std::atomic<unsigned> braking_options{3};
inline void publish_braking(bool stalker,bool cyberpunk) {
    const unsigned bits=unsigned(stalker) | (unsigned(cyberpunk)<<1);
    if (braking_options.load(std::memory_order_relaxed)!=bits)
        braking_options.store(bits,std::memory_order_relaxed);
}

struct BrakeStats {
    unsigned sampled=0, enabled=0, changed=0, shorter=0, invalid=0;
    double sum=0, peak=0;
    void observe(const FWApi& api,const FWCamera& c,const FWLead& actual) {
        ++sampled;
        if (!c.brake) return;
        ++enabled;
        // Run only during capture. Never pass live history to the control.
        FWCamera off=c;
        off.brake=0;
        FWLead control{};
        api.predict(&off,&control);
        const double delta=std::hypot(actual.yaw-control.yaw,actual.pitch-control.pitch);
        if (!std::isfinite(delta)) { ++invalid; return; }
        if (delta<=1e-7) return;
        ++changed;
        if (std::hypot(actual.yaw,actual.pitch)<std::hypot(control.yaw,control.pitch)) ++shorter;
        const double degrees=delta*57.29577951308232;
        sum+=degrees;
        peak=std::max(peak,degrees);
    }
    void write(FILE* file,const char* game) const {
        if (!sampled) return;
        std::fprintf(file,"Draw Ahead %s | sampled=%u enabled=%u changed=%u shorter=%u "
            "mean_changed_deg=%.6f peak_deg=%.6f invalid=%u\n",game,sampled,enabled,changed,
            shorter,changed ? sum/changed : 0.,peak,invalid);
    }
};

struct BrakeTrace {
    std::atomic<uint64_t> session{0};
    std::mutex guard;
    BrakeStats stalker{}, cyberpunk{};
    std::atomic<unsigned> dropped{0};
    void begin(uint64_t id) {
        std::lock_guard<std::mutex> lock(guard);
        stalker={}; cyberpunk={}; dropped=0;
        session.store(id,std::memory_order_release);
    }
    void sample(uint64_t id,const FWApi& api,const FWCamera& c,const FWLead& actual) {
        std::unique_lock<std::mutex> lock(guard,std::try_to_lock);
        if (!lock) { ++dropped; return; }
        if (session.load(std::memory_order_acquire)!=id) return;
        (c.profile==FW_STALKER ? stalker : cyberpunk).observe(api,c,actual);
    }
    void stop() { session.store(0,std::memory_order_release); }
    void write(FILE* file) {
        std::lock_guard<std::mutex> lock(guard);
        stalker.write(file,"STALKER2");
        cyberpunk.write(file,"Cyberpunk");
        std::fprintf(file,"Draw Ahead dropped samples=%u\n",dropped.load());
    }
};
inline BrakeTrace brake_trace;
}
