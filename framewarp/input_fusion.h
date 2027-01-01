#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>

namespace r2w {

// GameInput writers are serialized by InputClient's existing SRW lock.
// Present and latch threads retry only when a packet overlaps the read.
class MouseSnapshot {
    std::atomic<uint64_t> seq_{0};
    std::atomic<int64_t> x_{0}, y_{0}, qpc_{0}, events_{0};
public:
    void publish(int64_t x, int64_t y, int64_t qpc, int64_t events) {
        const auto seq = seq_.load(std::memory_order_relaxed);
        seq_.store(seq + 1, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);
        x_.store(x, std::memory_order_relaxed);
        y_.store(y, std::memory_order_relaxed);
        qpc_.store(qpc, std::memory_order_relaxed);
        events_.store(events, std::memory_order_relaxed);
        seq_.store(seq + 2, std::memory_order_release);
    }

    int64_t read(int64_t& x, int64_t& y) const {
        for (;;) {
            const auto seq = seq_.load(std::memory_order_acquire);
            if (seq & 1u) continue;
            const auto rx = x_.load(std::memory_order_relaxed);
            const auto ry = y_.load(std::memory_order_relaxed);
            const auto packet = qpc_.load(std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_acquire);
            if (seq_.load(std::memory_order_relaxed) != seq) continue;
            x = rx;
            y = ry;
            return packet;
        }
    }

    int64_t events() const { return events_.load(std::memory_order_acquire); }
    int64_t last_event_qpc() const { return qpc_.load(std::memory_order_acquire); }
};


// Tracks per-device cumulative mouse counters (GameInputMouseState::positionX/Y)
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

// Updates an asymmetric polling-period EMA (in QPC ticks).
// Slow-aiming micro-correction gaps (dt > 1.5 * ema) barely pull the estimate upward,
// while active motion packets lock downward quickly without reacting to single-packet
// USB coalescing bursts (dt < 0.4 * ema).
inline bool update_mouse_period_ema(double& ema_dt_qpc, double dt, double qpc_freq) {
    if (qpc_freq <= 0.0) return false;
    const double min_dt = qpc_freq * 0.00005;  // <= 20 kHz
    const double max_dt = qpc_freq * 0.025;    // >= 40 Hz (ignore idle gaps)
    if (dt < min_dt || dt > max_dt) return false;
    if (ema_dt_qpc <= 0.0) {
        ema_dt_qpc = dt;
        return true;
    }
    if (dt < ema_dt_qpc) {
        const double alpha = dt < 0.4 * ema_dt_qpc ? 0.08 : 0.25;
        ema_dt_qpc += alpha * (dt - ema_dt_qpc);
    } else if (dt <= 1.5 * ema_dt_qpc) {
        ema_dt_qpc += 0.06 * (dt - ema_dt_qpc);
    } else {
        ema_dt_qpc += 0.003 * (std::min(dt, 2.0 * ema_dt_qpc) - ema_dt_qpc);
    }
    return true;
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
            if (update_mouse_period_ema(ema_dt_qpc, dt, static_cast<double>(qpc_freq))) {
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

}  // namespace r2w
