#pragma once
#include <cstdint>
#include <cmath>
#include <algorithm>

namespace r2w {
struct FreshMouse {
    int64_t marker = 0, x = 0, y = 0;
    float to_marker_yaw = 0, to_marker_pitch = 0;
    float group_yaw = 0, group_pitch = 0;
    bool has_group_delta = false;
};
inline bool fresh_marker_valid(int64_t marker, int64_t camera, int64_t now, int64_t hz) {
    return marker > 0 && marker == camera && now >= marker && now-marker <= hz/10;
}
// The first term brings the interpolated picture up to the rendered camera.
// The second term contains only input which that camera has not consumed.
inline bool fresh_rotation(const FreshMouse& ref, int64_t now, int64_t hz,
                           int64_t x, int64_t y, float sx, float sy,
                           float& yaw, float& pitch) {
    if (!fresh_marker_valid(ref.marker,ref.marker,now,hz)) return false;
    const float dx = float(double(x)-double(ref.x))*sx;
    const float dy = float(double(y)-double(ref.y))*sy;
    const float a = ref.to_marker_yaw+dx, b = ref.to_marker_pitch+dy;
    if (!std::isfinite(a) || !std::isfinite(b)) return false;
    yaw = a;
    pitch = b;
    return true;
}

// Same as fresh_rotation, accepting sub-count floating-point mouse samples
// interpolated at a virtual aim timestamp to avoid integer-count quantization.
inline bool fresh_rotation_f(const FreshMouse& ref, int64_t now, int64_t hz,
                             double x, double y, float sx, float sy,
                             float& yaw, float& pitch) {
    if (!fresh_marker_valid(ref.marker,ref.marker,now,hz)) return false;
    const float dx = float((x-double(ref.x))*double(sx));
    const float dy = float((y-double(ref.y))*double(sy));
    const float a = ref.to_marker_yaw+dx, b = ref.to_marker_pitch+dy;
    if (!std::isfinite(a) || !std::isfinite(b)) return false;
    yaw = a;
    pitch = b;
    return true;
}

// In a steady turn the picture camera already advances evenly. Stabilize
// only its angular correction, never the whole camera or the raw event stream.

struct MouseAnchor {
    float raw=0, offset=0;
    int64_t moved=0;
};

// Across a marker change the new base plus the change in raw warp
// should equal the actual new counts. Keep a bounded difference until
// the game catches up rather than paying it back inside an FG burst.
inline float anchor_turn(MouseAnchor& current,const MouseAnchor& previous,
                         int64_t now,int64_t hz,float step,float newest,
                         float ms,float scale,bool first) {
    const float count=std::fabs(scale);
    current.moved=newest!=0 ? now : previous.moved;
    const float error=first ? step+current.raw-previous.raw-newest : 0.f;
    const float cap=std::min(.00262f,2.1f*count);
    if (!(ms>0 && count>0 && std::isfinite(count) && current.moved>0 &&
          current.moved<=now && std::fabs(error)<=cap &&
          std::fabs(step)*8.f<3.5f*ms*count)) return current.raw;
    float offset=previous.offset-error;
    if (std::fabs(offset)>cap) return current.raw;
    const auto age=now-current.moved;
    if (age>hz*32/1000) {
        const float release=count*std::clamp(ms/30.f,.1f,.5f);
        offset-=std::clamp(offset,-release,release);
    }
    current.offset=offset;
    return current.raw+offset;
}
struct PanSample {
    int64_t time=0, x=0, y=0, marker=0;
    unsigned place=0;
    float remaining_yaw=0, remaining_pitch=0;
    float advance=0;
    float step_x=0, step_y=0;
    unsigned runs_x=0, runs_y=0;
    float share=0;
    MouseAnchor anchor_x, anchor_y;
    float prior_x=0, prior_y=0;
    bool trajectory=false;
    // Causal virtual aim clock and continuous marker-bias state.
    int64_t aim_time=0;
    double period_ema=0.0;
    double group_min_slack=0.0;
    double slack_pull=0.0;
    int64_t marker_x=0, marker_y=0;
    float bias_x=0.f, bias_y=0.f;
    bool clock_valid=false;
};

inline float pan_advance(const PanSample& before,const PanSample& sample,int64_t period) {
    if (!period || sample.time<before.time || sample.marker!=before.marker ||
        sample.place!=before.place+1) return 0.f;
    // Pictures can be submitted in a burst. Count how far the ideal display
    // slot is ahead of this sample, in picture intervals, within this group.
    const float elapsed=float(sample.time-before.time)/float(period);
    return std::max(0.f,std::min(float(sample.place),before.advance+1.f-elapsed));
}

inline float pan_axis(float raw,float last,float step,float advance,
                      float recent,float newest,float interval_ms) {
    // The correction is relative to each picture's own orientation.
    // Reject stationary axes, reversals, changes of direction and camera cuts.
    if (!(interval_ms>0 && step*recent>0 && step*newest>=0 &&
          std::isfinite(raw) && std::isfinite(last) && std::fabs(step)<.05f)) return raw;
    // A small correction can cross zero when the rendered camera catches
    // up. Its sign alone is not evidence that the mouse reversed.
    if (step*raw<=0 && (step*last<=0 || std::fabs(raw)>std::fabs(step))) return raw;
    const float ratio=(recent/step)*(interval_ms/8.f);
    if (!(ratio>.30f && ratio<2.8f)) return raw;
    const float sign=step>0 ? 1.f : -1.f;
    const float stride=std::fabs(step);
    // Keep the entire fresh input. Only fill the missing forward motion.
    // A reference reset must not reverse the displayed direction in a pan.
    const float budget=std::min(.012f,stride*std::min(advance,16.f/interval_ms));
    const float forward=sign*raw+budget;
    const float floor=sign*last-.75f*stride;
    return sign*std::max(forward,std::min(floor,sign*raw+.015f));
}


// Preserve individual mouse counts. At a marker hand-off the game's measured
// rotation can disagree with the helper by a count or two. Reconcile only
// this difference, never average the new movement with the previous movement.
inline bool matching_pan(float step,float prior) {
    return step*prior>0 && std::fabs(step-prior)<=.22f*std::fabs(prior);
}

inline float fine_aim_axis(float raw,float last,float step,float advance,
                           float recent,float newest,float ms,float sensitivity,bool pace=false) {
    const float count=std::fabs(sensitivity);
    if (!(count>0 && ms>0 && std::isfinite(count) && std::isfinite(step) &&
          std::isfinite(last) && std::isfinite(raw) && std::isfinite(newest))) return raw;
    const float pan=pan_axis(raw,last,step,advance,recent,newest,ms);
    const float rate=std::fabs(step)*8.f/(ms*count);
    // Fade prediction in by camera speed, not by whether a single mouse
    // packet happened to arrive in the last eight milliseconds.
    float weight=std::clamp((rate-1.25f)/2.25f,0.f,1.f);
    weight*=weight*(3.f-2.f*weight);
    const bool reversing=step*newest<0 || (newest!=0 && newest*last<0);
    if (reversing) weight=0;
    // A burst can accumulate several slots of prediction. When a packet
    // misses the recent window or a new marker resets advance, abruptly
    // discarding this lead can move even a steadily turning scene backwards.
    // Bound the change of correction relative to the picture's own motion.
    // Leave starts, reversals, accelerations and large discontinuities live.
    float paced=pan;
    if (pace && weight>0 && step*last>0 && step*recent>=0 && std::fabs(step)<.05f) {
        const float stride=std::fabs(step);
        const float sign=step>0 ? 1.f : -1.f;
        const float expected=stride*8.f/ms;
        const float burst=std::max(0.f,std::fabs(recent)-1.6f*expected-count);
        const float change=(pan-last)*sign;
        if (std::fabs(change)<=std::min(.015f,4.f*stride+count)) {
            const float release=recent==0 ? stride : .20f*stride;
            paced=last+sign*std::clamp(change,-release,.20f*stride+burst);
        }
    }
    if (weight>=1.f) return paced;
    const float carried=last-step+newest;
    const float mismatch=carried-raw;
    // Do not carry tracking errors across camera discontinuities.
    if (std::fabs(mismatch)>std::min(.015f,12.f*count)) return raw;
    const float fraction=std::clamp(ms/30.f,.08f,.50f);
    const float limit=count*std::clamp(ms/32.f,.10f,.40f);
    float adjust=std::clamp(-mismatch*fraction,-limit,limit);
    // A real reversal starts on the first opposite count.
    if (newest*adjust<0) adjust=0;
    const float fine=carried+adjust;
    return fine+weight*(paced-fine);
}

// A long gap followed by several quick submissions indicates an FG burst.
// Estimate how many picture intervals of input arrived together. Keep the
// estimate for the group so a later short gap cannot consume the remainder.
inline float burst_share(const PanSample& prev,const PanSample& cur,int64_t period,unsigned size) {
    if (size<2 || period<=0 || cur.time<prev.time) return 0.f;
    if (cur.place==0)
        return std::clamp((float(cur.time-prev.time)/float(period)-1.f)/float(size-1),0.f,1.f);
    return std::max(prev.share,std::min(1.f,cur.advance/float(cur.place)));
}

// Pace the change in bounded camera lead as one vector. A single axis
// crossing zero during a circle is not a reversal of the whole turn.
inline bool pace_turn_2d(float& yaw,float& pitch,float lx,float ly,float sx,float sy,
                         float count,float share,unsigned size) {
    if (!(share>=.60f && share<=1.f && size>=2 && size<=6 && count>0 &&
          std::isfinite(count))) return false;
    float dx=yaw-lx, dy=pitch-ly;
    const float speed=std::hypot(sx,sy), error=std::hypot(dx,dy);
    if (!std::isfinite(speed) || !std::isfinite(error)) return false;
    // Leave the smallest stationary inputs to the existing fine aim path.
    if (speed<.01f*count && error<=2.f*count) return false;
    float gain=.12f+.08f*std::clamp((speed-.0012f)/.004f,0.f,1.f);
    const float forward=yaw*sx+pitch*sy;
    if (forward<0 || yaw*lx+pitch*ly<0) gain=.25f;
    // Keep a comparable time constant across different FG multipliers.
    if (size!=4) gain=1.f-std::pow(1.f-gain,4.f/float(size));
    dx*=gain; dy*=gain;
    if (speed>1.e-8f && forward>=0) {
        const float projection=(dx*sx+dy*sy)/(speed*speed);
        const float restore=std::max(0.f,-.6f-projection);
        dx+=restore*sx; dy+=restore*sy;
    }
    yaw=lx+dx; pitch=ly+dy;
    return true;
}

inline float slow_turn(float fallback,float raw,float last,float step,unsigned remaining,
                       float recent,float newest,float ms,float scale,float share) {
    const float count=std::fabs(scale), stride=std::fabs(step);
    if (!remaining || !(ms>0 && count>0 && share>.25f && std::isfinite(raw) &&
        std::isfinite(last) && std::isfinite(step))) return fallback;
    // Strongly grouped submissions: the 8 ms activity window can expire
    // halfway through a group. Never switch prediction on/off within that
    // group based on packet age or speed. Pace corrections to the camera lead.
    if (share>=.60f && std::isfinite(newest) && std::isfinite(share)) {
        const float available=step+raw-last;
        const float dead=.01f*count;
        if (std::fabs(available)>.05f || stride>.025f) return raw;
        // An opposite packet or initial movement must take effect now.
        // Small disagreements between camera and input settle gradually.
        const float settle=.16f*count;
        if (stride<dead && newest*available>=0 && recent*available>0 && std::fabs(available)<=2.f*count)
            return last-step+available/(1.f+float(remaining-1)*share*.85f);
        if (stride<dead || step*newest<0 || step*last < -dead*stride) {
            if (std::fabs(available-newest)>std::min(.015f,12.f*count)) return raw;
            float correction=std::clamp(available-newest,-settle,settle);
            if (newest*correction<0) correction=0;
            return last-step+newest+correction;
        }
        // Raw includes the turn already scheduled in the rest of the
        // group. Track only the lead beyond that endpoint. Changing the
        // lead by at most 30% of a stride preserves forward motion.
        const float lead=raw-step*float(remaining-1);
        if (std::fabs(lead)<.25f*count && newest==0) {
            // Release the lead when the game catches up. Never pull back
            // against the camera to force convergence at the last slot.
            return last+std::clamp((lead-last)/float(remaining),-.60f*stride,.60f*stride);
        }
        const float limit=.30f*stride;
        return last+std::clamp(.12f*(lead-last),-limit,limit);
    }
    const float rate=stride*8.f/(ms*count);
    if (rate>=3.5f || std::fabs(recent)>(rate*1.6f+1.f)*count) return fallback;
    // Work in displayed coordinates. The picture contributes step even
    // when the warp offset is unchanged. Only share unconsumed motion.
    const float available=step+raw-last;
    if (step*newest<0 || step*recent<0 || available*newest<0 ||
        available*recent<0 || available*step<0 ||
        std::fabs(available)>std::min(.025f,2.f*stride*remaining+2.f*count)) return fallback;
    if (step==0 && recent==0 && newest==0) return fallback;
    // Apply part immediately and leave a positive part for every later slot.
    // Give the first slot a modest lead even in a full burst. No lookahead past aim.
    const float slots=1.f+float(remaining-1)*share*.85f;
    return last-step+available/slots;
}
inline bool recent_fine_motion(int64_t event,int64_t now,int64_t hz) {
    return event>0 && event<=now && now-event<hz*150/1000;
}

struct FreshHistory {
    uint64_t frame = 0;
    int64_t stamp = 0;
    unsigned size = 0;
    float yaw = 0, pitch = 0, fov = 0;
    PanSample pan;
};
// Follow the bounded lead while carrying velocity in final camera space.
// For constant camera speed and target, both error poles are at decay.
// This avoids ringing without queuing an extra picture.
inline bool pace_trajectory(float& yaw,float& pitch,const FreshHistory& previous,
                            float sx,float sy,PanSample& current,unsigned size) {
    if (size<2 || size>6 || !std::isfinite(sx) || !std::isfinite(sy)) return false;
    const auto& prev=previous.pan;
    const float decay=size==4 ? .69f : std::pow(.69f,4.f/float(size));
    const float follow=(1.f-decay)*(1.f-decay);
    const auto axis=[&](float goal,float last,float step,float prior_step,float prior_offset) {
        const float velocity=prev.trajectory ? prior_step+last-prior_offset : step;
        return last+follow*(goal-last)+decay*decay*(velocity-step);
    };
    float x=axis(yaw,previous.yaw,sx,prev.step_x,prev.prior_x);
    float y=axis(pitch,previous.pitch,sy,prev.step_y,prev.prior_y);
    if (!std::isfinite(x) || !std::isfinite(y)) return false;
    current.prior_x=previous.yaw;
    current.prior_y=previous.pitch;
    current.trajectory=true;
    yaw=x; pitch=y;
    return true;
}

inline void stabilize_fresh(const FreshHistory& prev, uint64_t frame, unsigned size,
                            int64_t now, int64_t hz, float fov, int strength,
                            float recent_x, float recent_y, float& yaw, float& pitch) {
    if (strength<=0 || !prev.stamp || frame!=prev.frame+1 || prev.size!=size ||
        now<prev.stamp || now-prev.stamp>hz/20 || std::fabs(fov-prev.fov)>.02f) return;
    // Never hold the previous direction through a reversal. With no recent
    // motion, let the camera catch up as it consumes the last mouse event.
    if (!(recent_x*prev.yaw+recent_y*prev.pitch>0) ||
        !(yaw*prev.yaw+pitch*prev.pitch>0)) return;
    const float dx=prev.yaw-yaw, dy=prev.pitch-pitch;
    const float distance=std::hypot(dx,dy);
    if (!(distance>0)) return;
    // Bound the deviation from the raw correction to the recent turn over
    // 8 ms, at most 0.45 degrees. Large flicks break out immediately.
    const float bound=std::min(.007854f,std::hypot(recent_x,recent_y));
    const float mix=std::min(.9f,strength*.01f)*std::min(1.f,bound/distance);
    yaw+=mix*dx;
    pitch+=mix*dy;
}

// Smooth C1 soft-knee compression: linear and exact up to knee*limit,
// smoothly approaching limit asymptotically without hard-wall velocity clipping.
inline float soft_clamp(float v, float limit, float knee = 0.80f) {
    if (!(limit > 0.f) || !std::isfinite(v)) return 0.f;
    const float k = knee * limit;
    const float a = std::fabs(v);
    if (a <= k) return v;
    const float span = limit - k;
    const float excess = a - k;
    const float mag = k + span * (excess / (excess + span));
    return v < 0.f ? -mag : mag;
}

// Radial C1 elliptical soft-knee limit in 2D: preserves exact turn direction
// on curved and diagonal pans without box-corner kinks or hard saturation walls.
inline void soft_limit_2d(float& yaw, float& pitch, float yaw_limit, float pitch_limit, float knee = 0.80f) {
    if (!(yaw_limit > 0.f && pitch_limit > 0.f) || !std::isfinite(yaw) || !std::isfinite(pitch)) {
        yaw = pitch = 0.f;
        return;
    }
    const float nx = yaw / yaw_limit, ny = pitch / pitch_limit;
    const float r = std::hypot(nx, ny);
    if (r <= knee || !(r > 0.f)) return;
    const float span = 1.f - knee;
    const float excess = r - knee;
    const float r_out = knee + span * (excess / (excess + span));
    const float s = r_out / r;
    yaw *= s;
    pitch *= s;
}

// Advance a causal virtual aim timestamp at the smoothed display picture cadence.
// Unifies burst-submitted, semi-burst, and evenly-paced (HFM) MFG without mode
// switches or IIR motion lag: the last picture of a group stays at live input
// while earlier burst pictures sample exact historical mouse at their display phase.
inline bool aim_clock_step(PanSample& cur, const PanSample& prev, bool continuous,
                           int64_t now, int64_t period, int64_t hz,
                           unsigned place, unsigned size, double pkt_period = 0.0) {
    if (size < 2 || size > 6 || place >= size || period <= 0 || hz <= 0 || now <= 0) return false;
    const double raw_p = double(period);
    if (!continuous || !prev.clock_valid || prev.period_ema <= 0.0) {
        cur.period_ema = raw_p;
        const int64_t lead_back = std::llround(double(size - 1 - place) * raw_p);
        cur.aim_time = now - lead_back;
        cur.group_min_slack = double(now - cur.aim_time);
        cur.slack_pull = 0.0;
        cur.clock_valid = true;
        return true;
    }
    const bool first = (place == 0);
    if (first) {
        const double rel = std::fabs(raw_p - prev.period_ema) / prev.period_ema;
        const double alpha = rel > 0.25 ? 0.50 : 0.15;
        cur.period_ema = prev.period_ema + alpha * (raw_p - prev.period_ema);
        // Keep enough causal cushion for normal submission jitter (~0.8 ms) and for
        // low-polling-rate mice (e.g. 125 Hz = 8 ms) so packet-edge interpolation stays bracketed.
        const double jitter_cushion = std::min(0.20 * cur.period_ema, double(hz) * 0.0008);
        const double pkt_cushion = pkt_period > 0.0 ? std::min(pkt_period, double(hz) * 0.010) : 0.0;
        const double cushion = std::max(jitter_cushion, pkt_cushion);
        if (prev.group_min_slack > cushion) {
            cur.slack_pull = std::min(0.05 * cur.period_ema,
                0.25 * (prev.group_min_slack - cushion) / double(size));
        } else {
            cur.slack_pull = 0.0;
        }
    } else {
        cur.period_ema = prev.period_ema;
        cur.slack_pull = prev.slack_pull;
    }
    int64_t candidate = prev.aim_time + std::llround(cur.period_ema + cur.slack_pull);
    const int64_t max_lag = std::max<int64_t>(std::llround(double(size) * cur.period_ema), hz * 40 / 1000);
    if (candidate < now - max_lag) candidate = now - max_lag;
    if (candidate > now) candidate = now;
    const double slack = double(now - candidate);
    cur.group_min_slack = first ? slack : std::min(prev.group_min_slack, slack);
    cur.aim_time = candidate;
    cur.clock_valid = true;
    return true;
}

// Reconcile marker-to-camera discrepancies across every real game frame boundary
// at all turning speeds. Soft-clamps without hard resets and bleeds gently toward 0.
inline void reconcile_marker_bias(PanSample& cur, const PanSample& prev, bool continuous,
                                  bool first, int64_t marker_x, int64_t marker_y,
                                  float group_yaw, float group_pitch, bool has_group_delta,
                                  float sx, float sy, unsigned size) {
    cur.marker_x = marker_x;
    cur.marker_y = marker_y;
    if (!continuous || !prev.clock_valid || size < 2 || size > 6 ||
        !std::isfinite(sx) || !std::isfinite(sy)) {
        cur.bias_x = 0.f;
        cur.bias_y = 0.f;
        return;
    }
    float bx = prev.bias_x, by = prev.bias_y;
    if (first && has_group_delta && prev.marker > 0 && prev.marker < cur.marker) {
        const auto update_axis = [](float bias, float cam_d, int64_t dcounts, float scale) {
            const float count = std::fabs(scale);
            if (!(count > 0.f) || !std::isfinite(cam_d)) return bias * 0.5f;
            const float mouse_d = float(double(dcounts) * double(scale));
            const float eps = cam_d - mouse_d;
            const float max_err = std::max(0.012f, 0.35f * std::fabs(cam_d) + 4.f * count);
            if (!std::isfinite(eps) || std::fabs(eps) > max_err) return bias * 0.5f;
            const float cap = std::min(0.015f, std::max(0.004f, 6.f * count));
            return soft_clamp(bias - eps, cap, 0.75f);
        };
        bx = update_axis(bx, group_yaw, marker_x - prev.marker_x, sx);
        by = update_axis(by, group_pitch, marker_y - prev.marker_y, sy);
    }
    const float decay = (size == 4) ? 0.94f : std::pow(0.94f, 4.f / float(size));
    cur.bias_x = bx * decay;
    cur.bias_y = by * decay;
}

// Software burst present pacer for unlocked MFG without Hardware Flip Metering:
// submits slot 0 immediately (zero added latency) and spaces slots 1..size-1 at
// 92% of the smoothed picture period so DXGI scans out every generated frame
// without FLIP_DISCARD drops while finishing well before the next game frame.
struct BurstPacer {
    int64_t group_start = 0;
    uint32_t group_index = 0;
    double period_ema = 0.0;
    bool active = false;
};

inline int64_t burst_pace_deadline(BurstPacer& p, uint32_t index, unsigned place, unsigned size,
                                   int64_t now, int64_t period, int64_t hz) {
    if (size < 2 || size > 6 || place >= size || period <= 0 || hz <= 0 || now <= 0) {
        p.active = false;
        return 0;
    }
    const double raw_p = double(period);
    if (place == 0 || !p.active || p.group_index != index) {
        p.group_start = now;
        p.group_index = index;
        if (p.period_ema <= 0.0) p.period_ema = raw_p;
        else {
            const double rel = std::fabs(raw_p - p.period_ema) / p.period_ema;
            p.period_ema += (rel > 0.25 ? 0.50 : 0.15) * (raw_p - p.period_ema);
        }
        p.active = true;
        return 0;
    }
    const double step = std::min(0.92 * p.period_ema, double(hz) * 0.012);
    const int64_t target = p.group_start + int64_t(std::llround(double(place) * step));
    const int64_t max_wait = std::min<int64_t>(int64_t(std::llround(step)), hz * 12 / 1000);
    if (target <= now) return 0;
    return std::min<int64_t>(target, now + max_wait);
}
}



