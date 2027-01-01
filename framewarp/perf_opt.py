"""GPU bandwidth, shader TEX, and CPU worker-thread optimizations. Run after phase4.py."""

# 1. Shaders: lazy HUD-less read in ps_compose + fast mask rejection in ps_main.
path = Path("src/shaders.h")
shader = path.read_text(encoding="utf-8")
def both(old, new):
    global shader
    assert shader.count(old) == 2, old
    shader = shader.replace(old, new)

both("""    [branch] if ((mask_flags & 4u) != 0u) {
        const bool valid = mask_count[mask_slot] <= max_hud_pixels;
        const float3 clean = ui.Load(p).rgb;
        if (!valid) {
            if ((mask_flags & 1u) != 0u && mask_count[mask_slot ^ 1] <= max_hud_pixels) {
                const float pa = marker_hud.Load(p).r;
                Composed fb;
                fb.color = float4(lerp(m.rgb, clean, pa), 1.0);
                fb.ui = float4(m.rgb * pa, pa);
                return fb;
            }
            if ((mask_flags & 2u) != 0u) {
                Composed original;
                original.color = original.ui = float4(m.rgb, 1.0);
                return original;
            }
        }
        const float4 hud_layer = valid ? prior_or_scene.Load(p) : float4(0, 0, 0, 0);
        const float alpha = saturate(abs(hud_layer.a));
        float3 scene = m.rgb;
        if (valid && (mask_flags & 8388608u) == 0u) {
            if ((mask_flags & 8u) != 0u) {
                scene = clean;
            } else if (alpha > 0.001 || any(hud_layer.rgb > 0.001) || mask.Load(p) > 0.5) {
                const float3 rec = max(0.0, (m.rgb - hud_layer.rgb) / max(1.0 - alpha, 0.25));
                scene = lerp(rec, clean, smoothstep(0.60, 0.85, alpha));
            }
        }""",
"""    [branch] if ((mask_flags & 4u) != 0u) {
        const bool valid = mask_count[mask_slot] <= max_hud_pixels;
        if (!valid) {
            if ((mask_flags & 1u) != 0u && mask_count[mask_slot ^ 1] <= max_hud_pixels) {
                const float3 clean = ui.Load(p).rgb;
                const float pa = marker_hud.Load(p).r;
                Composed fb;
                fb.color = float4(lerp(m.rgb, clean, pa), 1.0);
                fb.ui = float4(m.rgb * pa, pa);
                return fb;
            }
            if ((mask_flags & 2u) != 0u) {
                Composed original;
                original.color = original.ui = float4(m.rgb, 1.0);
                return original;
            }
        }
        const float4 hud_layer = valid ? prior_or_scene.Load(p) : float4(0, 0, 0, 0);
        const float alpha = saturate(abs(hud_layer.a));
        float3 scene = m.rgb;
        if (valid && (mask_flags & 8388608u) == 0u) {
            if ((mask_flags & 8u) != 0u) {
                scene = ui.Load(p).rgb;
            } else if (alpha > 0.001 || any(hud_layer.rgb > 0.001) || mask.Load(p) > 0.5) {
                const float3 clean = ui.Load(p).rgb;
                const float3 rec = max(0.0, (m.rgb - hud_layer.rgb) / max(1.0 - alpha, 0.25));
                scene = lerp(rec, clean, smoothstep(0.60, 0.85, alpha));
            }
        }""")

