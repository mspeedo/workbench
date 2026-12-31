#pragma once
#include "s2_camera.h"
#include "cp_engine_math.h"
#include <limits>
#include "s2_frames.h"
#include <mutex>

namespace r2w::s2ahead {
constexpr double rad=0.017453292519943295;
// A confirmed N-picture MFG group (2x, 3x, 4x, 6x, etc.) can get the next Reflex
// marker one present early. Defer an unconfirmed adjacent token at its last slot.
constexpr bool finish_group(uint32_t old_id,uint32_t new_id,unsigned size,unsigned place,
                            bool reported,unsigned incoming_batch) {
    return reported && size>=2 && place+2==size && new_id==old_id+1 && !incoming_batch;
}
struct Lead { double yaw=0,pitch=0; }; // radians, +right/+up
struct Handoff {
    uintptr_t source=0;
    int64_t stamp=0;
    uint32_t token=0;
    s2cam::View raw{};
    Lead lead{};
    bool done=false, accepted=false;
    int64_t mx=0,my=0;
    bool held=false;
    double zoom_x=0,zoom_y=0;
    double next_pitch=0; // successful PVR injection for the next real view
    bool turned() const { return lead.yaw!=0 || lead.pitch!=0; }
    bool matches(double yaw,double pitch,double hfov) const {
        return std::abs(std::remainder(yaw-raw.yaw-lead.yaw/rad,360.0))<0.015 &&
            std::abs(pitch-raw.pitch-lead.pitch/rad)<0.015 && std::abs(hfov-raw.hfov)<0.25;
    }
};
// Learn zoom sensitivity from confirmed, unpredicted UE turns. Marker-to-marker
// counts span several frames to reduce noise from packet boundaries.
struct Gain {
    double samples[11]{}, value=0;
    unsigned n=0;
    void add(double turn,double counts,double minimum) {
        if (std::abs(counts)<minimum || std::abs(turn)>0.7) return;
        const double ratio=turn/counts;
        if (!(ratio>1e-6 && ratio<.02)) return;
        samples[n++%11]=ratio;
        if (n<5) return;
        double sorted[11];
        const unsigned count=std::min(n,11u);
        std::copy_n(samples,count,sorted);
        std::sort(sorted,sorted+count);
        const double mid=sorted[count/2];
        unsigned agree=0;
        for (unsigned i=0;i<count;++i) agree+=std::abs(sorted[i]-mid)<.09*mid;
        if (agree*4>=count*3) value=value ? value+.15*(mid-value) : mid;
    }
};
inline float corrected(float original,double radians) {
    const double measured=radians/rad;
    return measured>0 && std::abs(measured-std::abs(original))<.45*std::abs(original)
        ? std::copysign(float(measured),original) : original;
}
struct Tracker {
    Handoff entries[16]{};
    uintptr_t source=0;
    uint32_t last=0;
    unsigned streak=0, turns=0, misses=0;
    int64_t active=0, last_pose=0;
    double max_corr_pitch=0;
    // Look up by source marker, never by presenter slot or PVR invocation count.
    double rendered_pitch(uintptr_t id,uint32_t token,int64_t now,int64_t hz) const {
        const auto& prev=entries[(token-1)%16];
        return id && prev.source==id && prev.token==token-1 &&
            now>prev.stamp && now-prev.stamp<hz/10 ? prev.next_pitch : 0.;
    }
    double reach=0, sx=0, sy=0, max_corr_yaw=0;
    s2cam::View previous{};
    Gain zx{},zy{};
    double widest=0, zoom=0;
    bool held(const Handoff& h) const {
        const auto& p=entries[last%16];
        return streak && h.source==source && h.token==last+1 && p.accepted &&
            std::abs(h.raw.hfov-previous.hfov)<.1 &&
            std::abs(std::remainder(h.raw.yaw-previous.yaw,360.0))<.00001 &&
            std::abs(h.raw.pitch-previous.pitch)<.00001 &&
            (p.held || std::abs(double(h.mx)-double(p.mx))+std::abs(double(h.my)-double(p.my))>=3);
    }
    void calibrate(Handoff& h) {
        const double f=h.raw.hfov;
        widest=std::max(widest,f);
        if (widest-f<2 || streak<4 || h.held) return;
        if (std::abs(zoom-f)>.3) { zoom=f; zx={}; zy={}; }
        const auto& start=entries[(h.token-3)%16];
        if (start.accepted && start.token==h.token-3 && !start.held &&
            !entries[(h.token-1)%16].held && !entries[(h.token-2)%16].held) {
            zx.add(std::remainder(h.raw.yaw-start.raw.yaw,360.0)*rad,double(h.mx)-double(start.mx),42);
            zy.add((h.raw.pitch-start.raw.pitch)*rad,double(start.my)-double(h.my),16);
        }
        h.zoom_x=zx.value; h.zoom_y=zy.value;
    }
    void presented(int64_t now,double elapsed,double x,double y,double corr_yaw_rad=0,double corr_pitch_rad=0) {
        if (elapsed>=0.001 && elapsed<=0.060 && std::isfinite(x) && std::isfinite(y)) {
            if (!reach) reach=elapsed;
            else if (elapsed<=1.8*reach) reach+=0.15*(elapsed-reach);
            sx=x; sy=y; active=now;
            if (corr_yaw_rad>0 && std::isfinite(corr_yaw_rad)) max_corr_yaw=corr_yaw_rad;
            max_corr_pitch=std::isfinite(corr_pitch_rad) && corr_pitch_rad>0 ? corr_pitch_rad : 0;
        }
    }
    bool can_predict(int64_t now,int64_t hz,double pitch) const {
        const auto& p=entries[last%16];
        return hz && active && last_pose && now>=active && now-active<=hz/10 &&
            now>=last_pose && now-last_pose<=hz/10 && streak>=3 && !p.held &&
            std::abs(pitch)<=79 && std::abs(previous.roll)<=5;
    }
    bool eligible(const Handoff& h,int64_t hz) const {
        const auto& v=h.raw;
        if (h.held || !hz || !active || !last_pose || h.stamp<active || h.stamp-active>hz/10 ||
            h.stamp<last_pose || h.stamp-last_pose>hz/10 || streak<3 || source!=h.source ||
            uint32_t(h.token-last)>3 || h.token==last || std::abs(v.pitch)>79 ||
            std::abs(v.roll)>5 || std::abs(v.hfov-previous.hfov)>0.1 ||
            std::abs(std::remainder(v.yaw-previous.yaw,360.0))>25 ||
            std::abs(v.pitch-previous.pitch)>20) return false;
        for (int i=0;i<3;++i) if (std::abs(v.xyz[i]-previous.xyz[i])>300) return false;
        return true;
    }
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
    // Pitch arrives one source view later. Account for that during handoff,
    // without adding a full frame of travel to a steady pan. Bound the
    // injected turn by the vertical correction budget even at full confidence.
    double predict_pitch(int strength,double pitch,double vy) const {
        if (strength<=0 || !(max_corr_pitch>0) || !std::isfinite(vy) ||
            !std::isfinite(pitch) || std::abs(pitch)>79) return 0;
        double unused=0, angle=0;
        cp_math::compute_draw_ahead_lead(std::min(strength,150)*.01,reach,
            0,0,0,vy,0,sy,0,0,pitch*rad,unused,angle);
        return std::clamp(angle,-max_corr_pitch,max_corr_pitch);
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
            calibrate(h);
            source=h.source; last=token; last_pose=h.stamp; previous=h.raw;
        }
        return &h;
    }
};
// Adaptive velocity & prediction confidence from two adjacent short windows and packet age.
// Preserves full velocity on constant-speed turns; drops rapidly on stops, deceleration, and reversals.
inline double adaptive_velocity(double d_recent,double d_prev,double short_sec,
                                double age_sec,double pkt_sec,double& confidence) {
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
struct PvrPending {
    uintptr_t pcm=0;
    uint32_t token=0;
    int64_t stamp=0;
    double orig_angle=0.0, pred_angle=0.0;
    Lead lead{};
    Lead applied{};
    bool has_applied=false;

    // Separate pending owner per axis. Only one component is populated.
    double delta() const { return applied.pitch!=0 ? applied.pitch : applied.yaw; }
    // Plan safe restoration of one component before original_pvr runs.
    // Returns true if restored_angle should be written; sets clear_pending when pending
    // state should be cleared. Preserves pending state across unrelated camera manager calls.
    bool plan_restore(uintptr_t id,int64_t now,int64_t hz,double incoming_angle,
                      double& restored_angle,bool& clear_pending) const {
        restored_angle=incoming_angle;
        clear_pending=false;
        if (!has_applied || delta()==0.0) {
            clear_pending=true;
            return false;
        }
        const bool stale=!hz || now<stamp || (now-stamp)>hz/2;
        if (id!=pcm) {
            if (stale) clear_pending=true;
            return false;
        }
        if (!std::isfinite(incoming_angle)) {
            clear_pending=true;
            return false;
        }
        const double drift=std::abs(std::remainder(incoming_angle-pred_angle,360.0));
        // A small prediction can put BOTH the original and the predicted
        // angles inside the recoil tolerance. Only undo the nearer prediction.
        const double original_drift=std::abs(std::remainder(incoming_angle-orig_angle,360.0));
        const double tol=stale ? 0.05 : 2.0;
        clear_pending=true;
        if (drift<=tol && drift<original_drift) {
            restored_angle=incoming_angle-delta()/rad;
            return true;
        }
        return false;
    }

    // Called with guard held. A rejected reset must never re-enter the
    // sub-2ms repeat path. A transient access failure keeps the owner intact.
    template<class Read, class Write>
    bool restore(uintptr_t id,int64_t now,int64_t hz,Read read,Write write) {
        if (!has_applied) return true;
        double incoming=0, restored=0;
        if (id==pcm && (!read(incoming) || !std::isfinite(incoming))) {
            if (!hz || now<stamp || (now-stamp)>hz/2) *this={};
            return false;
        }
        bool clear=false;
        if (plan_restore(id,now,hz,incoming,restored,clear)) {
            if (!write(restored)) {
                if (!hz || now<stamp || (now-stamp)>hz/2) *this={};
                return false;
            }
            applied={};
            has_applied=false;
            return true;
        }
        if (clear) *this={};
        return false;
    }
};
inline std::atomic<int> percent{0};
inline std::atomic<uint64_t> marker{0};
inline s2frames::Owners render_frames;
inline std::atomic<int64_t> drain{0};
inline std::atomic<bool> pvr_has_applied{false};
inline std::atomic<bool> force_z_up{false};
inline std::atomic<uint32_t> observed_token{0};
inline std::mutex guard;
inline Tracker tracker;
inline PvrPending pvr, pitch_pvr;
inline std::atomic<int> pitch_strength{0};
inline int64_t observed_pitch_stamp=0;
inline double take_pitch(int64_t now,int64_t hz) {
    if (pitch_pvr.stamp==observed_pitch_stamp) return 0;
    observed_pitch_stamp=pitch_pvr.stamp;
    return pitch_pvr.has_applied && now>=pitch_pvr.stamp && now-pitch_pvr.stamp<hz/10
        ? pitch_pvr.applied.pitch : 0.;
}
inline void configure(int value,int64_t now,int64_t hz) {
    if (value==percent.load(std::memory_order_relaxed)) return;
    std::lock_guard<std::mutex> l(guard);
    tracker.active=0; tracker.streak=0; tracker.reach=0; tracker.max_corr_yaw=0;
    tracker.max_corr_pitch=0;
    for (auto& h:tracker.entries) h.next_pitch=0;
    pitch_pvr.lead={};
    observed_pitch_stamp=pitch_pvr.stamp;
    pvr.lead={}; // preserve applied until the owner returns, but never replay across toggles
    observed_token.store(0,std::memory_order_relaxed);
    if (!value) drain.store(now+hz/8); // still compensate frames already handed to UE
    percent.store(value);
}
}
