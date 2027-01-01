#pragma once
#include "abi.h"
#include "forecast.h"

namespace fw_engine {
// Read only the packet window the host has already sampled. Neither game
// pointers nor the previous PVR rotation (needed to undo lead) cross the ABI.
inline void predict(const FWCamera* input,FWLead* output) {
    const auto& c=*input;
    auto& p=*output;
    p.yaw=p.pitch=0;
    const bool s2=c.profile==FW_STALKER;
    if (!s2 && c.profile!=FW_CYBERPUNK) return;
    double v[2]{}, conf[2]{};
    for (unsigned i=0;i<2;++i) {
        if (!c.brake) { p.decel[i]=0; p.stamp[i]=0; }
        if (!c.sampled || (c.yaw_only && i) || !(c.window>0)) continue;
        const auto& w=c.samples[i];
        v[i]=s2 ? r2w::s2ahead::adaptive_velocity(w[0]-w[1],w[1]-w[2],c.window,c.age,c.period,conf[i],c.brake!=0)
                : (w[0]-w[1])/c.window;
        if (c.brake) {
            r2w::braking::Axis axis{p.decel[i],p.stamp[i]};
            v[i]=axis.limit(v[i],w,c.window,c.period,c.age,c.share*c.reach,c.scale[i],
                            c.correction[i],c.event_time,c.frequency,!s2);
            p.decel[i]=axis.brake;
            p.stamp[i]=axis.stamp;
        }
    }
    if (s2) {
        const r2w::s2ahead::Forecast model{c.reach,c.scale[0],c.scale[1],c.correction[0]};
        const auto turn=model.predict(c.share,c.pitch_deg,c.unread[0],c.unread[1],
                                      v[0],v[1],std::max(conf[0],conf[1]));
        p.yaw=turn.yaw;
        if (!c.yaw_only) p.pitch=turn.pitch;
    } else {
        r2w::cp_math::compute_draw_ahead_lead(c.share,c.reach,c.unread[0],c.unread[1],v[0],v[1],
            c.scale[0],c.scale[1],c.stick[0],c.stick[1],c.pitch_rad,p.yaw,p.pitch);
    }
}
}
