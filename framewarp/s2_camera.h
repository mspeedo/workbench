#pragma once
#include <atomic>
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
inline std::atomic<unsigned> state{Idle};
inline std::atomic<bool> armed{false};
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