both("""            [branch] if (src.w>1e-6 && all(xy>=0) && all(xy<size-1) && mask.Load(p)<0.001)
            {
                int3 a0=int3(floor(xy),0), a1=a0+int3(1,0,0);
                int3 b0=a0+int3(0,1,0), b1=b0+int3(1,0,0);
                float protected_area=max(max(mask.Load(a0),mask.Load(a1)),max(mask.Load(b0),mask.Load(b1)));
                [branch] if (protected_area<0.001)
                {
                    float2 f=frac(xy);
                    float3 c00=prior_or_scene.Load(a0).rgb;
                    float3 c10=prior_or_scene.Load(a1).rgb;
                    float3 c01=prior_or_scene.Load(b0).rgb;
                    float3 c11=prior_or_scene.Load(b1).rgb;
                    bool use_cr = all(xy>=1.0) && all(xy<size-2.0);
                    if (use_cr)
                    {
                        float outer = max(
                            max(max(mask.Load(a0+int3(-1,0,0)),mask.Load(a0+int3(2,0,0))),
                                max(mask.Load(a0+int3(-1,1,0)),mask.Load(a0+int3(2,1,0)))),
                            max(max(mask.Load(a0+int3(0,-1,0)),mask.Load(a0+int3(1,-1,0))),
                                max(mask.Load(a0+int3(0,2,0)),mask.Load(a0+int3(1,2,0)))));
                        use_cr = outer < 0.001;
                    }
                    float3 sampled;
                    [branch] if (use_cr)
                    {
                        float2 f2=f*f;
                        float2 w0=f*(-0.5+f*(1.0-0.5*f));
                        float2 w1=1.0+f2*(-2.5+1.5*f);
                        float2 w2=f*(0.5+f*(2.0-1.5*f));
                        float2 w3=f2*(-0.5+0.5*f);
                        float2 w12=w1+w2;
                        float2 inv_size=1.0/size;
                        float2 base_pos=floor(xy)+0.5;
                        float2 tc0=(base_pos-1.0)*inv_size;
                        float2 tc3=(base_pos+2.0)*inv_size;
                        float2 tc12=(base_pos+w2/w12)*inv_size;
                        float wt=w12.x*w0.y, wl=w0.x*w12.y, wc=w12.x*w12.y, wr=w3.x*w12.y, wb=w12.x*w3.y;
                        float3 sum=
                            prior_or_scene.SampleLevel(linear_clamp,float2(tc12.x,tc0.y),0).rgb*wt +
                            prior_or_scene.SampleLevel(linear_clamp,float2(tc0.x,tc12.y),0).rgb*wl +
                            prior_or_scene.SampleLevel(linear_clamp,tc12,0).rgb*wc +
                            prior_or_scene.SampleLevel(linear_clamp,float2(tc3.x,tc12.y),0).rgb*wr +
                            prior_or_scene.SampleLevel(linear_clamp,float2(tc12.x,tc3.y),0).rgb*wb;
                        sampled = sum / (wt+wl+wc+wr+wb);
                        float3 lo_b=min(min(c00,c10),min(c01,c11));
                        float3 hi_b=max(max(c00,c10),max(c01,c11));
                        sampled = clamp(sampled,lo_b,hi_b);
                    }
                    else
                    {
                        sampled = lerp(lerp(c00,c10,f.x),lerp(c01,c11,f.x),f.y);
                    }
                    c.rgb = hud.rgb + sampled * (1.0 - hud.a);
                }
                else if (convert == 5u)
                {
                    // Masked bilinear on the 1-px silhouette; mirror away from the weapon
                    // across the disocclusion strip instead of leaving a static unwarped halo.
                    float2 f = frac(xy);
                    float w00 = mask.Load(a0) < 0.001 ? (1.0 - f.x) * (1.0 - f.y) : 0.0;
                    float w10 = mask.Load(a1) < 0.001 ? f.x * (1.0 - f.y) : 0.0;
                    float w01 = mask.Load(b0) < 0.001 ? (1.0 - f.x) * f.y : 0.0;
                    float w11 = mask.Load(b1) < 0.001 ? f.x * f.y : 0.0;""",
"""            const bool no_mask = (mask_flags & 2u) != 0u;
            [branch] if (src.w>1e-6 && all(xy>=0) && all(xy<size-1) && (no_mask || mask.Load(p)<0.001))
            {
                float2 base_f=floor(xy);
                int3 a0=int3(base_f,0), a1=a0+int3(1,0,0);
                int3 b0=a0+int3(0,1,0), b1=b0+int3(1,0,0);
                float2 inv_size=1.0/size;
                bool in_cr=all(xy>=1.0) && all(xy<size-2.0);
                bool clear_4x4=no_mask;
                if (!clear_4x4 && in_cr)
                {
                    // Four 2x2 bilinear taps cover the full 4x4 Catmull-Rom footprint.
                    // Because mask is non-negative R8_UNORM, all 16 texels are 0 iff max < 0.0002.
                    float q0=mask.SampleLevel(linear_clamp,base_f*inv_size,0);
                    float q1=mask.SampleLevel(linear_clamp,(base_f+float2(2.0,0.0))*inv_size,0);
                    float q2=mask.SampleLevel(linear_clamp,(base_f+float2(0.0,2.0))*inv_size,0);
                    float q3=mask.SampleLevel(linear_clamp,(base_f+float2(2.0,2.0))*inv_size,0);
                    clear_4x4=max(max(q0,q1),max(q2,q3))<0.0002;
                }
                float m00=0, m10=0, m01=0, m11=0;
                if (!clear_4x4) { m00=mask.Load(a0); m10=mask.Load(a1); m01=mask.Load(b0); m11=mask.Load(b1); }
                float protected_area=max(max(m00,m10),max(m01,m11));
                [branch] if (protected_area<0.001)
                {
                    float2 f=frac(xy);
                    float3 c00=prior_or_scene.Load(a0).rgb;
                    float3 c10=prior_or_scene.Load(a1).rgb;
                    float3 c01=prior_or_scene.Load(b0).rgb;
                    float3 c11=prior_or_scene.Load(b1).rgb;
                    bool use_cr = in_cr && clear_4x4;
                    float3 sampled;
                    [branch] if (use_cr)
                    {
                        float2 f2=f*f;
                        float2 w0=f*(-0.5+f*(1.0-0.5*f));
                        float2 w1=1.0+f2*(-2.5+1.5*f);
                        float2 w2=f*(0.5+f*(2.0-1.5*f));
                        float2 w3=f2*(-0.5+0.5*f);
                        float2 w12=w1+w2;
                        float2 base_pos=base_f+0.5;
                        float2 tc0=(base_pos-1.0)*inv_size;
                        float2 tc3=(base_pos+2.0)*inv_size;
                        float2 tc12=(base_pos+w2/w12)*inv_size;
                        float wt=w12.x*w0.y, wl=w0.x*w12.y, wc=w12.x*w12.y, wr=w3.x*w12.y, wb=w12.x*w3.y;
                        float3 sum=
                            prior_or_scene.SampleLevel(linear_clamp,float2(tc12.x,tc0.y),0).rgb*wt +
                            prior_or_scene.SampleLevel(linear_clamp,float2(tc0.x,tc12.y),0).rgb*wl +
                            prior_or_scene.SampleLevel(linear_clamp,tc12,0).rgb*wc +
                            prior_or_scene.SampleLevel(linear_clamp,float2(tc3.x,tc12.y),0).rgb*wr +
                            prior_or_scene.SampleLevel(linear_clamp,float2(tc12.x,tc3.y),0).rgb*wb;
                        sampled = sum / (wt+wl+wc+wr+wb);
                        float3 lo_b=min(min(c00,c10),min(c01,c11));
                        float3 hi_b=max(max(c00,c10),max(c01,c11));
                        sampled = clamp(sampled,lo_b,hi_b);
                    }
                    else
                    {
                        sampled = lerp(lerp(c00,c10,f.x),lerp(c01,c11,f.x),f.y);
                    }
                    c.rgb = hud.rgb + sampled * (1.0 - hud.a);
                }
                else if (convert == 5u)
                {
                    // Masked bilinear on the 1-px silhouette; mirror away from the weapon
                    // across the disocclusion strip instead of leaving a static unwarped halo.
                    float2 f = frac(xy);
                    float w00 = m00 < 0.001 ? (1.0 - f.x) * (1.0 - f.y) : 0.0;
                    float w10 = m10 < 0.001 ? f.x * (1.0 - f.y) : 0.0;
                    float w01 = m01 < 0.001 ? (1.0 - f.x) * f.y : 0.0;
                    float w11 = m11 < 0.001 ? f.x * f.y : 0.0;""")

