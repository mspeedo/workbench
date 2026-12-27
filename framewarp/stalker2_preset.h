#pragma once
#include "settings.h"

namespace r2w::stalker2 {
// Apply only on explicit request. Preserve the selected preview, manual
// calibration fallback, and the independent MFG multiplier.
inline void apply_recommended(Settings& s) {
    s.stalker2_enhancements = true;
    s.cp_hud = false;
    s.enabled = true;
    s.present_mode = 0;
    s.fg_support = true;
    s.fg_advance_percent = 100;
    s.fg_max_ms = 0;
    s.fg_fresh_mouse = true;
    s.fg_aim_clock = true;
    s.fg_smoothing_ms = 5;
    s.fg_burst_pace = true;
    s.fg_subpixel = true;
    s.clean_warp = 1;

    s.sens_auto = true;
    s.follow_game_camera = true;
    s.auto_fov = true;
    s.max_angle = 20.0f;
    s.use_markers = true;
    s.presents_ago = 1;
    s.pivot_mode = 1; // First person
    s.warp_movement = true;
    s.warp_movement_third_person = false;
    s.protect_character = false;
    s.use_depth = true;
    s.weapon_mask = false;
    s.near_exclude = 0.75f;
    s.near_exclude_dilate = 0;
    s.edge_blur = 1.0f;
    s.side_bars = 0;

    // Restore the generic Streamline path even after the Cyberpunk preset.
    s.hud_enable = true;
    s.hud_streamline = true;
    s.hud_patterns = true;
    s.hud_threshold = 0.03f;
    s.hud_dilate = 1;
    s.hud_max_coverage = 0.40f;
    s.skip_when_cursor = true;
    s.skip_when_camera_still = true;
    s.skip_when_no_dlss = false;
    s.debug_view = 0;
    s.test_yaw = 0.0f;
}
} // namespace r2w::stalker2
