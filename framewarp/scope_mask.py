# Generic weapon/scope protection options for all games (2x-6x MFG):
#  1. Weapon mask border (px): separable shared-memory dilation (0-6 px, default 2 px) on the
#     DLSS depth weapon mask (kMask) to catch the 1-2 px DLSS upscale/jitter fringe around guns
#     and scope rims.
#  2. Pause both presentation paths below the game's reported vertical FOV limit.
#     Resume 2 degrees above the limit to avoid toggling at the threshold.

# 1. Settings & INI persistence.
edit("settings.h", "    bool weapon_mask = false;",
     "    bool weapon_mask = false;\n    int weapon_mask_dilate = 2;\n    bool scope_zoom_pause = false;\n    float scope_zoom_vfov = 25.0f;")
edit("settings.cpp", '    f("WeaponDepth", s.weapon_depth);',
     '    f("WeaponDepth", s.weapon_depth);\n    f("WeaponMaskDilate", s.weapon_mask_dilate);\n    f("ScopeZoomPause", s.scope_zoom_pause);\n    f("ScopeZoomVfov", s.scope_zoom_vfov);')

# 2. UI controls under "HUD and weapon".
edit("main.cpp",
     """        ImGui::BeginDisabled(!s.weapon_mask);
        changed(ImGui::SliderFloat("Weapon depth", &s.weapon_depth, 0.001f, 1.0f, "%.3f", 0));
        ImGui::EndDisabled();
        ImGui::Unindent();""",
     """        ImGui::BeginDisabled(!s.weapon_mask);
        changed(ImGui::SliderFloat("Weapon depth", &s.weapon_depth, 0.001f, 1.0f, "%.3f", 0));
        changed(ImGui::SliderInt("Weapon mask border", &s.weapon_mask_dilate, 0, 6, "%d px", 0));
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Expands the DLSS depth weapon mask outward to catch the 1-2 px DLSS upscale/jitter fringe around guns and scope rims (~0.01 ms GPU).");
        ImGui::EndDisabled();
        ImGui::Unindent();
        changed(ImGui::Checkbox("Pause warp in high-zoom scopes", &s.scope_zoom_pause));
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", "Pauses FrameWarp, Draw Ahead, reticle redirection and burst pacing below the VFOV limit. Scopes that leave the game's camera FOV unchanged cannot be detected.");
        ImGui::Indent();
        ImGui::BeginDisabled(!s.scope_zoom_pause);
        changed(ImGui::SliderFloat("Scope VFOV limit", &s.scope_zoom_vfov, 10.0f, 75.0f, "%.0f deg", 0));
        ImGui::EndDisabled();
        ImGui::Unindent();""")

# 3. Option 1: Separable shared-memory dilation in kMask (shaders.h + warp.cpp).
edit("shaders.h",
"""cbuffer Params : register(b0) { uint2 size; uint2 base; uint2 extent; float threshold; uint inverted; };
Texture2D<float> depth : register(t0);
RWTexture2D<float> mask : register(u0);
[RootSignature(RS)]
[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= size.x || id.y >= size.y) return;
    const float2 uv = (float2(id.xy) + 0.5) / float2(size);
    const int2 p = int2(base) + min(int2(uv * float2(extent)), int2(extent) - 1);
    const float d = depth.Load(int3(p, 0));
    const bool nearer = inverted ? (d > threshold) : (d < threshold);
    mask[id.xy] = nearer ? 1.0 : 0.0;
}""",
"""cbuffer Params : register(b0) { uint2 size; uint2 base; uint2 extent; float threshold; uint inverted; uint radius; uint3 unused; };
Texture2D<float> depth : register(t0);
RWTexture2D<float> mask : register(u0);
groupshared uint mask_tile[28][28];
groupshared uint mask_horiz[28][16];
uint is_weapon_px(int2 p)
{
    const float2 uv = (float2(p) + 0.5) / float2(size);
    const int2 dp = int2(base) + min(int2(uv * float2(extent)), int2(extent) - 1);
    const float d = depth.Load(int3(dp, 0));
    return (inverted ? (d > threshold) : (d < threshold)) ? 1u : 0u;
}
[RootSignature(RS)]
[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 tid : SV_GroupThreadID, uint gi : SV_GroupIndex)
{
    const uint r = min(radius, 6u);
    [branch] if (r == 0u) {
        if (all(id.xy < size)) mask[id.xy] = is_weapon_px(int2(id.xy)) ? 1.0 : 0.0;
        return;
    }
    const uint span = 16u + 2u * r;
    const int2 hi = int2(size) - 1;
    for (uint i = gi; i < span * span; i += 256u) {
        const int2 k = int2(i % span, i / span);
        const int2 sp = clamp(int2(group.xy * 16u) + k - int2(r, r), int2(0, 0), hi);
        mask_tile[k.y][k.x] = is_weapon_px(sp);
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint y = tid.y; y < span; y += 16u) {
        uint hit = 0u;
        for (uint dx = 0u; dx <= 2u * r; ++dx) hit |= mask_tile[y][tid.x + dx];
        mask_horiz[y][tid.x] = hit;
    }
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy < size)) {
        uint hit = 0u;
        for (uint dy = 0u; dy <= 2u * r; ++dy) hit |= mask_horiz[tid.y + dy][tid.x];
        mask[id.xy] = hit ? 1.0 : 0.0;
    }
}""")