path.write_text(shader, encoding="utf-8")

# 2. Frame depth/mask/compose caching + directRotation compose bypass in warp.cpp.
warp("    ProtectionStats protection;\n};",
"""    ProtectionStats protection;
    bool depth_is_far = false;
    bool depth_inband_valid = false;
    uint32_t depth_inband_index = 0;
    uint64_t depth_gen = 0;
    struct MaskCache {
        uint8_t kind = 0; // 0=none, 1=weapon, 2=near, 3=character
        uint64_t key = 0;
        uint32_t w = 0, h = 0, radius = 0;
        bool flag = false;
        float p0 = 0, p1 = 0, p2 = 0;
        float box[4]{};
    } mask_cache{};
    bool ui_direct_valid = false;
    bool ui_direct_markers = false;
    uint32_t ui_direct_color = 0, ui_direct_mask = 0;
};""")

warp("    int64_t camera_qpc = 0;\n};\nstd::mutex g_depth_mutex;\nDepthEntry g_depth[kDepthEntries];\nint g_depth_latest = -1, g_depth_next = 0;",
"""    int64_t camera_qpc = 0;
    uint64_t serial = 0;
};
std::mutex g_depth_mutex;
DepthEntry g_depth[kDepthEntries];
int g_depth_latest = -1, g_depth_next = 0;
uint64_t g_depth_serial = 0;""")

warp("    e.camera_qpc = camera_qpc;\n    g_depth_latest = k;",
"""    e.camera_qpc = camera_qpc;
    e.serial = ++g_depth_serial;
    g_depth_latest = k;""")

warp("    bool depth_inverted = true;\n    TagEntry sl_depth;",
"""    bool depth_inverted = true;
    uint64_t depth_serial = 0;
    TagEntry sl_depth;""")

warp("            p.depth_inverted = g_depth[k].inverted;\n        }",
"""            p.depth_inverted = g_depth[k].inverted;
            p.depth_serial = g_depth[k].serial;
        }""")

