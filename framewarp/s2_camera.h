#pragma once
#include <atomic>
#include <mutex>
#include <cstddef>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace r2w::s2cam {
// UE5 double-precision FMinimalViewInfo prefix, never retained by pointer.
struct View {
    double xyz[3], pitch, yaw, roll;
    float hfov;
    bool valid() const {
        for (double v : xyz) if (!std::isfinite(v) || std::abs(v)>1e8) return false;
        return std::abs(pitch)<=360 && std::abs(yaw)<=3600 && std::abs(roll)<=360 &&
               hfov>1 && hfov<179;
    }
};
static_assert(offsetof(View,hfov)==48);
struct Sample { int64_t time; View pose; };
enum State : unsigned { Idle, Absent, Ambiguous, Unsupported, Failed, Listening };
inline const char* status[]={"waiting for initialization","camera writer not found",
    "multiple camera writers","unverified camera function","hook unavailable","ready"};
inline std::atomic<unsigned> state{Idle};
inline std::atomic<bool> armed{false};
inline std::atomic<unsigned> calls{0}, valid{0};

// Local, stationary pre-render experiment. Acquire on separate matching
// Streamline tokens. Repeated component calls never advance acquisition.
inline std::atomic<int> mode{0};
inline std::atomic<unsigned> applied{0}, confirmed{0};
inline std::atomic<bool> locked{false};
inline std::mutex test_mutex;
struct Trial {
    uintptr_t source=0, latest=0;
    View base{}, raw{};
    double stamp=-1, last_sl=-1;
    unsigned matches=0;
    uint32_t token=0;
    bool wrote=false;
    int direction=0;
    static double delta(double a,double b) { return std::remainder(a-b,360.0); }
    bool near_base(const View& v) const {
        return std::abs(delta(v.yaw,base.yaw))<0.2 && std::abs(v.pitch-base.pitch)<0.2 &&
            std::abs(v.hfov-base.hfov)<0.1 && std::abs(v.xyz[0]-base.xyz[0])<10 &&
            std::abs(v.xyz[1]-base.xyz[1])<10 && std::abs(v.xyz[2]-base.xyz[2])<10;
    }
    bool prepare(uintptr_t id,const View& v,double now,int setting,double& result) {
        if (!id || !v.valid() || (setting!=1 && setting!=2) || std::abs(v.pitch)>80) return false;
        if (direction!=setting || now-last_sl>100 || now<last_sl) {
            matches=0;
            direction=setting;
        }
        if (matches && id!=source) return false;
        if (matches && !near_base(v)) matches=0;
        latest=id; raw=v; stamp=now; wrote=false;
        if (matches<3) return false;
        result=v.yaw+(setting==1?1.0:-1.0);
        return true;
    }
    bool observe_sl(uint32_t frame,double now,double yaw,double pitch,double hfov) {
        if (!latest || stamp<0 || now<stamp || now-stamp>80 ||
            (last_sl>=0 && frame==token)) return false;
        token=frame; last_sl=now; stamp=-1;
        const double change=delta(yaw,raw.yaw);
        const bool compatible=std::abs(pitch-raw.pitch)<0.05 && std::abs(hfov-raw.hfov)<0.25;
        if (wrote) {
            // Record propagation separately from acquisition. A later camera
            // override must remain observable without cycling the test.
            return compatible && std::abs(change-(direction==1?1.0:-1.0))<0.05;
        }
        if (!compatible || !(std::abs(change)<0.05)) { matches=0; return false; }
        if (!matches || source!=latest || !near_base(raw)) {
            source=latest; base=raw; matches=0;
        }
        if (matches<3) ++matches;
        return false;
    }
};
inline Trial trial;
inline void select_mode(int value) {
    if (mode.load(std::memory_order_relaxed)==value) return;
    std::lock_guard<std::mutex> guard(test_mutex);
    mode.store(value); trial={}; locked=false; applied=0; confirmed=0;
}

inline std::atomic<bool> pvr_active{false};

// UE5.5 camera component FOV and aspect stores. Skip the branch displacement.
// See Elhait's STALKER 2 Camera Tweaks, CameraWriter. Never patch a store.
inline bool writer(const unsigned char* p) {
    constexpr unsigned char pre[]={0xf6,0x86,0x62,2,0,0,0x10,0xf3,15,16,0x86,0x30,2,0,0,15,0x85};
    constexpr unsigned char stores[]={0x48,0x8d,0x4b,0x30,0xf3,15,17,0x43,0x30,
        0xf3,15,16,0x86,0x54,2,0,0,0xf3,15,17,0x43,0x5c};
    return !std::memcmp(p,pre,sizeof(pre)) && !std::memcmp(p+21,stores,sizeof(stores));
}

// UE5.5 APlayerCameraManager::ProcessViewRotation: OutViewRotation += OutDeltaRot
// (3 double additions [rsi+0/8/16] += [rbx+0/8/16]). Verified with prologue arg moves.
inline bool pvr_add(const unsigned char* p) {
    constexpr unsigned char seq[]={
        0xf2,0x0f,0x10,0x03,       0xf2,0x0f,0x58,0x06,       0xf2,0x0f,0x11,0x06,
        0xf2,0x0f,0x10,0x43,0x08,  0xf2,0x0f,0x58,0x46,0x08,  0xf2,0x0f,0x11,0x46,0x08,
        0xf2,0x0f,0x10,0x43,0x10,  0xf2,0x0f,0x58,0x46,0x10,  0xf2,0x0f,0x11,0x46,0x10
    };
    return !std::memcmp(p,seq,sizeof(seq));
}
}
