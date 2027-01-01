#pragma once
#include <algorithm>
#include <atomic>

namespace r2w {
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