warp("""        f.cp_encoding=CpEncoding{};
        f.last_ui_ok=f.previous_ok=f.color_ok=false;""",
"""        f.cp_encoding=CpEncoding{};
        f.last_ui_ok=f.previous_ok=f.color_ok=false;
        f.ui_direct_valid=false;""")

warp("""        g_frame.nativeHudSuppressed=false;
        g_frame.markerValid=false;""",
"""        g_frame.nativeHudSuppressed=false;
        g_frame.ui_direct_valid=false;
        g_frame.markerValid=false;""")

warp("""    if (p.fg_depth_cached && own_snapshot && f.character_ok) {
        record_copy(L, f.fg_character.Get(), kNpsr, mask, nullptr, kAllSrv);
        p.character_motion = f.character_motion;
        return;
    }""",
"""    if (p.fg_depth_cached && own_snapshot && f.character_ok) {
        if (mask != f.mask.Get() || f.mask_cache.kind != 3 || f.mask_cache.key != f.depth_index) {
            record_copy(L, f.fg_character.Get(), kNpsr, mask, nullptr, kAllSrv);
            if (mask == f.mask.Get()) f.mask_cache = {3, f.depth_index, p.w, p.h, 0, f.character_motion, 0, 0, 0, {}};
        }
        p.character_motion = f.character_motion;
        return;
    }""")

warp("""    L->Dispatch((p.w + 15) / 16, (p.h + 15) / 16, 1);
    barrier(L, mask, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kAllSrv);""",
"""    L->Dispatch((p.w + 15) / 16, (p.h + 15) / 16, 1);
    barrier(L, mask, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kAllSrv);
    if (mask == f.mask.Get())
        f.mask_cache = own_snapshot ? Frame::MaskCache{3, f.depth_index, p.w, p.h, 0, p.character_motion, 0, 0, 0, {}} : Frame::MaskCache{};""")

warp("""    if (p.fg_depth_cached) {
        record_copy(L, f.fg_depth.Get(), kNpsr, depth_target);
        p.depth_source = DepthSource::streamline;
        p.near_o = f.depth_near;
        p.far_o = f.depth_far;
    } else {""",
"""    if (p.fg_depth_cached) {
        if (depth_target != f.depth.Get() || !f.depth_inband_valid || f.depth_inband_index != f.depth_index) {
            record_copy(L, f.fg_depth.Get(), kNpsr, depth_target);
            if (depth_target == f.depth.Get()) {
                f.depth_is_far = false;
                f.depth_inband_valid = true;
                f.depth_inband_index = f.depth_index;
                ++f.depth_gen;
            }
        }
        p.depth_source = DepthSource::streamline;
        p.near_o = f.depth_near;
        p.far_o = f.depth_far;
    } else {""")

warp("""            b[n++] = transition(depth_target, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kNpsr);
            L->ResourceBarrier(n, b);
            if (p.depth_source == DepthSource::streamline) {""",
"""            b[n++] = transition(depth_target, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kNpsr);
            L->ResourceBarrier(n, b);
            if (depth_target == f.depth.Get()) {
                f.depth_is_far = false;
                f.depth_inband_valid = false;
                ++f.depth_gen;
            }
            if (p.depth_source == DepthSource::streamline) {""")

warp("""                        f.depth_index = p.present_index;
                    }
                }
            } else
                s.held[3] = p.depth_tex;
        } else {
            p.depth_source = DepthSource::none;
            struct {
                uint32_t w, h;
                float value;
                uint32_t pad;
            } c{p.w, p.h, 1.0f, 0};
            L->SetPipelineState(g_dev.pso_fill.Get());
            L->SetComputeRoot32BitConstants(0, 4, &c, 0);
            L->SetComputeRootDescriptorTable(1, gpu_at(base + kCovSrv));
            L->SetComputeRootDescriptorTable(2, gpu_at(base + kFillUav));
            barrier(L, depth_target, kNpsr, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            L->Dispatch(gx, gy, 1);
            barrier(L, depth_target, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kNpsr);
        }""",
"""                        f.depth_index = p.present_index;
                        if (depth_target == f.depth.Get()) {
                            f.depth_inband_valid = true;
                            f.depth_inband_index = f.depth_index;
                        }
                    }
                }
            } else
                s.held[3] = p.depth_tex;
        } else {
            p.depth_source = DepthSource::none;
            if (depth_target != f.depth.Get() || !f.depth_is_far) {
                struct {
                    uint32_t w, h;
                    float value;
                    uint32_t pad;
                } c{p.w, p.h, 1.0f, 0};
                L->SetPipelineState(g_dev.pso_fill.Get());
                L->SetComputeRoot32BitConstants(0, 4, &c, 0);
                L->SetComputeRootDescriptorTable(1, gpu_at(base + kCovSrv));
                L->SetComputeRootDescriptorTable(2, gpu_at(base + kFillUav));
                barrier(L, depth_target, kNpsr, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                L->Dispatch(gx, gy, 1);
                barrier(L, depth_target, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kNpsr);
                if (depth_target == f.depth.Get()) {
                    f.depth_is_far = true;
                    f.depth_inband_valid = false;
                    ++f.depth_gen;
                }
            }
        }""")

