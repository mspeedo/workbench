#pragma once
#include "../braking.h"
#include "../cp_engine_math.h"
namespace r2w::s2ahead {
constexpr double rad=0.017453292519943295;
struct Lead { double yaw=0,pitch=0; }; // radians, +right/+up
struct Forecast {
    double reach,sx,sy,max_corr_yaw;
    Lead predict(double share,double pitch,double dx,double dy,double vx,double vy,double confidence=1.0) const {
        Lead p;
        if (!(share>0 && share<=1.5) || std::abs(dx)>500 || std::abs(dy)>500 ||
            !std::isfinite(vx) || !std::isfinite(vy) || std::abs(pitch)>79) return p;
        cp_math::compute_draw_ahead_lead(share,reach,dx*std::min(1.0,share),dy*std::min(1.0,share),
            vx,vy,sx,sy,0,0,pitch*rad,p.yaw,p.pitch);
        const double magnitude=std::hypot(p.yaw,p.pitch);
        if (!std::isfinite(magnitude)) return {};
        double cap=15*rad;
        if (max_corr_yaw>0 && std::isfinite(max_corr_yaw)) {
            const double c=std::clamp(confidence,0.0,1.0);
            cap=std::min(cap,max_corr_yaw*(1.0+3.5*c));
        }
        if (magnitude>cap) { p.yaw*=cap/magnitude; p.pitch*=cap/magnitude; }
        const double max_up=(84.0-pitch)*rad, max_dn=(-84.0-pitch)*rad;
        p.pitch=std::clamp(p.pitch,max_dn,max_up);
        return p;
    }
};
// Adaptive velocity & prediction confidence from two adjacent short windows and packet age.
// Preserves full velocity on constant-speed turns; drops rapidly on stops, deceleration, and reversals.
inline double adaptive_velocity(double d_recent,double d_prev,double short_sec,
                                double age_sec,double pkt_sec,double& confidence,bool braking_enabled=false) {
    confidence=0.0;
    if (!(short_sec>0.0) || !std::isfinite(d_recent) || !std::isfinite(d_prev) ||
        !std::isfinite(age_sec) || age_sec<0.0) return 0.0;
    const double pkt=std::clamp(pkt_sec>0.0 ? pkt_sec : 0.001,0.0005,0.008);
    // Allow a packet interval plus scheduling jitter. A slow mouse should
    // not extrapolate for two more packet intervals after a missed sample.
    const double grace=pkt+std::min(0.5*pkt,0.0005);
    constexpr double decay_span=0.004;
    double age_conf=1.0;
    if (age_sec>grace) {
        age_conf=std::max(0.0,1.0-(age_sec-grace)/decay_span);
        if (age_conf<=0.0) return 0.0;
    }
    if (std::abs(d_recent+d_prev)<2.0 || std::abs(d_recent)<1.0) return 0.0;
    if (d_recent*d_prev<0.0 && std::abs(d_prev)>=1.0) return 0.0;
    const double v_recent=d_recent/short_sec;
    const double v_prev=d_prev/short_sec;
    double vel=0.5*(v_recent+v_prev);
    double motion_conf=1.0;
    const double ar=std::abs(v_recent), ap=std::abs(v_prev);
    if (ap>1e-6) {
        if (ar<ap) {
            vel=v_recent;
            motion_conf=std::clamp(ar/ap,0.0,1.0);
            // Keep the angular cap conservative, but let Axis::limit integrate
            // this slowdown once. Sparse packets and jitter keep the old estimate.
            const double prior=std::abs(d_prev);
            if (braking_enabled && pkt_sec>0 && pkt_sec<=short_sec &&
                braking::significant_loss(prior,prior-std::abs(d_recent))) {
                confidence=age_conf*motion_conf;
                return v_recent*age_conf;
            }
        } else if (ar>ap*1.5) {
            motion_conf=std::clamp(ap/ar+0.35,0.45,1.0);
        }
    } else {
        vel=v_recent;
        motion_conf=0.5;
    }
    confidence=age_conf*motion_conf;
    return vel*confidence;
}
}
