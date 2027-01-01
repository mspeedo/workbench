#pragma once
#include <algorithm>
#include <atomic>
#include <mutex>
#include <cmath>
#include "live/abi.h"
#include <cstdint>

namespace r2w {

using FreshMouse = FWFreshMouse;

inline bool fresh_marker_valid(int64_t marker, int64_t camera, int64_t now, int64_t hz) {
    return marker > 0 && marker == camera && now >= marker && now - marker <= hz / 10;
}

// Only change the cumulative Y origin. The latest input and aim clock stay live.
template<class Lookup>
inline void previous_pitch_reference(FreshMouse& ref, uint32_t index, int64_t previous,
                                     int64_t hz, Lookup lookup) {
    if (previous <= 0 || previous >= ref.marker || ref.marker - previous > hz / 10) return;
    int64_t x = 0, y = 0, stamp = 0;
    if (lookup(index - 1u, x, y, stamp) && stamp == previous) {
        ref.y = y;
        ref.pitch_marker = stamp;
    }
}

// The first term brings the interpolated picture up to the rendered camera.
// The second term contains only input which that camera has not consumed.
inline bool fresh_rotation(const FreshMouse& ref, int64_t now, int64_t hz,
                           int64_t x, int64_t y, float sx, float sy,
                           float& yaw, float& pitch) {
    if (!fresh_marker_valid(ref.marker, ref.marker, now, hz)) return false;
    const float dx = float(double(x) - double(ref.x)) * sx;
    const float dy = float(double(y) - double(ref.y)) * sy;
    const float a = ref.to_marker_yaw + dx, b = ref.to_marker_pitch + dy;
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
    if (!fresh_marker_valid(ref.marker, ref.marker, now, hz)) return false;
    const float dx = float((x - double(ref.x)) * double(sx));
    const float dy = float((y - double(ref.y)) * double(sy));
    const float a = ref.to_marker_yaw + dx, b = ref.to_marker_pitch + dy;
    if (!std::isfinite(a) || !std::isfinite(b)) return false;
    yaw = a;
    pitch = b;
    return true;
}

inline bool recent_fine_motion(int64_t event, int64_t now, int64_t hz) {
    return event > 0 && event <= now && now - event < hz * 150 / 1000;
}

// Settle before the 150 ms inactivity gate. Keep the first 60 ms
// untouched (including slow polling and the virtual aim history).
inline float idle_camera_share(int64_t event,int64_t now,int64_t hz) {
    if (hz<=0 || event<=0 || now<=event || now-event<=hz*60/1000) return 0.f;
    if (now-event>=hz*140/1000) return 1.f;
    const float t=float((double(now-event)/hz-.060)/.080);
    return t*t*(3.f-2.f*t);
}

using PanSample = FWPanSample;

inline bool same_yaw_reference(const PanSample& cur, const PanSample& prev, bool first) {
    if (!cur.yaw_marker || !prev.yaw_marker) return cur.yaw_marker == prev.yaw_marker;
    return cur.yaw_marker == (first ? prev.marker : prev.yaw_marker);
}

inline bool same_pitch_reference(const PanSample& cur, const PanSample& prev, bool first) {
    if (!cur.pitch_marker || !prev.pitch_marker) return cur.pitch_marker == prev.pitch_marker;
    return cur.pitch_marker == (first ? prev.marker : prev.pitch_marker);
}

// Blend the two bounded views of this same picture, including orbit and
// translation. Don't recursively damp the current mouse input.
template<class V> inline void handoff_to_camera(V& live,const V& regular,float share) {
    if (!(share>0.f) || !regular.valid || !live.valid) return;
    live.pan.released_x=(regular.yaw-live.yaw)*share;
    live.pan.released_y=(regular.pitch-live.pitch)*share;
    live.yaw+=live.pan.released_x;
    live.pitch+=live.pan.released_y;
    for (int i=0;i<3;++i) live.eye[i]+=(regular.eye[i]-live.eye[i])*share;
}

// If a packet interrupts the fade, preserve the part already released once.
// The usual bias reconciliation then decays it. No easing on new mouse deltas.
inline void resume_fresh_bias(PanSample& cur,const PanSample& prev,bool continuous,
                              float share,float max_y) {
    if (!continuous || share>0 || !prev.clock_valid ||
        (prev.released_x==0 && prev.released_y==0)) return;
    cur.bias_x=std::clamp(cur.bias_x+prev.released_x,-.015f,.015f);
    cur.bias_y=std::clamp(cur.bias_y+prev.released_y,-max_y,max_y);
}

struct FreshHistory {
    uint64_t frame = 0;
    int64_t stamp = 0;
    unsigned size = 0;
    float yaw = 0, pitch = 0, fov = 0;
    PanSample pan;
};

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

// Independent per-axis C1 soft-knee limits: each axis has its own rectangular
// screen-edge budget, so saturating one axis (e.g. vertical pitch in asymmetric
// Wide-horizontal / Standard-vertical mode) never compresses or rubber-bands the other.
inline void soft_limit_2d(float& yaw, float& pitch, float yaw_limit, float pitch_limit, float knee = 0.80f) {
    if (!(yaw_limit > 0.f && pitch_limit > 0.f) || !std::isfinite(yaw) || !std::isfinite(pitch)) {
        yaw = pitch = 0.f;
        return;
    }
    yaw = soft_clamp(yaw, yaw_limit, knee);
    pitch = soft_clamp(pitch, pitch_limit, knee);
}

// On a burst-paced cold start, slots 1..size-1 arrive spaced to within ~0.5 ms
// of the display cadence, so only packet/jitter cushion + small headroom is needed
// instead of (size-1)*period (12-19 ms).
inline int cold_start_delay_ms(int max_delay_ms, bool burst_paced, double pkt_period, int64_t hz) {
    const int clamped = std::clamp(max_delay_ms, 1, 40);
    if (!burst_paced || hz <= 0) return clamped;
    const double pkt_ms = pkt_period > 0.0 ? std::min(pkt_period * 1000.0 / double(hz), 10.0) : 0.0;
    const int cold_ms = std::clamp(int(std::ceil(std::max(1.0, pkt_ms) + 1.5)), 2, 12);
    return std::min(clamped, cold_ms);
}

// Advance a causal virtual aim timestamp at the smoothed display picture cadence.
// Follow the packet cadence and recover toward live input as timing allows.
// When a burst exhausts the buffer, the clock cannot advance beyond now.
inline bool aim_clock_step(PanSample& cur, const PanSample& prev, bool continuous,
                           int64_t now, int64_t period, int64_t hz,
                           unsigned place, unsigned size, double pkt_period = 0.0, int max_delay_ms = 20) {
    if (size < 2 || size > 6 || place >= size || period <= 0 || hz <= 0 || now <= 0) return false;
    // Bound the age of the requested history sample on every path. Keep
    // normal cadence whenever it fits inside the configured buffer.
    const int64_t max_lag = hz * std::clamp(max_delay_ms, 1, 40) / 1000;
    const double raw_p = double(period);
    if (!continuous || !prev.clock_valid || prev.period_ema <= 0.0) {
        cur.period_ema = raw_p;
        const int64_t lead_back = std::llround(double(size - 1 - place) * raw_p);
        cur.aim_time = now - std::min(lead_back, max_lag);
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
        // the measured mouse packet period (~1 ms at 1000 Hz; ~8 ms on 125 Hz fallback).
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
                                  float sx, float sy, unsigned size, float max_bias_y = 0.015f) {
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
        const auto update_axis = [](float bias, float cam_d, int64_t dcounts, float scale, float max_bias) {
            if (!std::isfinite(cam_d)) return bias * 0.5f;
            const float expected = float(double(dcounts) * double(scale));
            const float eps = cam_d - expected;
            if (!std::isfinite(eps)) return bias * 0.5f;
            // Discontinuity / camera cut: bleed down smoothly instead of absorbing a cut.
            if (std::fabs(eps) > 0.08f) return bias * 0.5f;
            return soft_clamp(bias - eps, max_bias, 0.85f);
        };
        if (same_yaw_reference(cur, prev, first))
            bx = update_axis(bx, group_yaw, marker_x - prev.marker_x, sx, 0.015f);
        if (same_pitch_reference(cur, prev, first))
            by = update_axis(by, group_pitch, marker_y - prev.marker_y, sy, max_bias_y);
    }
    // Gentle exponential bleed toward zero (~16-picture time constant, independent of MFG N).
    const float decay = std::pow(0.94f, 4.f / float(size));
    cur.bias_x = bx * decay;
    cur.bias_y = by * decay;
    if (std::fabs(cur.bias_x) < 1e-6f) cur.bias_x = 0.f;
    if (std::fabs(cur.bias_y) < 1e-6f) cur.bias_y = 0.f;
}

// Track the largest wake error in each window of 32 successful timer waits.
// Increase immediately on a late wake, decay slowly after stable windows.
struct WakeMargin {
    int64_t margin_us = 625, peak_us = 0;
    unsigned samples = 0;

