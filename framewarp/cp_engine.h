// Cyberpunk 2077 engine-level integration (gated to Cyberpunk2077.exe and Game-specific -> Cyberpunk 2077):
//  1. Draw Ahead: rotates Cyberpunk's world render camera ahead before rendering to shrink disocclusion blur.
//  2. Weapon plane camera restore: keeps the first-person weapon/arms at the un-predicted game rotation.
//  3. Live look & ADS zoom sensitivity: reads exact per-count sensitivity and zoom directly from the look code.
//  4. Native 2.51 camera mode tracker: pauses Draw Ahead in cutscenes/transitions and orbits 3rd-person/driving.
//  5. Live DXIL HUD shader patching: writes exact fractional HUD coverage into the companion shown surface.
//
// Engine signatures, native camera offsets, and DXIL patch adapted from chasmlol/reflex2-framewarp-reshade (MIT).
#pragma once
#include <cstdint>
#include <dxgiformat.h>

struct ID3D12GraphicsCommandList;
struct ID3D12Resource;

namespace r2w::cp_engine {

// True only inside Cyberpunk2077.exe (cached on first call; zero hooks/overhead in other games).
bool is_cyberpunk();

// ReShade pipeline/barrier/bind events for live DXIL HUD shader patching (registered only in Cyberpunk2077.exe).
void register_events();
void unregister_events();

// Lazily install Cyberpunk engine hooks once MinHook is ready and g_settings.cp_hud is enabled.
void poll();

// Restore any patched vtable slots cleanly on unload (before MinHook uninitializes).
void shutdown();

// Track swapchain resolution and format for matching Cyberpunk's HUD compute pass targets.
void set_backbuffer_info(uint32_t width, uint32_t height, DXGI_FORMAT format);

// Called when Streamline tags the HUD-less scene (type 2): returns the companion shown texture
// whose alpha holds exact fractional HUD coverage from the patched DXIL shaders, or nullptr.
ID3D12Resource* take_exact_hud_surface(ID3D12GraphicsCommandList* list, ID3D12Resource* scene);

// Called from hooks::handle_constants when Streamline receives a frame's camera: matches it
// against recent Draw Ahead handoffs and returns the applied lead angles (radians, +right/+up).
bool match_streamline_camera(const float fwd[3], const float right[3], const float pos[3], bool pos_ok,
                             float& lead_yaw_right, float& lead_pitch_up, int64_t& handed_qpc, int& mode);

// Called on present when Frame Warp is actively warping: keeps Draw Ahead armed and updates the
// smoothed handoff-to-present reach delay used to scale Draw Ahead.
void note_warp_active(int64_t present_qpc, int64_t matched_handed_qpc);

// Live zoom-adjusted sensitivity from Cyberpunk's look function (deg/count, reflex2warp sign convention).
bool live_sensitivity(float& yaw_deg, float& pitch_deg);

struct Status {
    bool is_cyberpunk = false;
    bool frame_cam_hooked = false;
    bool look_hooked = false;
    bool planes_hooked = false;
    bool gun_update_found = false;
    bool native_cam_ready = false;
    int hud_rebuilt = 0;  // 0 = idle/not yet seen, 1 = active (A+B patched), 2 = fallback
    char hud_reason[160] = {};
    const char* cam_mode = "First person";
    float reach_ms = 0.0f;
    float live_zoom = 1.0f;
    float live_yaw_deg = 0.0f;
    float live_pitch_deg = 0.0f;
    bool live_sens_ok = false;
    uint64_t ahead_turned = 0;
    uint64_t gun_held = 0;
    uint64_t exact_hud_frames = 0;
};

Status status();

}  // namespace r2w::cp_engine
