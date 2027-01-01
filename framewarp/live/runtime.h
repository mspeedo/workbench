#pragma once
#include "host.h"
#include "record.h"
#include "reference.h"
#include "shader_text.h"
#include <string>

namespace fw_live {
inline const char* executable() {
    static const std::string name=[] {
        wchar_t path[MAX_PATH]{};
        const auto n=GetModuleFileNameW(nullptr,path,MAX_PATH);
        if (!n || n>=MAX_PATH) return std::string{};
        std::string result;
        for (DWORD i=0;i<n;++i) {
            wchar_t c=path[i];
            if (c==L'\\' || c==L'/') result.clear();
            else result.push_back(c>127 ? '?' : char(c>=L'A' && c<=L'Z' ? c+32 : c));
        }
        return result;
    }();
    return name.c_str();
}
// Only call under a Lease. Thread-local copies contain no DLL pointers.
inline const FWAdapter& rules(const Lease& lease,uint32_t profile) {
    struct Cache { uint64_t gen=0; uint32_t profile=0; FWAdapter value{}; };
    static thread_local Cache cache;
    if (cache.gen!=engine_generation || cache.profile!=profile) {
        FWAdapter a{};
        lease->adapter(executable(),profile,&a);
        if (!fw_rules::valid(a)) fw_engine::adapter("",FW_GENERIC,&a);
        cache={engine_generation,profile,a};
    }
    return cache.value;
}
inline uint32_t profile_id(const Lease& lease) {
    static thread_local uint64_t gen=0;
    static thread_local uint32_t profile=0;
    if (gen!=engine_generation) {
        profile=lease->identify(executable());
        gen=engine_generation;
    }
    return profile;
}
inline const FWAdapter& rules(const Lease& lease) {
    return rules(lease,profile_id(lease));
}
inline std::atomic<int> shader_status{0};
inline std::atomic<uint64_t> swap_epoch{1};
inline std::atomic<unsigned> timing_status{0};
inline void publish_timing(unsigned value) {
    if (timing_status.load(std::memory_order_relaxed)!=value)
        timing_status.store(value,std::memory_order_relaxed);
}
struct Timing {
    Reference reference{};
    FWHistory history{};
    uint64_t epoch=0, engine=0, stream=0, recorded=0;
    uintptr_t chain=0;
    uint32_t profile=0;
    void idle() {
        if (engine) {
            engine=0;
            history={};
            reference={};
            recorded=0;
        }
        publish_timing(0);
    }
    void prepare(const Lease& lease,uintptr_t current) {
        const auto swap=swap_epoch.load(std::memory_order_relaxed);
        if (swap!=epoch || engine!=engine_generation || current!=chain) {
            epoch=swap;
            engine=engine_generation;
            chain=current;
            profile=profile_id(lease);
            reference={};
            ++stream;
            history={};
            recorded=0;
        }
    }
    FWDecision advance(const FWApi& api,FWObservation& o,fw_record::Event* event) {
        o.profile=profile;
        o.stream=stream;
        if (event) {
            event->valid=true;
            event->input=o;
            event->start=!recorded || recorded!=o.frame;
            if (event->start) event->seed=history;
        }
        recorded=event ? o.frame+1 : 0;
        FWDecision d{};
        api.step(&history,&o,&d);
        if (event) event->output=d;
        const unsigned status=d.learned | (d.applied<<2) | (d.source<<4) |
            (std::min(history.axis[0].votes,255u)<<8) | (std::min(history.axis[1].votes,255u)<<16);
        publish_timing(status);
        return d;
    }
};
}
