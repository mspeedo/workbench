// Cyberpunk 2077 engine-level integration (gated to Cyberpunk2077.exe and Game-specific -> Cyberpunk 2077):
//  1. Draw Ahead: rotates Cyberpunk's world render camera ahead before rendering to shrink disocclusion blur.
//  2. Weapon plane camera restore: keeps the first-person weapon/arms at the un-predicted game rotation.
//  3. Live look & ADS zoom sensitivity: reads exact per-count sensitivity and zoom directly from the look code.
//  4. Native 2.51 camera mode tracker: pauses Draw Ahead in cutscenes/transitions and orbits 3rd-person/driving.
//
// Engine signatures and native camera offsets adapted from chasmlol/reflex2-framewarp-reshade (MIT).
#pragma once
#include <cstdint>
#include "cp_tracking.h"

namespace r2w::cp_engine {

// True only inside Cyberpunk2077.exe (cached on first call; zero hooks/overhead in other games).
bool is_cyberpunk();

// Lazily install Cyberpunk engine hooks once MinHook is ready and g_settings.cp_hud is enabled.
void poll();

// Restore any patched vtable slots cleanly on unload (before MinHook uninitializes).
void shutdown();

// Called from hooks::handle_constants when Streamline receives a frame's camera: matches it
// against recent Draw Ahead handoffs and returns the applied lead angles (radians, +right/+up).
bool match_streamline_camera(const float fwd[3], const float right[3], const float pos[3], bool pos_ok,
                             float& lead_yaw_right, float& lead_pitch_up, int64_t& handed_qpc, int& mode);

// Called on present when Frame Warp is actively warping: keeps Draw Ahead armed and updates the
// smoothed handoff-to-present reach delay used to scale Draw Ahead.
void note_warp_active(int64_t present_qpc, int64_t matched_handed_qpc, float yaw_limit, float pitch_limit);

// Live zoom-adjusted sensitivity from Cyberpunk's look function (deg/count, reflex2warp sign convention).
bool live_sensitivity(float& yaw_deg, float& pitch_deg);

// True while Cyberpunk 2077 enhancements are active and the native camera tracker is in Driving mode.
bool is_driving();
// True while Cyberpunk's camera is rolling or look-locked during a scripted animation (climbing, takedowns, transitions).
bool is_camera_animated();
// Smooth [0..1] warp & Draw Ahead scale that ramps cleanly to 0 during climbing/rolling/look-locked animations.
float warp_scale();
// Live per-weapon + hand screen-space bounding box and dynamic depth limit (Option A).
// Returns true when active; out_empty=true means holstered (protect 0 pixels).
bool weapon_bounds(float vfov_rad, float aspect, float max_limit,
                   float& u0, float& v0, float& u1, float& v1, float& zmax, bool& out_empty);
// Called on the present thread, including skipped vehicle frames.
bool update_marker_capture(bool driving);
void request_marker_reset();

struct Status {
    bool is_cyberpunk = false;
    bool native_build = false;
    bool hooks_checked = false;
    bool frame_cam_hooked = false;
    bool look_hooked = false;
    bool planes_hooked = false;
    bool gun_update_found = false;
    bool native_cam_ready = false;
    const char* cam_mode = "First person";
    float reach_ms = 0.0f;
    float live_zoom = 1.0f;
    float live_yaw_deg = 0.0f;
    float live_pitch_deg = 0.0f;
    bool live_sens_ok = false;
    uint64_t ahead_turned = 0;
    uint64_t gun_held = 0;
    int marker_state = 0;
    uint32_t marker_last_count = 0;
    bool weapon_bounds_hooked = false;
    bool weapon_bounds_active = false;
    bool weapon_bounds_holstered = false;
    float weapon_bounds_zmax = 0.0f;
    float weapon_bounds_len = 0.0f;
    float weapon_bounds_box[4]{0.0f, 0.0f, 1.0f, 1.0f};
};

Status status();

}  // namespace r2w::cp_engine

namespace r2w::cp_engine {
struct MarkerCamera {
    float axis[3][3]{};
    float x=0,y=0,ox=0,oy=0;
    uint64_t stamp=0;
};
struct MarkerList : cp_tracking::Regions {
    MarkerCamera ui;
    uint32_t token=0;
    uint64_t stamp=0;
    float width=0, height=0;
};
unsigned marker_epoch();
bool markers_active();
bool marker_regions(uint32_t present_token, MarkerList& out,unsigned& available);
}