    int64_t ticks(int64_t hz) const { return margin_us * hz / 1000000; }

    void observe(int64_t error, int64_t hz) {
        if (hz <= 0) return;
        const int64_t us = std::clamp<int64_t>(error, 0, hz) * 1000000 / hz;
        peak_us = std::max(peak_us, us);
        const int64_t required = std::clamp<int64_t>(peak_us + 75, 125, 1000);
        margin_us = std::max(margin_us, required);
        if (++samples == 32) {
            margin_us = std::max(required, margin_us - 50);
            samples = 0;
            peak_us = 0;
        }
    }
};

// Software burst present pacer for GPUs/drivers without Hardware Flip Metering (HFM).
// Slot 0 submits immediately (zero added latency); slots 1..size-1 that arrive in a tight
// burst are spaced evenly with a small bounded end-of-group headroom (~0.5 ms) so DXGI
// FLIP_DISCARD does not silently drop generated frames, slot-last -> slot-0 pulsation is
// minimized, and each slot samples fresher live mouse input.
using BurstPacer = FWBurstPacer;

inline int64_t burst_pace_deadline(BurstPacer& p, uint32_t index, unsigned place,
                                   unsigned size, int64_t now, int64_t period, int64_t hz) {
    if (size < 2 || size > 6 || place >= size || hz <= 0 || now <= 0) {
        if (place >= size && size >= 2) p.clean_streak = 0;
        p.active = false;
        return 0;
    }
    if (place == 0) {
        // Distinguish real truncated groups (prev_short) from single-frame hitches
        // (hitch_slot0) and FPS speedups (early_slot0):
        // - prev_short: skip 1 group (or 3 on rapid repeat) to let the queue resync.
        // - hitch_slot0: GPU already caught up during the hitch; reset group_start and keep pacing.
        // - early_slot0 (!prev_short): FPS sped up; snap period_ema down immediately and keep pacing.
        const bool had_prev = p.active && p.last_size >= 2;
        const bool prev_short = had_prev && (p.last_place + 1 < p.last_size);
        const bool early_slot0 = had_prev && !prev_short && p.period_ema > 0.0 && now > p.group_start &&
            double(now - p.group_start) < 0.75 * double(p.last_size) * p.period_ema;
        const bool hitch_slot0 = had_prev && !prev_short && p.period_ema > 0.0 && now > p.group_start &&
            double(now - p.group_start) > 1.35 * double(p.last_size) * p.period_ema;

        bool skip_group = false;
        if (prev_short) {
            p.cooldown = (p.clean_streak <= 4) ? 2u : 0u;
            p.clean_streak = 0;
            skip_group = true;
        } else if (p.cooldown > 0) {
            --p.cooldown;
            skip_group = true;
        } else if (had_prev && !hitch_slot0) {
            if (p.clean_streak < 100) ++p.clean_streak;
        }

        // Detect overruns in the previous group's units first. Carry the
        // smoothed real-frame duration across multiplier changes, including
        // groups with no fresh timing sample.
        if (p.last_size && p.last_size != size && p.period_ema > 0.0)
            p.period_ema = std::clamp(p.period_ema * p.last_size / size,
                                      double(hz) * 0.001, double(hz) * 0.025);
        if (early_slot0) {
            const double obs_p = std::clamp(double(now - p.group_start) / double(size),
                                            double(hz) * 0.001, double(hz) * 0.025);
            p.period_ema = std::min(p.period_ema, obs_p);
            if (period > 0) {
                const double raw_p = std::clamp(double(period), double(hz) * 0.001, double(hz) * 0.025);
                if (raw_p < p.period_ema)
                    p.period_ema = p.period_ema + 0.35 * (raw_p - p.period_ema);
            }
        } else {
            double measured = 0.0;
            if (period > 0) {
                measured = double(period);
            } else if (!prev_short && !hitch_slot0 && p.group_start > 0 && now > p.group_start &&
                       (now - p.group_start) <= hz * 150 / 1000) {
                // Fallback when target.interval is unavailable (e.g. stationary mouse / fresh==0):
                // measure picture period directly from consecutive slot-0 arrivals.
                measured = double(now - p.group_start) / double(size);
            }
            if (measured > 0.0) {
                double raw_p = std::clamp(measured, double(hz) * 0.001, double(hz) * 0.025);
                // Cap upward single-frame spikes so a 60+ ms game hitch cannot inflate period_ema,
                // while tracking FPS speedups slightly faster than drops to avoid tail overruns.
                if (p.period_ema > 0.0 && raw_p > p.period_ema * 1.25) raw_p = p.period_ema * 1.25;
                const double alpha = (p.period_ema > 0.0 && raw_p < p.period_ema) ? 0.25 : 0.15;
                p.period_ema = p.period_ema > 0.0 ? (p.period_ema + alpha * (raw_p - p.period_ema)) : raw_p;
            }
        }
        p.group_index = index;
        p.group_start = now;
        p.last_submit = now;
        p.last_place = 0;
        p.last_size = size;
        p.active = !skip_group && p.period_ema > 0.0;
        return 0;
    }
    if (p.group_index == index) p.last_place = place;
    if (!p.active || p.group_index != index || p.period_ema <= 0.0) return 0;
    // Reserve bounded end-of-group headroom (~0.55 ms, capped at 25% of one picture period)
    // divided across the (size - 1) paced intervals instead of a fixed 10% per slot.
    const double group_headroom = std::min(double(hz) * 0.00055, 0.25 * p.period_ema);
    const double pace_step = p.period_ema - group_headroom / double(size - 1);
    const int64_t target = p.group_start + std::llround(double(place) * pace_step);
    // Cap any single wait to 1.25x picture period (~18 ms max) to prevent stalls on FPS drops.
    const int64_t max_wait = std::min<int64_t>(std::llround(p.period_ema * 1.25), hz * 18 / 1000);
    if (target <= now || target - now > max_wait) {
        p.last_submit = now;
        return 0;
    }
    p.last_submit = target;
    return target;
}

// Tracks the world vertical axis (1 = Y-up, 2 = Z-up) across frames without flipping
// during steep pitches (>45 deg) or small camera roll when looking along Y or Z.
struct UpAxisTracker {
    int axis = 0;       // 0 = uninitialized, 1 = Y-up, 2 = Z-up
    int pending = 0;    // candidate opposite axis accumulating sustained evidence
    unsigned votes = 0;
    bool provisional = false;

