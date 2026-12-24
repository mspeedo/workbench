#pragma once
#include "fresh_mouse.h"
#include "side_bars.h"

namespace r2w {
// Each refresh is absolute relative to the captured picture. Repeats never
// accumulate the prior warp, including when a source is skipped.
inline bool hybrid_rotation(const FreshMouse& ref, int64_t now, int64_t hz,
                            int64_t x, int64_t y, float sx, float sy,
                            float vfov, float aspect, float limit,
                            bool blur, bool bars, float& yaw, float& pitch) {
    float a=0,b=0;
    if (!(vfov>.05f && vfov<3.f && aspect>0.f && limit>0.f) ||
        !std::isfinite(aspect) || !std::isfinite(limit) ||
        !fresh_rotation(ref,now,hz,x,y,sx,sy,a,b)) return false;
    const float ty=std::tan(vfov*.5f), tx=ty*aspect;
    const auto bound=[&](float t,bool wide) {
        return std::min(limit,(wide?wide_turn_budget:normal_turn_budget)*2.f*t/(1.f+t*t));
    };
    const float ax=bound(tx,blur||bars), ay=bound(ty,blur);
    if(!(ax>0 && ay>0))return false;
    soft_limit_2d(a,b,ax,ay,.80f);
    if(!std::isfinite(a) || !std::isfinite(b))return false;
    yaw=a; pitch=b;
    return true;
}
}
