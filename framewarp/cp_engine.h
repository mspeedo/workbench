// Cyberpunk 2077 engine-level integration (gated to Cyberpunk2077.exe and Game-specific -> Cyberpunk 2077):
//  1. Draw Ahead: rotates Cyberpunk's world render camera ahead before rendering to shrink disocclusion blur.
//  2. Weapon plane camera restore: keeps the first-person weapon/arms at the un-predicted game rotation.
//  3. Live look & ADS zoom sensitivity: reads exact per-count sensitivity and zoom directly from the look code.
//  4. Native 2.51 camera mode tracker: pauses Draw Ahead in cutscenes/transitions and orbits 3rd-person/driving.
//
// Engine signatures and native camera offsets adapted from chasmlol/reflex2-framewarp-reshade (MIT).
#pragma once
#include <cstdint>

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
void note_warp_active(int64_t present_qpc, int64_t matched_handed_qpc);

// Live zoom-adjusted sensitivity from Cyberpunk's look function (deg/count, reflex2warp sign convention).
bool live_sensitivity(float& yaw_deg, float& pitch_deg);

// True while aiming down sights in Cyberpunk (updated every frame from plane_cameras / look_turn zoom).
bool is_ads();

// Arm a 4-second delayed diagnostic capture (writes CP2077_Probe.txt + triggers 2-frame D3D12 HUD trace).
void request_probe();

// Called once per present; returns true on the frame the 4s countdown fires so caller can trigger hud::request_trace().
bool tick_probe();

struct Status {
    bool is_cyberpunk = false;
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
    int probe_state = 0;       // 0=idle, 1=countdown, 2=capturing, 3=done, 4=failed
    float probe_countdown = 0.0f;
};

Status status();

}  // namespace r2w::cp_engine