warp("    if (p.cp_src) cp_convert(p,f,s);",
     "    if (p.cp_src) { f.ui_direct_valid = false; cp_convert(p,f,s); }")

warp("""        ID3D12Resource* dest = g_fg.on ? f.last_ui.Get() : ui_target;""",
"""        ID3D12Resource* dest = g_fg.on ? f.last_ui.Get() : ui_target;
        if (dest == f.ui.Get()) f.ui_direct_valid = false;""")

warp("""        if (write_frac_hud) barrier(L, f.cp_hud.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kAllSrv);""",
"""        if (write_frac_hud) {
            f.ui_direct_valid = false;
            barrier(L, f.cp_hud.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kAllSrv);
        }""")

warp("""    if (p.masked) {
        struct {
            uint32_t w, h, bx, by, ew, eh;
            float threshold;
            uint32_t inverted, radius;
        } c{p.w, p.h, 0, 0, p.depth_w, p.depth_h, g_settings.weapon_depth, p.depth_inverted ? 1u : 0u,
            uint32_t(std::clamp(g_settings.weapon_mask_dilate, 0, 6))};
        L->SetPipelineState(g_dev.pso_mask.Get());
        L->SetComputeRoot32BitConstants(0, 9, &c, 0);
        L->SetComputeRootDescriptorTable(1, gpu_at(base + kMaskSrv));
        L->SetComputeRootDescriptorTable(2, gpu_at(base + kMaskUav));
        barrier(L, mask_target, kAllSrv, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        L->Dispatch(gx, gy, 1);
        barrier(L, mask_target, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kAllSrv);
        s.held[1] = p.depth_tex;
    }""",
"""    if (p.masked) {
        struct {
            uint32_t w, h, bx, by, ew, eh;
            float threshold;
            uint32_t inverted, radius;
        } c{p.w, p.h, 0, 0, p.depth_w, p.depth_h, g_settings.weapon_depth, p.depth_inverted ? 1u : 0u,
            uint32_t(std::clamp(g_settings.weapon_mask_dilate, 0, 6))};
        const bool cached = mask_target == f.mask.Get() && p.depth_serial &&
            f.mask_cache.kind == 1 && f.mask_cache.key == p.depth_serial &&
            f.mask_cache.w == c.ew && f.mask_cache.h == c.eh &&
            f.mask_cache.p0 == c.threshold && f.mask_cache.flag == (c.inverted != 0) &&
            f.mask_cache.radius == c.radius;
        if (!cached) {
            L->SetPipelineState(g_dev.pso_mask.Get());
            L->SetComputeRoot32BitConstants(0, 9, &c, 0);
            L->SetComputeRootDescriptorTable(1, gpu_at(base + kMaskSrv));
            L->SetComputeRootDescriptorTable(2, gpu_at(base + kMaskUav));
            barrier(L, mask_target, kAllSrv, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            L->Dispatch(gx, gy, 1);
            barrier(L, mask_target, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kAllSrv);
            s.held[1] = p.depth_tex;
            if (mask_target == f.mask.Get())
                f.mask_cache = {1, p.depth_serial, c.ew, c.eh, c.radius, c.inverted != 0, c.threshold, 0, 0, {}};
        }
    }""")

