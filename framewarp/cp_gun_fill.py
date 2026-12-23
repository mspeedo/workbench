# Experimental OSR-style temporal disocclusion fill for Cyberpunk 2077 first-person weapon/arms.
# Runs after cp_marker.py: expands kBlitSrv/kComposeSrv to 14 SRVs (t10..t13 for 2-frame HUD-less
# color + gun mask history), expands s.matrix CBV to 512 bytes, and gates everything behind a
# dedicated Cyberpunk checkbox ("Gun disocclusion fill (exp.)").

# 1. Settings & UI checkbox under Cyberpunk 2077 fixes.
edit("settings.h", "    bool cp_weapon_bounds = true;",
     "    bool cp_weapon_bounds = true;\n    bool cp_gun_fill = true;")
edit("settings.cpp", '    f("CyberpunkWeaponBounds", s.cp_weapon_bounds);',
     '    f("CyberpunkWeaponBounds", s.cp_weapon_bounds);\n    f("CyberpunkGunDisocclusion", s.cp_gun_fill);')
edit("main.cpp", "                s.cp_weapon_bounds = true;",
     "                s.cp_weapon_bounds = true;\n                s.cp_gun_fill = true;")
edit("main.cpp", '            changed(ImGui::Checkbox("Dynamic weapon bounds", &s.cp_weapon_bounds));',
     '''            changed(ImGui::Checkbox("Dynamic weapon bounds", &s.cp_weapon_bounds));
            changed(ImGui::Checkbox("Gun disocclusion fill (exp.)", &s.cp_gun_fill));
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Experimental OSR-style temporal history reprojection: fills disocclusion holes behind the gun/arms using real background pixels from the previous 1-2 game frames instead of Latewarp's stretched smear.");''')

# 2. Expand graphics descriptor table (t0..t13) and matrix CBV (512 bytes).
for old, new in [
    ('kFillUav = 26', 'kFillUav = 30'),
    ('kConvSrv = 30', 'kConvSrv = 34'),
    ('kConvUav = 34', 'kConvUav = 38'),
    ('kComposeSrv = 38', 'kComposeSrv = 42'),
    ('kCpSrv=48, kCpUav=52', 'kCpSrv=56, kCpUav=60'),
    ('kSightSrv=56, kSightUav=60, kSlotDescriptors=64', 'kSightSrv=64, kSightUav=68, kSlotDescriptors=72'),
    ('kPSlotDescriptors = 10', 'kPSlotDescriptors = 14'),
]:
    warp(old, new)

# Expand s.matrix upload buffer from 256 to 512 bytes (both in-game and own-presentation slots).
path_warp = Path("src/warp.cpp")
wcode = path_warp.read_text(encoding="utf-8")
old_mat = 's.matrix = make_buffer(256, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ,'
assert wcode.count(old_mat) == 2, "expected 2 s.matrix allocations"
path_warp.write_text(wcode.replace(old_mat, old_mat.replace('(256,', '(512,')), encoding="utf-8")

# 3. Expand both kBlit and kSightBlit shaders in src/shaders.h.
def both_shaders(old, new):
    p = Path("src/shaders.h")
    c = p.read_text(encoding="utf-8")
    assert c.count(old) == 2, old
    p.write_text(c.replace(old, new), encoding="utf-8")

