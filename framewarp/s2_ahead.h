#pragma once
#include "s2_camera.h"
#include "cp_engine_math.h"

namespace r2w::s2ahead {
constexpr double rad=0.017453292519943295;
struct Lead { double yaw=0,pitch=0; }; // radians, +right/+up
struct Handoff {
    uintptr_t source=0;
    int64_t stamp=0;
    uint32_t token=0;
    s2cam::View raw{};
    Lead lead{};
    bool done=false, accepted=false;
    bool turned() const { return lead.yaw!=0 || lead.pitch!=0; }
    bool matches(double yaw,double pitch,double hfov) const {
        return std::abs(std::remainder(yaw-raw.yaw-lead.yaw/rad,360.0))<0.015 &&
            std::abs(pitch-raw.pitch-lead.pitch/rad)<0.015 && std::abs(hfov-raw.hfov)<0.25;
    }
};
struct Tracker {
    Handoff entries[16]{};
    uintptr_t source=0;
    uint32_t last=0;
    unsigned streak=0, turns=0, misses=0;
    int64_t active=0, last_pose=0;
    double reach=0, sx=0, sy=0;
    s2cam::View previous{};
    void presented(int64_t now,double elapsed,double x,double y) {
        if (elapsed>=0.001 && elapsed<=0.060 && std::isfinite(x) && std::isfinite(y)) {
            if (!reach) reach=elapsed;
            else if (elapsed<=1.8*reach) reach+=0.15*(elapsed-reach);
            sx=x; sy=y; active=now;
        }
    }
    bool eligible(const Handoff& h,int64_t hz) const {
        const auto& v=h.raw;
        if (!hz || !active || !last_pose || h.stamp<active || h.stamp-active>hz/10 ||
            h.stamp<last_pose || h.stamp-last_pose>hz/10 || streak<3 || source!=h.source ||
            uint32_t(h.token-last)>3 || h.token==last || std::abs(v.pitch)>79 ||
            std::abs(v.roll)>5 || std::abs(v.hfov-previous.hfov)>0.1 ||
            std::abs(std::remainder(v.yaw-previous.yaw,360.0))>25 ||
            std::abs(v.pitch-previous.pitch)>20) return false;
        for (int i=0;i<3;++i) if (std::abs(v.xyz[i]-previous.xyz[i])>300) return false;
        return true;
    }
    Lead predict(double share,double pitch,double dx,double dy,double vx,double vy) const {
        Lead p;
        if (!(share>0 && share<=1.5) || std::abs(dx)>500 || std::abs(dy)>500 ||
            !std::isfinite(vx) || !std::isfinite(vy) || std::abs(pitch)>79) return p;
        cp_math::compute_draw_ahead_lead(share,reach,dx*std::min(1.0,share),dy*std::min(1.0,share),
            vx,vy,sx,sy,0,0,pitch*rad,p.yaw,p.pitch);
        // Keep the first UE test within a small angular envelope at high mouse speeds.
        const double magnitude=std::hypot(p.yaw,p.pitch);
        if (!std::isfinite(magnitude)) return {};
        if (magnitude>5*rad) { p.yaw*=5*rad/magnitude; p.pitch*=5*rad/magnitude; }
        return p;
    }
    Handoff* match(uint32_t token,int64_t now,int64_t hz,double yaw,double pitch,double hfov) {
        auto& h=entries[token%16];
        if (!h.source || h.token!=token || now<h.stamp || now-h.stamp>hz/10) return nullptr;
        const bool ok=h.matches(yaw,pitch,hfov);
        if (h.done) return ok && h.accepted ? &h : nullptr;
        h.done=true; h.accepted=ok;
        if (!ok) {
            if (h.turned()) ++misses;
            streak=0; active=0;
            return nullptr;
        }
        if (h.turned()) ++turns;
        if (h.stamp>last_pose) {
            const bool same=source==h.source && token==last+1 && h.stamp-last_pose<hz/10 &&
                std::abs(previous.hfov-h.raw.hfov)<0.1;
            streak=same ? std::min(streak+1,4u) : 1;
            source=h.source; last=token; last_pose=h.stamp; previous=h.raw;
        }
        return &h;
    }
};
inline std::atomic<int> percent{0};
inline std::atomic<uint64_t> marker{0};
inline std::atomic<int64_t> drain{0};
inline std::mutex guard;
inline Tracker tracker;
inline void configure(int value,int64_t now,int64_t hz) {
    if (value==percent.load(std::memory_order_relaxed)) return;
    std::lock_guard<std::mutex> l(guard);
    tracker.active=0; tracker.streak=0; tracker.reach=0;
    if (!value) drain.store(now+hz/8); // still compensate frames already handed to UE
    percent.store(value);
}
}
