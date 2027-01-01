# Generic weapon/scope protection options for all games (2x-6x MFG):
#  1. Weapon mask border (px): separable shared-memory dilation (0-6 px, default 2 px) on the
#     DLSS depth weapon mask (kMask) to catch the 1-2 px DLSS upscale/jitter fringe around guns
#     and scope rims.
#  2. Pause warp in high-zoom scopes: smoothly fades FrameWarp out via cubic smoothstep (45 ms
#     out / 100 ms in, 2 deg hysteresis) when vertical FOV drops below a configurable limit
#     (default 25 deg), giving zero-ghosting sniper scopes without HUD blinks.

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
            ImGui::SetTooltip("Smoothly fades FrameWarp to 0 when zoomed into a narrow scope (below the VFOV limit) to eliminate sniper scope/reticle ghosting without HUD blinks.");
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

# 4. Option 2: Smooth cubic fade-out/in of FrameWarp during high-zoom scopes (all games).
warp("void write_matrix_view(float* dst, const CamParams& c, const View& v) {",
     """float scope_zoom_scale(float vfov_rad) {
    static std::atomic<bool> in_scope{false};
    static std::atomic<float> cur_scale{1.0f};
    static std::atomic<int64_t> last_qpc{0};
    if (!g_settings.scope_zoom_pause || !(vfov_rad > 0.05f && vfov_rad < 2.8f)) {
        in_scope.store(false, std::memory_order_relaxed);
        cur_scale.store(1.0f, std::memory_order_relaxed);
        last_qpc.store(0, std::memory_order_relaxed);
        return 1.0f;
    }
    const float vfov_deg = vfov_rad * 57.2957795f;
    const float lim = std::clamp(g_settings.scope_zoom_vfov, 10.0f, 75.0f);
    bool scoped = in_scope.load(std::memory_order_relaxed);
    if (!scoped && vfov_deg < lim) scoped = true;
    else if (scoped && vfov_deg >= lim + 2.0f) scoped = false;
    in_scope.store(scoped, std::memory_order_relaxed);
    const int64_t now = qpc_now();
    const int64_t prev = last_qpc.exchange(now, std::memory_order_relaxed);
    const float dt_ms = (prev > 0 && now > prev) ? std::min(float(qpc_ms(now - prev)), 50.0f) : 0.0f;
    float s = cur_scale.load(std::memory_order_relaxed);
    if (scoped) s = std::max(0.0f, s - dt_ms / 45.0f);
    else s = std::min(1.0f, s + dt_ms / 100.0f);
    cur_scale.store(s, std::memory_order_relaxed);
    return s * s * (3.0f - 2.0f * s);
}

void write_matrix_view(float* dst, const CamParams& c, const View& v) {""")

warp("    const float ws = cp_engine::warp_scale();",
     "    const float ws = cp_engine::warp_scale() * scope_zoom_scale(c.vfov);")

# Ensure clean route does not bypass write_matrix_view's smooth scope fade-out.
warp("    const bool clean = warped && in.route == WarpRoute::clean;",
     "    const bool scope_active = g_settings.scope_zoom_pause && cam.vfov > 0.05f && cam.vfov * 57.2957795f < std::clamp(g_settings.scope_zoom_vfov, 10.0f, 75.0f) + 2.5f;\n"
     "    const bool clean = warped && !scope_active && in.route == WarpRoute::clean;")