warp("""        struct {
            uint32_t w, h, bx, by, ew, eh;
            float threshold;
            uint32_t inverted;
        } c{p.w, p.h, 0, 0, p.depth_w, p.depth_h, g_settings.weapon_depth, p.depth_inverted ? 1u : 0u};
        L->SetPipelineState(g_dev.pso_mask.Get());
        L->SetComputeRoot32BitConstants(0, 8, &c, 0);""",
     """        struct {
            uint32_t w, h, bx, by, ew, eh;
            float threshold;
            uint32_t inverted, radius;
        } c{p.w, p.h, 0, 0, p.depth_w, p.depth_h, g_settings.weapon_depth, p.depth_inverted ? 1u : 0u,
            uint32_t(std::clamp(g_settings.weapon_mask_dilate, 0, 6))};
        L->SetPipelineState(g_dev.pso_mask.Get());
        L->SetComputeRoot32BitConstants(0, 9, &c, 0);""")

# 4. Option 2: Full pause of FrameWarp + Draw Ahead + reticle redirection + burst pacing in high-zoom scopes.
cp_after("warp.cpp", "struct Prep {", "    bool scopePaused = false;")
# Use the matched game camera even if the user overrides the warp projection.
# Both presentation paths reach this point before recording any GPU commands.
cp_after("warp.cpp", "    pick_camera(p);",
'''    p.scopePaused = update_scope_pause(g_settings.scope_zoom_pause && !g_settings.test_yaw,
                                       p.cam_match ? p.cam.vfov : 0.f, g_settings.scope_zoom_vfov);
    if (p.scopePaused && g_overlay_mode) {
        p.L->Close();
        hide_overlay("high-zoom scope");
        st.camera_match = p.cam_match;
        st.vfov_deg = p.cam.vfov * 57.2957795f;
        std::snprintf(st.state, sizeof(st.state), "paused: high-zoom scope (%.0f deg VFOV)", st.vfov_deg);
        return false;
    }''')

warp("    const bool cpDriving = g_settings.test_yaw == 0.0f && cp_engine::is_driving();\n"
     "    const bool warped = !big_ui && !cpDriving && timed && evaluate_latewarp(L, in);",
     "    const bool scopePaused = p.scopePaused;\n"
     "    const bool cpDriving = g_settings.test_yaw == 0.0f && cp_engine::is_driving();\n"
     "    const bool warped = !big_ui && !cpDriving && !scopePaused && timed && evaluate_latewarp(L, in);")

cp_after("warp.cpp", '        std::snprintf(st.state, sizeof(st.state), "paused: driving (HUD fix active)");',
         '    } else if (scopePaused) {\n'
         '        std::snprintf(st.state, sizeof(st.state), "paused: high-zoom scope (%.0f deg VFOV)", p.cam.vfov * 57.2957795f);')

Path("src/scope_pause.h").write_text(insert("scope_pause.h"), encoding="utf-8")
cp_after("warp.cpp", '#include "warp.h"', '#include "scope_pause.h"')
cp_after("warp.cpp", "        cp_native_hud::pause();",
         "        g_scope_zoom_paused.store(false, std::memory_order_release);")
cp_after("warp.cpp", "void Warp::on_destroy_swapchain(reshade::api::swapchain*) {",
         "    g_scope_zoom_paused.store(false, std::memory_order_release);")
