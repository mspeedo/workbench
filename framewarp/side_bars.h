#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace r2w {
// Same screen-edge budgets used by game_view. Never drive width from
// instantaneous mouse speed, individual FG slots or the most recent warp.
constexpr float wide_turn_budget = .045f;
constexpr float normal_turn_budget = .025f;

inline uint32_t side_bar_width(int mode,int pixels,uint32_t w,uint32_t h,
                              float vfov,float max_turn,bool wide) {
    if (!w || !h || (mode!=1 && mode!=2)) return 0;
    const uint32_t cap=w/4;
    if (mode==1) return std::min(cap,uint32_t(std::max(0,pixels)));
    const double y=std::tan((vfov>.05f && vfov<3.f ? double(vfov) : 1.0471975512)*.5);
    const double x=y*double(w)/double(h);
    const auto limit=[](double t) { return 2*t/(1+t*t); };
    // Fresh uses an ellipse, so the larger semi-axis bounds the total
    // angular displacement. Also allow both axes of the regular FG box.
    const double a=limit(x), b=limit(y);
    const double angle=std::isfinite(max_turn) ? std::max(0.,double(max_turn)) : .35;
    const double regular=std::hypot(std::min(angle,normal_turn_budget*a),
                                    std::min(angle,normal_turn_budget*b));
    const double theta=wide ? std::max(regular,std::min(angle,wide_turn_budget*std::max(a,b))) : regular;
    if (theta<=0) return 0;
    // The corner ray (x-d,y,1) must be at least theta away from
    // the side plane. Solve d = sin(theta)*sqrt(1+x*x)*length(ray).
    const double q=std::sin(theta)*std::sqrt(1+x*x);
    if (q>=1.) return cap;
    const double d=q*(1+x*x+y*y)/(std::sqrt(x*x+(1-q*q)*(1+y*y))+x*q);
    const double px=double(w)*d/(2*x);
    // Two pixels for the filter footprint, rounded up to eight-pixel steps.
    return uint32_t(std::min(double(cap),8*std::ceil((px+2)/8)));
}

// Compare with the automatic envelope once per picture, outside the
// late mouse sample. A manual strip cannot protect the top or bottom.
inline bool bars_cover_wide_yaw(int mode,int pixels,uint32_t w,uint32_t h,
                                float vfov,float angle) {
    if (mode!=2 && (mode!=1 || pixels<=0)) return false;
    const auto needed=side_bar_width(2,0,w,h,vfov,angle,true);
    return needed>0 && (mode==2 || side_bar_width(mode,pixels,w,h,vfov,angle,true)>=needed);
}
}