both_shaders("SRV(t0, numDescriptors=10)", "SRV(t0, numDescriptors=14)")
both_shaders(
    "float4 cleanX,cleanY,cleanW; };",
    """float4 cleanX,cleanY,cleanW; row_major float4x4 hist0_to_drawn; row_major float4x4 hist1_to_drawn; float4 hist_flags; };
Texture2D<float4> hist0_color : register(t10);
Texture2D<float> hist0_mask : register(t11);
Texture2D<float4> hist1_color : register(t12);
Texture2D<float> hist1_mask : register(t13);"""
)
both_shaders(
    "bool inMarkerBounds(float2 uv) {",
    """bool sample_gun_hist(float2 clip_xy, out float3 out_rgb)
{
    out_rgb = 0;
    [branch] if (hist_flags.x > 0.5) {
        float4 h0 = mul(float4(clip_xy, 0.99999, 1), hist0_to_drawn);
        float2 uv0 = h0.xy / max(h0.w, 1e-6) * float2(0.5, -0.5) + 0.5;
        float2 xy0 = uv0 * size - 0.5;
        if (h0.w > 1e-6 && all(xy0 >= 1.0) && all(xy0 < size - 2.0)) {
            int3 q = int3(floor(xy0), 0);
            float m0 = max(max(hist0_mask.Load(q), hist0_mask.Load(q + int3(1, 0, 0))),
                           max(hist0_mask.Load(q + int3(0, 1, 0)), hist0_mask.Load(q + int3(1, 1, 0))));
            if (m0 < 0.001) {
                out_rgb = hist0_color.SampleLevel(linear_clamp, uv0, 0).rgb;
                return true;
            }
        }
    }
    [branch] if (hist_flags.y > 0.5) {
        float4 h1 = mul(float4(clip_xy, 0.99999, 1), hist1_to_drawn);
        float2 uv1 = h1.xy / max(h1.w, 1e-6) * float2(0.5, -0.5) + 0.5;
        float2 xy1 = uv1 * size - 0.5;
        if (h1.w > 1e-6 && all(xy1 >= 1.0) && all(xy1 < size - 2.0)) {
            int3 q = int3(floor(xy1), 0);
            float m1 = max(max(hist1_mask.Load(q), hist1_mask.Load(q + int3(1, 0, 0))),
                           max(hist1_mask.Load(q + int3(0, 1, 0)), hist1_mask.Load(q + int3(1, 1, 0))));
            if (m1 < 0.001) {
                out_rgb = hist1_color.SampleLevel(linear_clamp, uv1, 0).rgb;
                return true;
            }
        }
    }
    return false;
}
bool sample_bg_only_fill(float2 p_xy, float2 src_xy, out float3 out_rgb)
{
    out_rgb = 0;
    float2 delta = src_xy - p_xy;
    float len = length(delta);
    if (len < 0.5) return false;
    // p_xy has mask == 0 (clean background), src_xy has mask == 1 (gun).
    // Binary search 5 steps along p_xy -> src_xy to find the exact clean background edge.
    float lo = 0.0, hi = 1.0;
    [unroll] for (int k = 0; k < 5; ++k) {
        float mid = 0.5 * (lo + hi);
        float2 q = p_xy + delta * mid;
        int3 qi = int3(clamp(int2(round(q)), int2(0, 0), int2(size) - 1), 0);
        if (mask.Load(qi) < 0.001) lo = mid;
        else hi = mid;
    }
    float2 dir = delta / len;
    // Step 2.5 px outward from the gun boundary into guaranteed clean background.
    float2 bg = clamp(p_xy + delta * lo - dir * 2.5, float2(1.0, 1.0), size - 2.0);
    int3 bgi = int3(int2(round(bg)), 0);
    if (mask.Load(bgi) >= 0.001) {
        bg = clamp(p_xy, float2(1.0, 1.0), size - 2.0);
        bgi = int3(int2(round(bg)), 0);
        if (mask.Load(bgi) >= 0.001) return false;
    }
    // Gentle 3-tap perpendicular sample along the background edge (zero gun-color bleed).
    float2 perp = float2(-dir.y, dir.x) * 1.5;
    float2 uv0 = (bg + 0.5) / size;
    float3 acc = prior_or_scene.SampleLevel(linear_clamp, uv0, 0).rgb * 0.5;
    float wsum = 0.5;
    float2 b1 = clamp(bg + perp, float2(1.0, 1.0), size - 2.0);
    if (mask.Load(int3(int2(round(b1)), 0)) < 0.001) {
        acc += prior_or_scene.SampleLevel(linear_clamp, (b1 + 0.5) / size, 0).rgb * 0.25;
        wsum += 0.25;
    }
    float2 b2 = clamp(bg - perp, float2(1.0, 1.0), size - 2.0);
    if (mask.Load(int3(int2(round(b2)), 0)) < 0.001) {
        acc += prior_or_scene.SampleLevel(linear_clamp, (b2 + 0.5) / size, 0).rgb * 0.25;
        wsum += 0.25;
    }
    out_rgb = acc / wsum;
    return true;
}
bool inMarkerBounds(float2 uv) {"""
)
both_shaders(
    """                    c.rgb = hud.rgb + sampled * (1.0 - hud.a);
                }
            }
        }
    }""",
    """                    c.rgb = hud.rgb + sampled * (1.0 - hud.a);
                }
                else if (hist_flags.z > 0.5)
                {
                    float3 hrgb;
                    if (sample_gun_hist(clip_xy, hrgb) || sample_bg_only_fill(i.pos.xy - 0.5, xy, hrgb))
                        c.rgb = hud.rgb + hrgb * (1.0 - hud.a);
                }
            }
        }
    }
    else if (convert != 4u && hist_flags.z > 0.5 && mask.Load(p) < 0.001)
    {
        float2 clip_xy = i.pos.xy / size * float2(2,-2) + float2(-1,1);
        float4 src = mul(float4(clip_xy,0.99999,1),to_drawn);
        float2 xy = (src.xy / max(src.w,1e-6) * float2(0.5,-0.5) + 0.5) * size - 0.5;
        [branch] if (src.w>1e-6 && all(xy>=0) && all(xy<size-1))
        {
            int3 a0=int3(floor(xy),0);
            float protected_area=max(max(mask.Load(a0),mask.Load(a0+int3(1,0,0))),
                                     max(mask.Load(a0+int3(0,1,0)),mask.Load(a0+int3(1,1,0))));
            [branch] if (protected_area>=0.001)
            {
                float3 hrgb;
                if (sample_gun_hist(clip_xy, hrgb) || sample_bg_only_fill(i.pos.xy - 0.5, xy, hrgb))
                {
                    float4 hud = (mask_flags & 8u) ? float4(0,0,0,0) : ui.Load(p);
                    c.rgb = hud.rgb + hrgb * (1.0 - hud.a);
                }
            }
        }
    }"""
)

