#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace r2w {

enum class InputSource : int {
    Helper = 0,
    GameInput = 1,
};

// Tracks per-device cumulative mouse counters (e.g. GameInputMouseState::positionX/Y)
// and emits clean relative deltas without cross-device jumps or reconnect spikes.
struct MouseDeviceTracker {
    static constexpr int kMaxDevices = 16;
    static constexpr int64_t kMaxSinglePacketDelta = 20000;

    struct Slot {
        uint64_t key = 0;
        int64_t last_x = 0;
        int64_t last_y = 0;
        uint64_t seq = 0;
        bool used = false;
    };

    Slot slots[kMaxDevices]{};
    uint64_t seq = 0;

    void reset() {
        for (auto& s : slots) s = Slot{};
        seq = 0;
    }

    // Returns true iff a valid non-zero motion delta (dx, dy) was produced.
    // When seed_only is true, updates/establishes the baseline without emitting motion.
    bool update(uint64_t dev_key, int64_t pos_x, int64_t pos_y, int64_t& dx, int64_t& dy, bool seed_only = false) {
        dx = 0;
        dy = 0;
        ++seq;

        int found = -1;
        int empty = -1;
        int oldest = 0;
        for (int i = 0; i < kMaxDevices; ++i) {
            if (slots[i].used && slots[i].key == dev_key) {
                found = i;
                break;
            }
            if (!slots[i].used && empty < 0) empty = i;
            if (slots[i].used && slots[i].seq < slots[oldest].seq) oldest = i;
        }

        if (found < 0) {
            const int idx = empty >= 0 ? empty : oldest;
            slots[idx] = Slot{dev_key, pos_x, pos_y, seq, true};
            return false;
        }

        Slot& s = slots[found];
        const int64_t rx = pos_x - s.last_x;
        const int64_t ry = pos_y - s.last_y;
        s.last_x = pos_x;
        s.last_y = pos_y;
        s.seq = seq;

        if (seed_only) return false;
        // Guard against a reconnected device reusing the same handle with reset cumulative counters.
        if (rx > kMaxSinglePacketDelta || rx < -kMaxSinglePacketDelta ||
            ry > kMaxSinglePacketDelta || ry < -kMaxSinglePacketDelta) {
            return false;
        }
        if (rx == 0 && ry == 0) return false;
        dx = rx;
        dy = ry;
        return true;
    }
};

// Maps a GameInput microsecond hardware timestamp onto the local QPC timeline.
inline int64_t map_gameinput_timestamp_to_qpc(
    int64_t now_qpc, int64_t qpc_freq,
    uint64_t gi_now_us, uint64_t gi_reading_us,
    int64_t prev_qpc) {
    int64_t pkt_qpc = now_qpc;
    if (qpc_freq > 0 && gi_now_us >= gi_reading_us) {
        const uint64_t age_us = gi_now_us - gi_reading_us;
        if (age_us <= 50000ULL) {  // <= 50 ms sanity guard
            const int64_t age_ticks = static_cast<int64_t>(
                std::llround(static_cast<double>(age_us) * static_cast<double>(qpc_freq) / 1000000.0));
            pkt_qpc = now_qpc - age_ticks;
        }
    }
    if (prev_qpc > 0 && pkt_qpc <= prev_qpc) pkt_qpc = prev_qpc + 1;
    return pkt_qpc;
}

// Estimates effective mouse packet polling rate (Hz) from active motion intervals.
struct MouseRateTracker {
    int64_t last_qpc = 0;
    double ema_dt_qpc = 0.0;
    int samples = 0;

    void reset() {
        last_qpc = 0;
        ema_dt_qpc = 0.0;
        samples = 0;
    }

    void record(int64_t pkt_qpc, int64_t qpc_freq) {
        if (pkt_qpc <= 0 || qpc_freq <= 0) return;
        if (last_qpc > 0 && pkt_qpc > last_qpc) {
            const double dt = static_cast<double>(pkt_qpc - last_qpc);
            const double min_dt = static_cast<double>(qpc_freq) * 0.00005;  // <= 20 kHz
            const double max_dt = static_cast<double>(qpc_freq) * 0.025;    // >= 40 Hz (ignore idle gaps)
            if (dt >= min_dt && dt <= max_dt) {
                ema_dt_qpc = samples > 0 ? (ema_dt_qpc + 0.10 * (dt - ema_dt_qpc)) : dt;
                ++samples;
            }
        }
        if (pkt_qpc > last_qpc) last_qpc = pkt_qpc;
    }

    double hz(int64_t qpc_freq) const {
        if (samples < 4 || ema_dt_qpc <= 0.0 || qpc_freq <= 0) return 0.0;
        return static_cast<double>(qpc_freq) / ema_dt_qpc;
    }
};

// Unified zero-jump mouse accumulator with foreground GameInput primary and helper fallback.
struct DualMouseState {
    int64_t acc_x = 0;
    int64_t acc_y = 0;
    int64_t last_qpc = 0;
    int64_t events = 0;

    InputSource active = InputSource::Helper;
    bool gi_available = false;