warp("""        if (!wb_empty) {
            write_srv(base + kMaskSrv + 0, depth_target, kWarpDepthFormat);
            struct {
                uint32_t w, h;
                float near_o, far_o, limit;
                uint32_t radius;
                uint32_t pad[2];
                float u0, v0, u1, v1;
            } c{p.w, p.h, p.near_o, p.far_o, wb_limit,
                uint32_t(std::clamp(g_settings.near_exclude_dilate, 0, 8)), {0, 0},
                wb_u0, wb_v0, wb_u1, wb_v1};
            L->SetPipelineState(g_dev.pso_near_mask.Get());
        p.nearExclusion=mask_target;
            L->SetComputeRoot32BitConstants(0, 12, &c, 0);
            L->SetComputeRootDescriptorTable(1, gpu_at(base + kMaskSrv));
            L->SetComputeRootDescriptorTable(2, gpu_at(base + kMaskUav));
            barrier(L, mask_target, kAllSrv, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            L->Dispatch(gx, gy, 1);
            barrier(L, mask_target, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kAllSrv);
            p.masked = true;
        }""",
"""        if (!wb_empty) {
            struct {
                uint32_t w, h;
                float near_o, far_o, limit;
                uint32_t radius;
                uint32_t pad[2];
                float u0, v0, u1, v1;
            } c{p.w, p.h, p.near_o, p.far_o, wb_limit,
                uint32_t(std::clamp(g_settings.near_exclude_dilate, 0, 8)), {0, 0},
                wb_u0, wb_v0, wb_u1, wb_v1};
            const bool cached = mask_target == f.mask.Get() && depth_target == f.depth.Get() && f.depth_gen &&
                f.mask_cache.kind == 2 && f.mask_cache.key == f.depth_gen &&
                f.mask_cache.radius == c.radius && f.mask_cache.p0 == c.near_o &&
                f.mask_cache.p1 == c.far_o && f.mask_cache.p2 == c.limit &&
                f.mask_cache.box[0] == c.u0 && f.mask_cache.box[1] == c.v0 &&
                f.mask_cache.box[2] == c.u1 && f.mask_cache.box[3] == c.v1;
            p.nearExclusion = mask_target;
            if (!cached) {
                write_srv(base + kMaskSrv + 0, depth_target, kWarpDepthFormat);
                L->SetPipelineState(g_dev.pso_near_mask.Get());
                L->SetComputeRoot32BitConstants(0, 12, &c, 0);
                L->SetComputeRootDescriptorTable(1, gpu_at(base + kMaskSrv));
                L->SetComputeRootDescriptorTable(2, gpu_at(base + kMaskUav));
                barrier(L, mask_target, kAllSrv, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                L->Dispatch(gx, gy, 1);
                barrier(L, mask_target, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kAllSrv);
                if (mask_target == f.mask.Get())
                    f.mask_cache = {2, f.depth_gen, p.w, p.h, c.radius, false, c.near_o, c.far_o, c.limit, {c.u0, c.v0, c.u1, c.v1}};
            }
            p.masked = true;
        }""")

# Direct-rotation compose bypass when native HUD is already suppressed before FG
# and f.ui is unchanged from the real frame of this MFG group.
warp("bool record_compose(Prep& p, ID3D12Resource* color_target, ID3D12Resource* ui_target, D3D12_RESOURCE_STATES color_rest, const CamParams* markerCam=nullptr) {",
     "bool record_compose(Prep& p, ID3D12Resource* color_target, ID3D12Resource* ui_target, D3D12_RESOURCE_STATES color_rest, const CamParams* markerCam=nullptr, bool allow_direct_bb=false, bool* direct_bb=nullptr) {")

warp("""    // Bit 23 marks pre-FG native HUD suppression (compose-only).
    const unsigned hudFlags=f.nativeHudSuppressed ? 8388608u : 0u;""",
"""    if (allow_direct_bb && direct_bb && cp_frac && f.nativeHudSuppressed && !p.cp_src &&
        !g_overlay_mode && ui_target == f.ui.Get() && f.ui_direct_valid &&
        f.ui_direct_color == f.color_index && f.ui_direct_mask == f.mask_index &&
        f.ui_direct_markers == (p.markerFlags != 0)) {
        *direct_bb = true;
        ++g_fg.composed;
        f.splitHistory = cp_frac && g_settings.cp_hud_fix && cp_engine::markers_active() && p.markerFlags != 0 && ui_target == f.ui.Get();
        if (f.mask_index != p.present_index) ++g_fg.reused;
        return true;
    }
    // Bit 23 marks pre-FG native HUD suppression (compose-only).
    const unsigned hudFlags=f.nativeHudSuppressed ? 8388608u : 0u;""")

warp("""    ++g_fg.composed;
    f.splitHistory=cp_frac && g_settings.cp_hud_fix && cp_engine::markers_active() && p.markerFlags!=0 && ui_target==f.ui.Get();
    if (f.mask_index != p.present_index) ++g_fg.reused;
    return true;""",
"""    if (ui_target == f.ui.Get()) {
        f.ui_direct_valid = cp_frac && f.nativeHudSuppressed && !g_overlay_mode;
        f.ui_direct_color = f.color_index;
        f.ui_direct_mask = f.mask_index;
        f.ui_direct_markers = p.markerFlags != 0;
    }
    ++g_fg.composed;
    f.splitHistory=cp_frac && g_settings.cp_hud_fix && cp_engine::markers_active() && p.markerFlags!=0 && ui_target==f.ui.Get();
    if (f.mask_index != p.present_index) ++g_fg.reused;
    return true;""")

