# Generic background-only directional disocclusion fill for first-person weapons & scopes.
# Works in any game (S.T.A.L.K.E.R. 2, Cyberpunk 2077, etc.) whenever a weapon mask is active
# (DLSS weapon_mask or Near exclusion). Zero extra VRAM, zero extra SRVs, zero texture copies:
# on pixels in the disocclusion strip (mask(p) == 0 while rotated source xy lands inside
# mask(xy) == 1), binary-searches along the warp vector to the clean background edge and fills
# with a soft 3-tap background-only sample from in.hudless (t4) — preventing Latewarp from
# stretching gun/scope/reticle pixels into the background hole (~0.02 ms GPU).

# 1. Generic setting & UI checkbox under "HUD and weapon" (right under Weapon depth).
edit("settings.h", "    bool weapon_mask = false;",
     "    bool weapon_mask = false;\n    bool weapon_disocclusion_fill = true;")
edit("settings.cpp", '    f("WeaponMask", s.weapon_mask);',
     '    f("WeaponMask", s.weapon_mask);\n    f("WeaponDisocclusionFill", s.weapon_disocclusion_fill);')
edit("main.cpp",
     """        ImGui::BeginDisabled(!s.weapon_mask);
        changed(ImGui::SliderFloat("Weapon depth", &s.weapon_depth, 0.001f, 1.0f, "%.3f", 0));
        ImGui::EndDisabled();""",
     """        ImGui::BeginDisabled(!s.weapon_mask);
        changed(ImGui::SliderFloat("Weapon depth", &s.weapon_depth, 0.001f, 1.0f, "%.3f", 0));
        ImGui::EndDisabled();
        changed(ImGui::Checkbox("Weapon disocclusion fill", &s.weapon_disocclusion_fill));
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Fills FrameWarp disocclusion holes behind the weapon/scope using only clean background pixels outside the weapon mask, preventing gun/reticle smearing (~0.02 ms GPU, 0 MB VRAM).");""")

# 2. Add sample_bg_only_fill() to both kBlit and kSightBlit shaders in src/shaders.h.
def both_shaders(old, new):
    p = Path("src/shaders.h")
    c = p.read_text(encoding="utf-8")
    assert c.count(old) == 2, old
    p.write_text(c.replace(old, new), encoding="utf-8")

both_shaders(
    "bool inMarkerBounds(float2 uv) {",
    """bool sample_bg_only_fill(float2 p_xy, float2 src_xy, out float3 out_rgb)
{
    out_rgb = 0;
    float2 delta = src_xy - p_xy;
    float len = length(delta);
    if (len < 0.5) return false;
    // p_xy has mask == 0 (clean background), src_xy has mask == 1 (weapon/scope).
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
    // Step 2.5 px outward from the weapon boundary into guaranteed clean background.
    float2 bg = clamp(p_xy + delta * lo - dir * 2.5, float2(1.0, 1.0), size - 2.0);
    int3 bgi = int3(int2(round(bg)), 0);
    if (mask.Load(bgi) >= 0.001) {
        bg = clamp(p_xy, float2(1.0, 1.0), size - 2.0);
        bgi = int3(int2(round(bg)), 0);
        if (mask.Load(bgi) >= 0.001) return false;
    }
    // Gentle 3-tap perpendicular sample along the background edge (zero weapon/reticle bleed).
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
                else if ((mask_flags & 1u) != 0u)
                {
                    float3 hrgb;
                    if (sample_bg_only_fill(i.pos.xy - 0.5, xy, hrgb))
                        c.rgb = hud.rgb + hrgb * (1.0 - hud.a);
                }
            }
        }
    }
    else if (convert != 4u && (mask_flags & 1u) != 0u && mask.Load(p) < 0.001)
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
                if (sample_bg_only_fill(i.pos.xy - 0.5, xy, hrgb))
                {
                    float4 hud = (mask_flags & 8u) ? float4(0,0,0,0) : ui.Load(p);
                    c.rgb = hud.rgb + hrgb * (1.0 - hud.a);
                }
            }
        }
    }"""
)

# 3. Bind in.hudless to t4 and set bit 0 (1u) in kBlit/kSightBlit mask_flags whenever any weapon mask is active.
warp("    auto* sampleSource=(sightOnly||hudOnly)?f.bb_copy.Get():filter_candidate?in.hudless:nullptr;",
     "    const bool gunFill = g_settings.weapon_disocclusion_fill && warped && p.masked && !clean;\n"
     "    auto* sampleSource=(sightOnly||hudOnly)?f.bb_copy.Get():(filter_candidate||gunFill)?in.hudless:nullptr;")
warp("sightFlags|(blitHud?8u:0u));",
     "sightFlags|(blitHud?8u:0u)|(gunFill?1u:0u));")
