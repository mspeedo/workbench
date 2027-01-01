#pragma once
#include "../fresh_mouse.h"
#include "../fg_lead.h"
#include "weapon.h"
#include "calibrate.h"
#include "adapters.h"
#include "prediction.h"
#include "embedded.h"
#include "rig.h"
#include <type_traits>
#include <cstring>

namespace fw_engine {
using namespace r2w;
static_assert(sizeof(void*) == 8 && std::is_trivially_copyable_v<FWApi>);
static_assert(sizeof(FWFreshMouse)==64 && sizeof(FWPanSample)==152 && sizeof(FWBurstPacer)==56);

inline int64_t horizon(int64_t span, float reach, int64_t start, int64_t now) {
    if (span <= 0 || reach >= 1.0f || start <= 0) return now;
    const int64_t limit = start + span;
    if (now <= limit) return now;
    return limit + int64_t(double(now - limit) * double(std::max(reach, 0.0f)));
}

inline float turn_scale(float reach, float vfov, float aspect, float yaw, float pitch) {
    const float budget = 0.072f / std::max(1.0f - std::max(reach, 0.0f), 1e-3f);
    const float ty = std::tan(vfov * 0.5f), tx = ty * aspect;
    const auto limit = [&](float t) { return budget * 2.0f * t / (1.0f + t * t); };
    return 1.0f / std::max({1.0f, std::fabs(yaw) / limit(tx), std::fabs(pitch) / limit(ty)});
}

inline int32_t smooth(PanSample* out, const PanSample* old, uint32_t cont, uint32_t first,
                      int64_t now, int64_t interval, int64_t hz, uint32_t place, uint32_t size,
                      double packet, int32_t delay, const FreshMouse* m, float sx, float sy) {
    auto& p = *out;
    if (!aim_clock_step(p,*old,cont,now,interval,hz,place,size,packet,delay)) return 0;
    if ((cont && first) || (!cont && place == 0)) {
        p.step_x = p.remaining_yaw / (size - 1);
        p.step_y = p.remaining_pitch / (size - 1);
    } else if (cont) {
        p.step_x = old->remaining_yaw - p.remaining_yaw;
        p.step_y = old->remaining_pitch - p.remaining_pitch;
    }
    reconcile_marker_bias(p,*old,cont,first,m->x,m->y,m->group_yaw,m->group_pitch,
                          m->has_group_delta,sx,sy,size,m->max_bias_y);
    return 1;
}

inline FWApi make_api(const char* commit) {
    FWApi a{FW_ABI,sizeof(FWApi),sizeof(FreshMouse),sizeof(PanSample),sizeof(BurstPacer),1};
    std::memcpy(a.commit,commit,std::min(std::strlen(commit),sizeof(a.commit)-1));
    a.rig=rig_rules();
    a.adapter=adapter;
    a.predict=predict;
    a.resources=select_resources;
    a.sight_body=sight_body;
    a.pack_body=pack_body;
    a.identify=identify;
    a.step=step;
    a.weapon = cp::bounds;
    a.hud = [](uint32_t scope,float coverage,float maximum)->uint32_t {
        return scope || coverage <= maximum;
    };
    a.blit = [](uint32_t w,uint32_t h,float edge,float coverage,uint32_t limited,float* strength,uint32_t* pixels) {
        *strength=std::clamp(edge,0.f,2.f);
        *pixels=limited ? uint32_t(w*h*std::clamp(coverage,0.f,1.f)) : 0xFFFFFFFFu;
    };
    a.overrun_ms = [](int64_t flush,int64_t deadline,int64_t hz) {
        return deadline && hz>0 ? double(flush-deadline)*1000.0/double(hz) : -99999.;
    };
    a.lead = fg_lead_ticks;
    a.horizon = horizon;
    a.turn_scale = turn_scale;
    a.smooth = smooth;
    a.pace = [](BurstPacer* p,uint32_t i,uint32_t pos,uint32_t n,int64_t t,int64_t dt,int64_t hz){
        return burst_pace_deadline(*p,i,pos,n,t,dt,hz);
    };
    a.rotate = [](const FreshMouse* m,int64_t t,int64_t hz,int64_t x,int64_t y,float sx,float sy,float* a,float* b)->int32_t {
        return fresh_rotation(*m,t,hz,x,y,sx,sy,*a,*b);
    };
    a.interpolate = [](const FreshMouse* m,int64_t t,int64_t hz,double x,double y,float sx,float sy,float* a,float* b)->int32_t {
        return fresh_rotation_f(*m,t,hz,x,y,sx,sy,*a,*b);
    };
    a.limit = [](float* a,float* b,float x,float y,float k){ soft_limit_2d(*a,*b,x,y,k); };
    return a;
}
}