warp("""    st.movement_warped = timed && target.move;
    const bool composed = g_fg.on && record_compose(p, f.gen.Get(), f.ui.Get(), kNpsr, &cam);
    if(gpuTrace)L->EndQuery(s.traceGpu.heap.Get(),D3D12_QUERY_TYPE_TIMESTAMP,2);
    if (g_fg.on && !composed) p.hud_used = false;
    if (g_fg.on && (g_settings.hud_enable || f.cp_active) && !p.hud_used) ++g_fg.bare;
    write_srv(p.base + kBlitSrv + 1, p.hud_used ? f.ui.Get() : nullptr, p.hud_used ? kWarpFormat : DXGI_FORMAT_R8G8B8A8_UNORM);
    write_srv(p.base + kBlitSrv + 2, p.masked ? f.mask.Get() : nullptr, kMaskFormat);

    // Frame Warp.
    WarpInputs in;
    in.out = f.out.Get();
    in.hudless = composed ? f.gen.Get() : p.hud_used ? p.hudless : f.bb_copy.Get();
    in.backbuffer = (composed && (f.cp_active || (f.frac_hud_ok && !f.native_ui)) && f.cp_hud && !p.markerFlags) ? f.bb_copy.Get() : nullptr;
    in.ui = p.hud_used && !p.markerFlags ? f.ui.Get() : nullptr;
    in.depth = f.depth.Get();
    in.mask = p.masked ? f.mask.Get() : nullptr;
    in.matrix = s.matrix.Get();
    in.w = w;
    in.h = h;
    const bool big_ui = frame < g_big_ui_until;  // a menu or another large UI: the frame as the game drew it
    target.rotation_limit = g_settings.fg_rotation_limit;
    target.rotation_only = target.fresh.marker && g_settings.fg_subpixel &&
        !cam.direct && cam.orbit == 0 && g_settings.debug_view == 0;""",
"""    st.movement_warped = timed && target.move;
    const bool big_ui = frame < g_big_ui_until;  // a menu or another large UI: the frame as the game drew it
    target.rotation_limit = g_settings.fg_rotation_limit;
    target.rotation_only = target.fresh.marker && g_settings.fg_subpixel &&
        !cam.direct && cam.orbit == 0 && g_settings.debug_view == 0;
    WarpInputs in;
    View submitted;
    if (!big_ui && timed) {
        const int64_t now = qpc_now();
        in.route = target.fresh.marker ? WarpRoute::live : select_route(cam, h, frame, now, game_aim_elapsed(cam, target, now), [&] {
            int64_t x, y;
            g_input.read(x, y);
            submitted = observe && bench.mode>=6 ? View{0,0,{},true,true} : game_view(now, cam, target, x, y);
            return submitted;
        });
    }
    static ScopeZoomPause s_scope_pause;
    const bool scopePaused = s_scope_pause.update(g_settings.scope_zoom_pause && g_settings.test_yaw == 0.0f,
                                                  cam.vfov, g_settings.scope_zoom_vfov);
    g_scope_zoom_paused.store(scopePaused, std::memory_order_release);
    const bool cpDriving = g_settings.test_yaw == 0.0f && cp_engine::is_driving();
    const bool canWarp = !big_ui && !cpDriving && !scopePaused && timed;
    const bool directRotation = canWarp && in.route == WarpRoute::live && !observe && !cam.missing_subject_depth &&
        g_settings.test_yaw == 0.f &&
        direct_rotation_ready(g_settings.fg_direct_rotation, target.rotation_only, target.move, g_input.last_event_qpc(), qpc_now(), qpc_freq());
    target.direct_rotation = directRotation;
    bool direct_bb = false;
    const bool composed = g_fg.on && record_compose(p, f.gen.Get(), f.ui.Get(), kNpsr, &cam, directRotation, &direct_bb);
    if(gpuTrace)L->EndQuery(s.traceGpu.heap.Get(),D3D12_QUERY_TYPE_TIMESTAMP,2);
    if (g_fg.on && !composed) p.hud_used = false;
    if (g_fg.on && (g_settings.hud_enable || f.cp_active) && !p.hud_used) ++g_fg.bare;
    write_srv(p.base + kBlitSrv + 1, p.hud_used ? f.ui.Get() : nullptr, p.hud_used ? kWarpFormat : DXGI_FORMAT_R8G8B8A8_UNORM);
    write_srv(p.base + kBlitSrv + 2, p.masked ? f.mask.Get() : nullptr, kMaskFormat);

    // Frame Warp.
    in.out = f.out.Get();
    in.hudless = composed ? (direct_bb ? f.bb_copy.Get() : f.gen.Get()) : p.hud_used ? p.hudless : f.bb_copy.Get();
    in.backbuffer = (composed && (f.cp_active || (f.frac_hud_ok && !f.native_ui)) && f.cp_hud && !p.markerFlags) ? f.bb_copy.Get() : nullptr;
    in.ui = p.hud_used && !p.markerFlags ? f.ui.Get() : nullptr;
    in.depth = f.depth.Get();
    in.mask = p.masked ? f.mask.Get() : nullptr;
    in.matrix = s.matrix.Get();
    in.w = w;
    in.h = h;""")

