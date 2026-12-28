#pragma once
#include "s2_camera.h"
#include <atomic>
#include <mutex>
#include <cstdint>
#include <cstdio>
#include <algorithm>

// Diagnostic-only, CPU recording order. No engine pointers or shader contents.
namespace r2w::s2diag {
struct Target { unsigned w=0,h=0,fmt=0,colors=0; };
struct Key {
    uint64_t vs,ps;
    unsigned count,instances,first,flags;
    Target rt;
    bool same(const Key& b) const {
        return vs==b.vs && ps==b.ps && count==b.count && instances==b.instances &&
            first==b.first && flags==b.flags && rt.w==b.rt.w && rt.h==b.rt.h &&
            rt.fmt==b.rt.fmt && rt.colors==b.rt.colors;
    }
};
struct Row { Key key{}; unsigned calls=0, seen=0; int64_t first=0,last=0; };
struct Sample {
    uint64_t frame;
    int64_t time,marker;
    unsigned token,flags;
    float fov,near_z,forward[3],pos[3],proj[16];
};
struct Recorder {
    std::mutex guard;
    std::atomic<unsigned> epoch{0};
    unsigned serial=0, used=0, missed=0, samples=0, overflow=0, span=0;
    uint64_t start=0;
    int64_t origin=0;
    // Fixed storage avoids allocation in the draw callback. Index zero is empty.
    unsigned short table[8192]{};
    Row rows[3072]{};
    s2cam::Sample native[128]{};
    unsigned views=0,viewDrops=0;
    Sample cams[128]{};
    void begin(uint64_t frame, unsigned frames, int64_t now) {
        std::lock_guard<std::mutex> l(guard);
        std::fill_n(table,8192,0);
        views=viewDrops=used=missed=samples=overflow=0;
        start=frame; span=std::clamp(frames,1u,32u); origin=now;
        if (++serial==0) ++serial;
        epoch.store(serial);
    }
    void cancel() {
        std::lock_guard<std::mutex> l(guard);
        epoch.store(0);
    }
    bool valid(unsigned id,uint64_t frame) const {
        return id && id==epoch.load(std::memory_order_relaxed) && frame>=start && frame-start<span;
    }
    void camera(unsigned id,const Sample& c) {
        std::lock_guard<std::mutex> l(guard);
        if (!valid(id,c.frame)) return;
        if (samples<128) cams[samples++]=c;
        else ++overflow;
    }
    void draw(unsigned id,uint64_t frame,int64_t time,const Key& k) {
        std::lock_guard<std::mutex> l(guard);
        if (!valid(id,frame)) return;
        uint64_t hash=k.vs;
        for (auto v:{k.ps,uint64_t(k.count),uint64_t(k.first),uint64_t(k.instances),
                     uint64_t(k.flags),uint64_t(k.rt.fmt),uint64_t(k.rt.w),uint64_t(k.rt.h),uint64_t(k.rt.colors)})
            hash=(hash^v)*1099511628211ull;
        unsigned slot=unsigned(hash^(hash>>32))&8191u;
        while (table[slot] && !rows[table[slot]-1].key.same(k)) slot=(slot+1)&8191u;
        if (!table[slot]) {
            if (used==3072) { ++missed; return; }
            rows[used]={k,0,0,time,time};
            table[slot]=static_cast<unsigned short>(++used);
        }
        auto& row=rows[table[slot]-1];
        ++row.calls; row.seen|=1u<<unsigned(frame-start);
        row.first=std::min(row.first,time); row.last=std::max(row.last,time);
    }
};
inline Recorder rec;
}