    int update(const float right[3], const float up[3], int forced_axis = 0) {
        if (forced_axis == 1 || forced_axis == 2) {
            provisional = false;
            axis = forced_axis;
            pending = 0;
            votes = 0;
            return axis;
        }
        const float ry = std::fabs(right[1]), rz = std::fabs(right[2]);
        const float diff = std::fabs(ry - rz);
        const int cand = (rz < ry) ? 2 : 1;
        if (axis == 0 || provisional) {
            // At a pole the basis alone cannot distinguish steep pitch from
            // roll. Don't require eight strong votes to undo a cold-start guess.
            if (diff >= 0.08f) { axis=cand; provisional=false; }
            else if (!axis) {
                axis=diff>0.005f ? cand : (std::fabs(up[2]) > std::fabs(up[1]) ? 2 : 1);
                provisional=true;
            }
            pending=0; votes=0;
            return axis;
        }
        if (cand==axis || diff<0.15f) {
            pending=0; votes=0;
        } else {
            if (pending!=cand) { pending=cand; votes=0; }
            if (++votes>=8) { axis=cand; pending=0; votes=0; }
        }
        return axis;
    }
};

class StreamlineAxis {
    std::mutex guard;
    UpAxisTracker tracker{};
public:
    int update(const float* right,const float* up,int forced) {
        std::lock_guard<std::mutex> lock(guard);
        return tracker.update(right,up,forced);
    }
    void reset() {
        std::lock_guard<std::mutex> lock(guard);
        tracker={};
    }
};
inline StreamlineAxis streamline_axis;
} // namespace r2w