# 4. Include cp_gun_fill.inc before ensure_frame, reset on device destroy / frame resize, bind SRVs, record history, and write matrices.
Path("src/cp_gun_fill.inc").write_text(insert("cp_gun_fill.inc"), encoding="utf-8")
warp("bool ensure_frame(uint32_t w, uint32_t h, DXGI_FORMAT format) {",
     '#include "cp_gun_fill.inc"\n\nbool ensure_frame(uint32_t w, uint32_t h, DXGI_FORMAT format) {')
cp_after("warp.cpp", "    cp_native_hud::reset();", "    cp_gun_fill::reset();")
cp_after("warp.cpp", "    f = Frame{};  // (the presenter holds references to what its frames in flight read)", "    cp_gun_fill::reset();")

# Ensure sampleSource (t4) is bound whenever gun disocclusion fill is active so sample_bg_only_fill can read in.hudless.
warp("    auto* sampleSource=(sightOnly||hudOnly)?f.bb_copy.Get():filter_candidate?in.hudless:nullptr;",
     "    auto* sampleSource=(sightOnly||hudOnly)?f.bb_copy.Get():(filter_candidate||(g_settings.cp_hud&&g_settings.cp_gun_fill&&warped&&p.masked&&!clean))?in.hudless:nullptr;")

# Bind t10..t13 before kBlit / kSightBlit.
cp_after(
    "warp.cpp",
    "    write_srv(p.base+kBlitSrv+4,sampleSource,sampleSource?typed_format(sampleSource->GetDesc().Format):typed_format(f.format));",
    """    int gun_h0 = -1, gun_h1 = -1;
    const bool use_gun_fill = g_settings.cp_hud && g_settings.cp_gun_fill && warped && p.masked && !clean && p.cam_match && cam.base.ok;
    cp_gun_fill::bind_srvs(cp_gun_fill::g_state, use_gun_fill, w, h, p.base, qpc_now(), gun_h0, gun_h1);"""
)

# Record real-frame HUD-less color + gun mask into the 3-slot ring after kBlit.
cp_after(
    "warp.cpp",
    "    barrier(L, bb, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);",
    """    if (g_settings.cp_hud && g_settings.cp_gun_fill && warped && p.masked && in.hudless && p.cam_match && cam.base.ok && (!g_fg.on || g_fg.cadence.original())) {
        cp_gun_fill::record(L, cp_gun_fill::g_state, in.hudless, f.mask.Get(), w, h, f.format, cam, p.present_index, qpc_now());
    }"""
)

# Write history reprojection matrices at submission time (exact final view).
cp_after(
    "warp.cpp",
    "        store_matrix(s.matrix_ptr, g_lw.fixed.matrix);",
    "        cp_gun_fill::clear_matrices(s.matrix_ptr);"
)
cp_after(
    "warp.cpp",
    "        write_matrix_view(s.matrix_ptr, cam, submitted);",
    "        cp_gun_fill::write_matrices(s.matrix_ptr, cp_gun_fill::g_state, cam, submitted, use_gun_fill, gun_h0, gun_h1);"
)
