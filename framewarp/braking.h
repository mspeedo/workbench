#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace r2w::braking {
// All state is per game camera and axis. History is expressed in mouse counts,
// so a zoom change only changes how many counts fit in the warp budget.
inline bool significant_loss(double prior, double loss) {
    return prior >= 4 && loss > std::max(1.5, .15 * prior);
}

struct Axis {
    double brake = 0.0; // counts/s^2
    int64_t stamp = 0;

    // Apply only to extrapolated velocity. The caller adds unread counts and
    // controller rotation separately. Never amplify or reverse the base estimate.
    double limit(double requested, const double (&samples)[3], double window,
                 double packet, double age, double horizon, double radians_per_count,
                 double correction, int64_t now, int64_t hz, bool ends_at_now = false) {
        if (hz <= 0 || now <= 0 || !(window > 0) || !(horizon > 0 && horizon <= .15) ||
            !std::isfinite(requested) || !std::isfinite(radians_per_count) ||
            !std::isfinite(correction) || !(age >= 0) || !std::isfinite(packet)) return 0;
        if (now < stamp || now - stamp > hz) brake = 0;
        else if (stamp && now != stamp) brake /= 1.0 + double(now - stamp) / double(hz);
        stamp = now;
        const double current = samples[0] - samples[1], prior = samples[1] - samples[2];
        if (!std::isfinite(current) || !std::isfinite(prior)) return 0;
        const double interval = std::clamp(packet, .000125, .008);
        if (age > std::max(window, 1.5 * interval)) return 0;
        // A sparse mouse can leave a window empty between packets. Keep the
        // caller's fallback and don't learn a hard stop from that gap.
        if (packet <= 0 || interval > window) return requested;
        const double n = std::abs(current), p = std::abs(prior);
        const bool reversed = current * prior < 0 && n >= 1 && p >= 1;
        // Ignore one-count quantization and modest polling jitter. A reversal
        // proves at least the old velocity was lost, not that it all happened
        // instantaneously. Avoid learning from fractional or noisy small turns.
        // Cyberpunk samples at the camera update. Its last position is held
        // after the newest packet. Compare only the observed part of the window.
        // STALKER 2 anchors the same calculation at the packet itself.
        const double span = ends_at_now ? std::max(0.0, 1.0 - age / window) : 1.0;
        const double loss = reversed ? p : p * span - n;
        double decel = 0;
        if (significant_loss(p, loss)) {
            decel = (loss - 1.0) / (window * window);
            brake = std::max(brake, decel);
        }
        if (reversed || requested * current <= 0) return 0;
        const double speed = std::abs(requested);
        double distance = speed * horizon;
        if (decel > 0) {
            // Integrate braking only up to the stop. Never predict a rebound.
            const double t = std::min(horizon, speed / decel);
            distance = t * (speed - .5 * decel * t);
        }
        if (std::abs(radians_per_count) > 1e-8 && correction > 0) {
            const double undo = correction / std::abs(radians_per_count);
            const double strongest = std::max(brake, speed / .050);
            const double reaction = .005 * (1.0 - decel / strongest);
            const double stop = speed * (reaction + .5 * speed / strongest);
            distance = std::min(distance, stop + undo);
        }
        if (distance >= speed * horizon) return requested;
        return std::copysign(distance / horizon, requested);
    }
};
}