namespace r2w {
// Reserve 20 ms for pacing and queue flush before the 60 ms idle blend.
// Player motion by itself is fine: fresh rotation zeros the eye offset.
inline bool direct_rotation_ready(bool enabled, bool rotation_only, bool movement,
                                  int64_t event, int64_t now, int64_t hz) {
    return enabled && rotation_only && (!movement ||
        (event > 0 && now >= event && hz > 0 && now-event < hz*40/1000));
}

// Hysteresis state for "Pause warp in high-zoom scopes" (all games).
// Enters paused when vertical FOV drops below limit_deg; exits at limit_deg + 2 deg.
struct ScopeZoomPause {
    bool paused = false;

    bool update(bool enabled, float vfov_rad, float limit_deg) {
        if (!enabled || !(vfov_rad > 0.05f && vfov_rad < 2.8f)) {
            paused = false;
            return false;
        }
        const float vfov_deg = vfov_rad * 57.2957795f;
        const float lim = std::clamp(limit_deg, 10.0f, 75.0f);
        if (!paused && vfov_deg < lim) paused = true;
        else if (paused && vfov_deg >= lim + 2.0f) paused = false;
        return paused;
    }

    void reset() { paused = false; }
};
inline std::atomic<bool> g_scope_zoom_paused{false};
inline bool scope_zoom_paused() {
    return g_scope_zoom_paused.load(std::memory_order_acquire);
}
// Only the present thread updates the latch. A skip or teardown clears both
// the worker-visible gate and the hysteresis history with one store.
inline bool update_scope_pause(bool enabled, float vfov_rad, float limit_deg) {
    const bool previous = scope_zoom_paused();
    ScopeZoomPause state{previous};
    const bool paused = state.update(enabled, vfov_rad, limit_deg);
    if (previous != paused) g_scope_zoom_paused.store(paused, std::memory_order_release);
    return paused;
}
}