warp("""    View submitted;
    if (!big_ui && timed) {
        const int64_t now = qpc_now();
        in.route = target.fresh.marker ? WarpRoute::live : select_route(cam, h, frame, now, game_aim_elapsed(cam, target, now), [&] {
            int64_t x, y;
            g_input.read(x, y);
            submitted = observe && bench.mode>=6 ? View{0,0,{},true,true} : game_view(now, cam, target, x, y);
            return submitted;
        });
    }
    static ScopeZoomPause s_scope_pause;
    const bool scopePaused = s_scope_pause.update(g_settings.scope_zoom_pause && g_settings.test_yaw == 0.0f,
                                                  cam.vfov, g_settings.scope_zoom_vfov);
    g_scope_zoom_paused.store(scopePaused, std::memory_order_release);
    const bool cpDriving = g_settings.test_yaw == 0.0f && cp_engine::is_driving();
    const bool canWarp = !big_ui && !cpDriving && !scopePaused && timed;
    const bool directRotation = canWarp && in.route == WarpRoute::live && !observe && !cam.missing_subject_depth &&
        g_settings.test_yaw == 0.f &&
        direct_rotation_ready(g_settings.fg_direct_rotation, target.rotation_only, target.move, g_input.last_event_qpc(), qpc_now(), qpc_freq());
    target.direct_rotation = directRotation;
    const bool warped = canWarp && (directRotation || evaluate_latewarp(L, in));""",
"""    const bool warped = canWarp && (directRotation || evaluate_latewarp(L, in));""")

# Pass bit 1 (no_mask) to ps_main when no weapon/near/character mask is bound.
warp("p.markerFlags?(!f.native_ui && !p.scopeCoverage && !f.nativeHudSuppressed):true,p.markerFlags?f.mask_slot:0,false,false,sightFlags|(blitHud?8u:0u));",
     "p.markerFlags?(!f.native_ui && !p.scopeCoverage && !f.nativeHudSuppressed):true,p.markerFlags?f.mask_slot:0,false,!p.masked,sightFlags|(blitHud?8u:0u));")

# 3. Short-circuit hud_capture command-list callbacks when hud_patterns is disabled.
edit("hud_capture.cpp",
     "bool watching() { return g_active.load(std::memory_order_relaxed) && !t_own_commands; }",
     "bool watching() { return g_active.load(std::memory_order_relaxed) && g_settings.enabled && g_settings.hud_enable && g_settings.hud_patterns && !t_own_commands; }")

# 4. Move Win32 gamepad/keyboard polling outside camera::g_mutex in camera.cpp.
edit("camera.cpp",
"""    static int64_t retry[4] = {};
    const int64_t now = qpc_now();
    for (uint32_t i = 0; i < 4; ++i) {
        if (now < retry[i]) continue;
        State s{};
        if (get(i, &s) != 0) {
            retry[i] = now + qpc_freq();
            continue;
        }""",
"""    static std::atomic<int64_t> retry[4]{};
    const int64_t now = qpc_now();
    for (uint32_t i = 0; i < 4; ++i) {
        if (now < retry[i].load(std::memory_order_relaxed)) continue;
        State s{};
        if (get(i, &s) != 0) {
            retry[i].store(now + qpc_freq(), std::memory_order_relaxed);
            continue;
        }""")

edit("camera.cpp",
"""void judge(const Step& step, bool direct) {
    const bool active = gamepad_active() || movement_key_active();""",
"""void judge(const Step& step, bool direct, bool active) {""")

edit("camera.cpp",
     "void step(const FrameCam& a, const FrameCam& b, int64_t dx, int64_t dy, bool aligned) {",
     "void step(const FrameCam& a, const FrameCam& b, int64_t dx, int64_t dy, bool aligned, bool input_active) {")

edit("camera.cpp",
     "    judge(sample, b.ngx);",
     "    judge(sample, b.ngx, input_active);")

edit("camera.cpp",
"""    if (!marker) g_input.read(x, y);
    std::lock_guard<std::mutex> lock(g_mutex);""",
"""    if (!marker) g_input.read(x, y);
    const bool input_active = c.orientation_ok && (gamepad_active() || movement_key_active());
    std::lock_guard<std::mutex> lock(g_mutex);""")

edit("camera.cpp",
     "    if (g_prev.valid) step(g_prev, c, x - g_prev_x, y - g_prev_y, marker == g_prev_marker);",
     "    if (g_prev.valid) step(g_prev, c, x - g_prev_x, y - g_prev_y, marker == g_prev_marker, input_active);")
