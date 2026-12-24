#pragma once
#include "fresh_mouse.h"
#include "side_bars.h"

namespace r2w {
// Presenter-local. Follow source time slowly so the staircase of MFG pose
// timestamps doesn't turn into a staircase of display orientations.
struct HybridClock {
    int64_t last=0, pose=0, aim=0;
    double period=0;
    float fov=0, bx=0, by=0, mix=0;
    bool advance(int64_t now,int64_t stamp,int64_t hz,float vfov) {
        if (stamp<=0 || now<stamp || hz<=0 || now-stamp>hz/10 ||
            !(vfov>.05f && vfov<3.f)) {
            *this={};
            return false;
        }
        const int64_t dt=now-last;
        if(!last || dt<=0 || dt>hz*30/1000 || stamp<pose ||
           stamp-pose>hz/20 || std::abs(vfov-fov)>.2f) {
            *this={};
            aim=stamp;
        } else {
            period=period ? period+.06*(dt-period) : double(dt);
            const double step=.85*period+.15*dt;
            const double error=double(stamp-aim)-step;
            aim+=int64_t(step+std::clamp(.035*error,-.12*step,.12*step)+.5);
            // Bound extrapolation during a held picture.
            aim=std::min({aim,now,stamp+hz/50});
            if(stamp-aim>hz/50) {aim=stamp; bx=by=0;}
            mix=float(step/(step+.004*hz));
        }
        last=now; pose=stamp; fov=vfov;
        return true;
    }

    bool compose(float aspect,float limit,bool blur,bool bars,bool fresh,
                 float rawYaw,float rawPitch,float& yaw,float& pitch) {
        if(!(aspect>0 && limit>0) || !std::isfinite(aspect) || !std::isfinite(limit) ||
           !std::isfinite(yaw) || !std::isfinite(pitch))return false;
        const float ty=std::tan(fov*.5f), tx=ty*aspect;
        const auto bound=[&](float t,bool wide) {
            return std::min(limit,(wide?wide_turn_budget:normal_turn_budget)*2.f*t/(1.f+t*t));
        };
        const float ax=bound(tx,blur||bars), ay=bound(ty,blur);
        if(!(ax>0 && ay>0))return false;
        // Filter only the additional mouse lead, never the source-relative
        // rotation itself. A lost marker fades the lead without a hard reset.
        float x=fresh?rawYaw-yaw:0, y=fresh?rawPitch-pitch:0;
        soft_limit_2d(x,y,.30f*ax,.30f*ay);
        bx+=mix*(x-bx); by+=mix*(y-by);
        yaw+=bx; pitch+=by;
        soft_limit_2d(yaw,pitch,ax,ay);
        return true;
    }
};
}