    int64_t gi_events = 0;
    int64_t gi_last_qpc = 0;
    MouseRateTracker gi_rate{};

    bool helper_synced = false;
    int64_t helper_last_x = 0;
    int64_t helper_last_y = 0;
    int64_t helper_last_qpc = 0;
    MouseRateTracker helper_rate{};

    // Watchdog: if helper sees active foreground movement while GameInput stays silent,
    // automatically demote to Helper without jumping acc_x/acc_y.
    int64_t wd_start_qpc = 0;
    int64_t wd_gi_events = 0;
    int wd_helper_moves = 0;

    void reset(bool gameinput_ready, bool prefer_foreground) {
        *this = DualMouseState{};
        gi_available = gameinput_ready;
        active = (gameinput_ready && prefer_foreground) ? InputSource::GameInput : InputSource::Helper;
    }

    void reset_watchdog() {
        wd_start_qpc = 0;
        wd_gi_events = gi_events;
        wd_helper_moves = 0;
    }

    // Apply a relative delta from in-process foreground GameInput.
    // Returns true iff the unified accumulator advanced.
    bool on_foreground_delta(int64_t dx, int64_t dy, int64_t pkt_qpc, int64_t qpc_freq, bool prefer_foreground) {
        if (dx == 0 && dy == 0) return false;
        gi_available = true;
        ++gi_events;
        gi_last_qpc = pkt_qpc;
        gi_rate.record(pkt_qpc, qpc_freq);
        reset_watchdog();

        if (!prefer_foreground) {
            active = InputSource::Helper;
            return false;
        }

        active = InputSource::GameInput;
        acc_x += dx;
        acc_y += dy;
        last_qpc = pkt_qpc > last_qpc ? pkt_qpc : (last_qpc + 1);
        ++events;
        return true;
    }

    // Process a snapshot from the background Raw Input helper (reflex2warp_input.exe).
    // Keeps helper_last_x/y continuously synced so source transitions never jump acc_x/acc_y.
    // Returns true iff the unified accumulator advanced.
    bool on_helper_snapshot(
        int64_t hx, int64_t hy, int64_t helper_event_qpc,
        int64_t now_qpc, int64_t qpc_freq,
        bool prefer_foreground, bool foreground_active) {
        if (!helper_synced) {
            helper_last_x = hx;
            helper_last_y = hy;
            helper_last_qpc = helper_event_qpc;
            helper_synced = true;
            return false;
        }

        const int64_t hdx = hx - helper_last_x;
        const int64_t hdy = hy - helper_last_y;
        helper_last_x = hx;
        helper_last_y = hy;

        const bool moved = (hdx != 0 || hdy != 0);
        if (moved && helper_event_qpc > helper_last_qpc) {
            helper_rate.record(helper_event_qpc, qpc_freq);
            helper_last_qpc = helper_event_qpc;
        }

        // User explicitly switched off foreground capture: transition cleanly with zero jump.
        if (active == InputSource::GameInput && !prefer_foreground) {
            active = InputSource::Helper;
            reset_watchdog();
            return false;
        }

        // User re-enabled foreground capture and GameInput is available.
        if (active == InputSource::Helper && prefer_foreground && gi_available && gi_events > 0 &&
            qpc_freq > 0 && (now_qpc - gi_last_qpc) < (qpc_freq / 4)) {
            active = InputSource::GameInput;
            reset_watchdog();
            return false;
        }

        if (active == InputSource::GameInput) {
            if (!foreground_active) {
                reset_watchdog();
                return false;
            }
            if (moved) {
                if (wd_start_qpc == 0 || wd_gi_events != gi_events) {
                    wd_start_qpc = now_qpc;
                    wd_gi_events = gi_events;
                    wd_helper_moves = 1;
                } else {
                    ++wd_helper_moves;
                }
                const int64_t timeout = qpc_freq > 0 ? (qpc_freq * 35 / 100) : 0;  // 350 ms
                const bool gi_stale = (gi_events == 0) || (now_qpc - gi_last_qpc >= timeout);
                if (timeout > 0 && gi_stale && wd_helper_moves >= 3 && (now_qpc - wd_start_qpc) >= timeout) {
                    active = InputSource::Helper;
                    reset_watchdog();
                    // Apply this packet cleanly so motion resumes immediately.
                    acc_x += hdx;
                    acc_y += hdy;
                    const int64_t q = helper_event_qpc > 0 ? helper_event_qpc : now_qpc;
                    last_qpc = q > last_qpc ? q : (last_qpc + 1);
                    ++events;
                    return true;
                }
            }
            return false;
        }

        // Active source is Helper.
        if (!moved) return false;
        acc_x += hdx;
        acc_y += hdy;
        const int64_t q = helper_event_qpc > 0 ? helper_event_qpc : now_qpc;
        last_qpc = q > last_qpc ? q : (last_qpc + 1);
        ++events;
        return true;
    }

    double active_hz(int64_t qpc_freq) const {
        return active == InputSource::GameInput ? gi_rate.hz(qpc_freq) : helper_rate.hz(qpc_freq);
    }
};

}  // namespace r2w
