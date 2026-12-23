# Reserve t8 (marker HUD) and t9 (6-DoF marker box shifts) on each graphics table. Keep compute tables intact.
for old,new in [('kFillUav = 24','kFillUav = 26'),('kConvSrv = 28','kConvSrv = 30'),
                ('kConvUav = 32','kConvUav = 34'),('kComposeSrv = 36','kComposeSrv = 38'),
                ('kCpSrv=44, kCpUav=48','kCpSrv=48, kCpUav=52'),
                ('kSightSrv=52, kSightUav=56, kSlotDescriptors=60','kSightSrv=56, kSightUav=60, kSlotDescriptors=64'),
                ('kPSlotDescriptors = 8','kPSlotDescriptors = 10'),
                ('kRtvs = kSlots + kPSlots + 2 * kSlots','kRtvs = kSlots + kPSlots + 3 * kSlots')]:
    warp(old,new)
# Production has separate plain and sight variants with a shared root signature.
def both(old,new):
    path=Path("src/shaders.h")
    code=path.read_text(encoding="utf-8")
    assert code.count(old)==2,old
    path.write_text(code.replace(old,new),encoding="utf-8")

both("RootConstants(num32BitConstants=8, b0), CBV", "RootConstants(num32BitConstants=20, b0), CBV")
both("uint mask_slot; uint mask_flags; };",
     "uint mask_slot; uint mask_flags; float4 endpointX, endpointY, markerBounds; };")
both("SRV(t0, numDescriptors=8)", "SRV(t0, numDescriptors=10)")
both("float filter_rotation; };", """float filter_rotation; row_major float4x4 marker_to_ink; float4 cleanX,cleanY,cleanW; };
Texture2D<float4> marker_hud : register(t8);
StructuredBuffer<float4> marker_boxes : register(t9);""")
both("SamplerState linear_clamp : register(s0);", """SamplerState linear_clamp : register(s0);
bool inMarkerBounds(float2 uv) {
    return all(uv>=markerBounds.xy) && all(uv<markerBounds.zw);
}
float4 sampleMarker6Dof(float2 uv, bool useEnd) {
    uint n=(uint)marker_boxes[0].x;
    [branch] if(n==0u) return marker_hud.SampleLevel(linear_clamp,uv,0);
    float4 best=0;
    [loop] for(uint k=0u;k<n;++k) {
        float4 box=marker_boxes[1u+k*2u];
        float4 sh=marker_boxes[2u+k*2u];
        float2 src=uv-(useEnd ? sh.zw : sh.xy);
        if(all(src>=box.xy) && all(src<box.zw)) {
            float4 s=marker_hud.SampleLevel(linear_clamp,src,0);
            if(any(s>0.0001)) { best=s; break; }
        }
    }
    return best;
}
bool markerAt(float2 uv, bool useEnd) {
    [branch] if(!inMarkerBounds(uv)) return false;
    float4 stamp=sampleMarker6Dof(uv,useEnd);
    return stamp.a>=0 && (stamp.a>0.02 || any(stamp.rgb>0.02));
}""")
both("        if (valid) {\n            if ((mask_flags & 8u) != 0u) {\n                scene = clean;\n            } else if (alpha > 0.001 || any(hud_layer.rgb > 0.001) || mask.Load(p) > 0.5) {\n                const float3 rec = max(0.0, (m.rgb - hud_layer.rgb) / max(1.0 - alpha, 0.25));\n                scene = lerp(rec, clean, smoothstep(0.60, 0.85, alpha));\n            }\n        }\n        const float3 ui_rgb = ((mask_flags & 256u) == 0u && valid)\n            ? lerp(hud_layer.rgb, m.rgb, smoothstep(0.95, 0.999, alpha))\n            : hud_layer.rgb;",
     """        if (valid && (mask_flags & 8388608u) == 0u) {
            if ((mask_flags & 8u) != 0u) {
                scene = clean;
            } else if (alpha > 0.001 || any(hud_layer.rgb > 0.001) || mask.Load(p) > 0.5) {
                const float3 rec = max(0.0, (m.rgb - hud_layer.rgb) / max(1.0 - alpha, 0.25));
                scene = lerp(rec, clean, smoothstep(0.60, 0.85, alpha));
            }
        }
        const float3 ui_rgb = ((mask_flags & (256u|8388608u)) == 0u && valid)
            ? lerp(hud_layer.rgb, m.rgb, smoothstep(0.95, 0.999, alpha))
            : hud_layer.rgb;""")
both("        o.ui = float4(ui_rgb, alpha);","""        o.ui = float4(ui_rgb, alpha);
        // For static HUD, output = original + transmission * (warped - clean).
        // Change only the transmission term. Rebase premultiplied RGB on
        // the same real scene so that a zero turn leaves the image intact.
        // Leave the original marker texture and additive-only glow alone.
        uint reduction=(mask_flags>>16)&127u;
        [branch] if(valid && reduction!=0 && alpha>0.0) {
            float amount=reduction>=100u ? 1.0 : float(reduction)*.01*smoothstep(.025,.30,alpha);
            float extra=(1.0-alpha)*amount;
            o.ui.rgb+=extra*clean;
            o.ui.a+=extra;
        }
        // Keep all HUD pixels in the background reconstruction above.
        // Remove only the marker layer from the UI submitted to Latewarp.
        [branch] if ((mask_flags & (256u|32768u)) && valid) {
            bool underHUD=(mask_flags & 32768u)!=0 && alpha>0.0;
            bool isMarker=false;
            bool repairMarker=false;
            [branch] if((mask_flags & 256u)!=0 && inMarkerBounds(i.pos.xy/size)) {
                float4 mkPx=marker_hud.Load(p);
                isMarker=hud_layer.a>=0 && any(mkPx!=0);
                repairMarker=isMarker && (mkPx.a>0.02 || any(mkPx.rgb>0.02));
            }
            if(isMarker) o.ui=0;
            [branch] if((mask_flags & (8u|8388608u))==0 && (underHUD || repairMarker || (mask_flags & 4096u)!=0)) {
                float2 screen=i.pos.xy/size;
                float4 ray=float4(screen*float2(2,-2)+float2(-1,1),.99999,1);
                float w=dot(ray,cleanW);
                float2 uv=float2(dot(ray,cleanX),dot(ray,cleanY))/max(w,1e-6)*float2(.5,-.5)+.5;
                bool repair=underHUD || repairMarker;
                // MFG may carry the old glyph with scene motion or blend
                // the two UI endpoints. Only sample actual glyph coverage.
                [branch] if(mask_flags & 4096u) {
                    repair=repair || markerAt(uv,false);
                    [branch] if(mask_flags & 8192u) {
                        // Compose only: endpointX/Y hold the homography,
                        // strength holds the generated frame fraction.
                        float3 q=float3(ray.xy,1);
                        float z=1+dot(ray.xy,float2(endpointX.w,endpointY.w));
                        float2 xy=float2(dot(q,endpointX.xyz),dot(q,endpointY.xyz));
                        float2 last=xy/max(z,1e-6)*float2(.5,-.5)+.5;
                        repair=repair || markerAt(last,true) || markerAt(lerp(screen,last,strength),false);
                    }
                }
                [branch] if(repair && w>0 && all(uv>=0) && all(uv<1))
                    o.color.rgb=ui.SampleLevel(linear_clamp,uv,0).rgb;
            }
        }""")
both("    const float peak = max(1.0, max(c.r, max(c.g, c.b)));","""    [branch] if (mask_flags & 8u) {
        [branch] if(mask_count[mask_slot]<=max_hud_pixels) {
        float2 mkClip=i.pos.xy/size*float2(2,-2)+float2(-1,1);
        float4 src=mul(mul(float4(mkClip,.99999,1),to_drawn),marker_to_ink);
        float2 uv=src.xy/max(src.w,1e-6)*float2(.5,-.5)+.5;
        float4 item=0;
        [branch] if(src.w>0 && inMarkerBounds(uv)) {
            item=sampleMarker6Dof(uv,false);
        }
        // Keep static HUD in front and preserve additive pixels with zero alpha.
        if(any(item!=0)) {
            float4 fixedHUD=ui.Load(p);
            c.rgb+=item.rgb*(1-saturate(fixedHUD.a))-saturate(item.a)*(c.rgb-fixedHUD.rgb);
            if(debug_view==1) {
                float mp=max(1.0,max(c.r,max(c.g,c.b)));
                float ma=max(saturate(item.a),saturate(max(item.r,max(item.g,item.b))));
                c.rgb=lerp(c.rgb,float3(0,1,0)*mp,0.75*ma);
            }
        }
        }
    }
    const float peak = max(1.0, max(c.r, max(c.g, c.b)));""")
cp_after("warp.cpp","    ComPtr<ID3D12Resource> cp_readback;","""    ComPtr<ID3D12Resource> marker_boxes;
    float* marker_boxes_ptr = nullptr;""")
cp_after("warp.cpp","        write_matrix(s.matrix_ptr, CamParams{}, 0, 0);\n        s.fence_value = 0;\n        s.active = false;","""        s.marker_boxes = make_buffer(129 * 16, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ,
                                     L"CP2077 marker 6-DoF boxes");
        if (s.marker_boxes) {
            void* mb = nullptr;
            if (SUCCEEDED(s.marker_boxes->Map(0, &none, &mb)) && mb) {
                s.marker_boxes_ptr = static_cast<float*>(mb);
                std::memset(mb, 0, 129 * 16);
            }
        }""")
cp_after("warp.cpp","    ComPtr<ID3D12Resource> cp_color,cp_hud,cp_mode;","""    ComPtr<ID3D12Resource> markerHUD;
    float markerBounds[4]{};
    struct MarkerBox6Dof { float u0,v0,u1,v1,wx,wy,wz; bool hasWorld; };
    MarkerBox6Dof markerBoxes[64]{};
    unsigned markerBoxCount=0;
    bool markerValid=false;
    unsigned splitEpoch=0;
    uint32_t markerToken=0;
    camera::Pose markerPose{};
    cp_engine::MarkerCamera markerUI{};
    float markerYaw=0,markerPitch=0;""")
cp_after("warp.cpp","        f.cp_active=cp_enabled;", "        f.markerValid=false;")
cp_after("warp.cpp","    ComPtr<ID3D12Resource> cp_src;", "    unsigned markerFlags=0,markerCandidates=0,markerBoxes=0,markerStage=0,markerSource=0,markerAvailable=0;\n    float markerBounds[4]{};")
# Prep is local to this presentation. Never borrow a previous mask or a
# generic character mask when the first-person depth pass did not run.
cp_after("warp.cpp","    unsigned markerFlags=0,markerCandidates=0,markerBoxes=0,markerStage=0,markerSource=0,markerAvailable=0;",
         "    ID3D12Resource* nearExclusion=nullptr;")
cp_after("warp.cpp","        L->SetPipelineState(g_dev.pso_near_mask.Get());",
         "        p.nearExclusion=mask_target;")
Path("src/cp_native_hud.inc").write_text(insert("cp_native_hud.inc"),encoding="utf-8")
Path("src/cp_marker_layer.inc").write_text(insert("cp_marker_layer.inc"),encoding="utf-8")
warp("void cp_select(Prep& p,Frame& f) {", '#include "cp_native_hud.inc"\n\nvoid cp_select(Prep& p,Frame& f) {')
warp("""            p.cp_src=tag.res;
            p.hudless=f.cp_color.Get();
            p.hud_match=2;
            ++g_fg.tag_copied;
        }""",
     """            p.cp_src=tag.res;
            p.hudless=f.cp_color.Get();
            p.hud_match=2;
            ++g_fg.tag_copied;
        } else if (cp_native_hud::is_suppressed() && cp_native_hud::current(p.w,p.h) &&
                   f.bb_copy && ensure_cp_scene(f,p.cp_direct)) {
            p.cp_src=f.bb_copy;
            p.hudless=f.cp_color.Get();
            p.hud_match=2;
            ++g_fg.tag_copied;
        }""")
warp("if(seen && ms_since(seen)<100.0 && ensure_fg_snapshots()) cp_select(p,f);",
     "if(((seen && ms_since(seen)<100.0) || cp_native_hud::is_suppressed()) && ensure_fg_snapshots()) cp_select(p,f);")
warp("write_srv(p.base+kCpSrv,p.cp_src.Get(),kWarpFormat);",
     "write_srv(p.base+kCpSrv,p.cp_src.Get(),p.cp_src.Get()==f.bb_copy.Get()?typed_format(f.format):kWarpFormat);")
warp("bool record_compose(Prep& p,", '#include "cp_marker_layer.inc"\n\nbool record_compose(Prep& p,')
cp_after("warp.h","extern Warp g_warp;","void native_hud_events(bool add);")
cp_after("main.cpp","            cp_sight::events(true);","            native_hud_events(true);")
cp_after("main.cpp","            cp_sight::events(false);","            native_hud_events(false);")
warp("void Warp::on_destroy_device(reshade::api::device* device) {",
     "void native_hud_events(bool add) { cp_native_hud::events(add); }\n\nvoid Warp::on_destroy_device(reshade::api::device* device) {\n    cp_native_hud::reset();")
cp_after("warp.cpp","    const bool real_hudless = p.cp_src != nullptr;","""    float markerEnd[8]{};
    if(p.cp_src) f.markerValid=false;
    if(cp_frac && markerCam && p.by_index && !g_overlay_mode && g_settings.debug_view!=2 &&
       g_settings.cp_world_markers && cp_engine::markers_active()) {
        p.markerStage=1;
        if(p.cp_src && p.cam_match==2 && p.cam.index==p.present_index) captureMarkerHUD(p,f);
        if(f.markerValid)p.markerStage=5;
        if(f.markerValid && f.markerToken==f.color_index && f.mask_index==f.color_index &&
           (p.cp_src || (p.generated && p.present_index==f.markerToken+1)) &&
           markerCamera(p.slot->matrix_ptr,*markerCam,f,p)) {
            uploadMarkerParallax(p.slot->marker_boxes_ptr,p.markerBounds,*markerCam,f,p);
            p.markerStage=6;
            p.markerFlags=256u;
            if(p.generated && !f.nativeHudSuppressed) {
                p.markerFlags|=4096u;
                if(markerEndpoint(markerEnd,f,p)) p.markerFlags|=8192u;
            }
            g_dev.dev->CreateShaderResourceView(f.mask_count.Get(), &count, cpu_at(p.base+kBlitSrv+3));
        }
    }
    // Apply the same coverage decision to extraction and final marker redraw.
    p.scopeCoverage=CpEncoding::scopeCoverage(cp_frac && f.scopeMask && g_settings.cp_reticle && p.by_index,
        f.scopeIndex,f.mask_index,f.color_index,p.present_index,p.generated);
    // Compose-only bits 16..23, never passed to the final marker draw.
    unsigned hudFlags=0u;
    if(f.nativeHudSuppressed) {
        hudFlags=8388608u;
    } else {
        hudFlags=frac_hud && markerCam ? (unsigned(g_settings.cp_contours)<<16) : 0u;
        if(frac_hud && p.generated && markerCam && p.by_index && f.color_index+1==p.present_index &&
           f.mask_index==f.color_index && g_settings.cp_clean_hud &&
           (p.markerFlags || staticHudCamera(p.slot->matrix_ptr,*markerCam)))
            hudFlags|=32768u;
    }
    // Compose t5 and final blit t5 live in separate descriptor tables.
    auto* exclusion=(hudFlags & 32768u) && p.cp_direct ? p.nearExclusion : nullptr;
    if(exclusion)hudFlags|=16384u;
    write_srv(table+5,exclusion,kMaskFormat);
    write_srv(table+8, p.markerFlags ? f.markerHUD.Get() : (frac_hud && previous ? f.previous_ui.Get() : nullptr),
              p.markerFlags ? kWarpFormat : kMaskFormat);
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC mbox{};
        mbox.Format=DXGI_FORMAT_UNKNOWN;
        mbox.ViewDimension=D3D12_SRV_DIMENSION_BUFFER;
        mbox.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        mbox.Buffer.NumElements=129;
        mbox.Buffer.StructureByteStride=16;
        g_dev.dev->CreateShaderResourceView(p.markerFlags && p.slot->marker_boxes ? p.slot->marker_boxes.Get() : nullptr, &mbox, cpu_at(table+9));
    }""")
# When splitting markers, composite static HUD once in the final blit.
warp("    in.ui = p.hud_used ? f.ui.Get() : nullptr;",
     "    in.ui = p.hud_used && !p.markerFlags ? f.ui.Get() : nullptr;")
# ps_main bit 3 selects the marker composite. Bits 8..31 encode reticle nits.
both("        float4 hud = ui.Load(p);",
     "        float4 hud = (mask_flags & 8u) ? float4(0,0,0,0) : ui.Load(p);")
sight_call="    [branch] if ((mask_flags & 48u)!=0u) sight_over(c.rgb,p,i.pos.xy/size);"
edit("shaders.h",sight_call,"")
marker_start="    [branch] if (mask_flags & 8u) {"
both(marker_start, """    // Fixed screen coordinates, premultiplied PQ including zero-alpha glow.
    [branch] if(mask_flags & 8u) {
        float4 stationary=ui.Load(p);
        c.rgb=stationary.rgb+c.rgb*(1-saturate(stationary.a));
    }
"""+marker_start)
# Only the sight variant contains sight_over. Draw the marker last in both variants.
path=Path("src/shaders.h")
plain,sight=path.read_text(encoding="utf-8").split("constexpr const char* kSightBlit =")
# Only kBlit compiles ps_compose. Keep the sight variant's t5 for its outline.
decl="Texture2D<float4> marker_hud : register(t8);"
repair="                bool repair=underHUD || repairMarker;"
assert plain.count(decl)==plain.count(repair)==1
plain=plain.replace(decl,decl+"\nTexture2D<float> clean_exclusion : register(t5);")
plain=plain.replace(repair,"""                // Keep the ordinary generated-frame reconstruction at the
                // weapon and wherever the rotated sample would copy it into
                // the world. The independent marker repairs below still run.
                [branch] if(underHUD && !isMarker && (mask_flags & 16384u)!=0) {
                    underHUD=clean_exclusion.Load(p)<0.5;
                    [branch] if(underHUD && w>0 && all(uv>=0) && all(uv<1))
                        underHUD=clean_exclusion.SampleLevel(linear_clamp,uv,0)==0;
                }
"""+repair)
assert sight.count(marker_start)==1
path.write_text(plain+"constexpr const char* kSightBlit ="+sight.replace(marker_start,sight_call+"\n"+marker_start),encoding="utf-8")
warp("in.backbuffer = (composed && (f.cp_active || (f.frac_hud_ok && !f.native_ui)) && f.cp_hud)",
     "in.backbuffer = (composed && (f.cp_active || (f.frac_hud_ok && !f.native_ui)) && f.cp_hud && !p.markerFlags)")
warp("gpu_at(table), !f.native_ui, f.mask_slot, previous, g_overlay_mode,",
     "gpu_at(table), !f.native_ui && !p.scopeCoverage, f.mask_slot, previous, g_overlay_mode,")
warp("frac_hud ? (4u | (real_hudless ? 8u : 0u))", "frac_hud ? (4u | hudFlags | p.markerFlags | (real_hudless ? 8u : 0u))")
cp_after("warp.cpp","frac_hud ? (4u | hudFlags | p.markerFlags | (real_hudless ? 8u : 0u)) : 0u);",
         """    if(p.markerFlags) L->SetGraphicsRoot32BitConstants(0,4,p.markerBounds,16);
    if(p.markerFlags & 8192u) {
        L->SetGraphicsRoot32BitConstants(0,8,markerEnd,8);
        L->SetGraphicsRoot32BitConstants(0,1,&p.fg_t,4);
    }""")
cp_after("warp.cpp","    if (const char* skip = skip_reason(foreground)) {",
         "        cp_native_hud::pause();")
cp_after("warp.cpp","    const bool warped = !big_ui && timed && evaluate_latewarp(L, in);",
         "    if (warped && composed) cp_native_hud::note_active();")
edit("shaders.h",
     "    float4 c = warped.Load(p);\n    c.rgb = edge_smear(p.xy, c.rgb);",
     "    float4 c = 0;\n    [branch] if (convert == 4u) c = prior_or_scene.Load(p);\n    else { c = warped.Load(p); c.rgb = edge_smear(p.xy, c.rgb); }")
cp_after("warp.cpp","    const bool sightOnly=!warped && sightFlags;", """
    const bool hudFallback=f.nativeHudSuppressed && f.ui && (composed || f.last_ui_ok);
    const bool hudOnly=!warped && hudFallback;
    if((!warped && !hudOnly) || !composed) p.markerFlags=0;
    if(hudFallback && !p.hud_used)
        write_srv(p.base+kBlitSrv+1,f.ui.Get(),kWarpFormat);
    const bool blitHud=p.markerFlags || hudFallback;
    write_srv(p.base+kBlitSrv+8,p.markerFlags?f.markerHUD.Get():nullptr,kWarpFormat);
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC mbox{};
        mbox.Format=DXGI_FORMAT_UNKNOWN;
        mbox.ViewDimension=D3D12_SRV_DIMENSION_BUFFER;
        mbox.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        mbox.Buffer.NumElements=129;
        mbox.Buffer.StructureByteStride=16;
        g_dev.dev->CreateShaderResourceView(p.markerFlags && s.marker_boxes ? s.marker_boxes.Get() : nullptr, &mbox, cpu_at(p.base+kBlitSrv+9));
    }
""")
warp("auto* sampleSource=sightOnly?f.bb_copy.Get():filter_candidate?in.hudless:nullptr;",
     "auto* sampleSource=(sightOnly||hudOnly)?f.bb_copy.Get():filter_candidate?in.hudless:nullptr;")
warp("if (warped || sightOnly) {", "if (warped || sightOnly || hudOnly) {")
warp("set_blit_params(L,view,sightOnly?4u:filter_candidate?3u:0u,w,h,s.matrix.Get(),gpu_at(p.base+kBlitSrv),",
     "set_blit_params(L,view,(sightOnly||hudOnly)?4u:filter_candidate?3u:0u,w,h,s.matrix.Get(),gpu_at(p.base+kBlitSrv),")
warp("                        true,0,false,false,sightFlags);",
     "                        p.markerFlags?(!f.native_ui && !p.scopeCoverage):true,p.markerFlags?f.mask_slot:0,false,false,sightFlags|(blitHud?8u:0u));")
cp_after("warp.cpp","sightFlags|(blitHud?8u:0u));",
         """        if(p.markerFlags) L->SetGraphicsRoot32BitConstants(0,4,p.markerBounds,16);
        else if(blitHud) { const float noBox[4]={1,1,0,0}; L->SetGraphicsRoot32BitConstants(0,4,noBox,16); }""")
# Stay below MSVC's limit per raw string literal.
both("Composed ps_compose(V i)",')hlsl"\nR"hlsl(Composed ps_compose(V i)')

# ps_main now reads the coverage count at t3 and 6-DoF marker boxes at t9. Static descriptor
# validation checks their types even when the marker branch is off (including presenter).
warp("        if ((i<kDepthBase && (i%kSlotDescriptors==kBlitSrv+7",
"""        if ((i<kDepthBase && (i%kSlotDescriptors==kBlitSrv+3 || i%kSlotDescriptors==kComposeSrv+3)) ||
            (i>=kPresBase && (i-kPresBase)%kPSlotDescriptors==3)) {
            D3D12_SHADER_RESOURCE_VIEW_DESC empty{};
            empty.Format=DXGI_FORMAT_R32_UINT;
            empty.ViewDimension=D3D12_SRV_DIMENSION_BUFFER;
            empty.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            empty.Buffer.NumElements=2;
            dev->CreateShaderResourceView(nullptr,&empty,cpu_at(i));
        } else if ((i<kDepthBase && (i%kSlotDescriptors==kBlitSrv+9 || i%kSlotDescriptors==kComposeSrv+9)) ||
                   (i>=kPresBase && (i-kPresBase)%kPSlotDescriptors==9)) {
            D3D12_SHADER_RESOURCE_VIEW_DESC empty{};
            empty.Format=DXGI_FORMAT_UNKNOWN;
            empty.ViewDimension=D3D12_SRV_DIMENSION_BUFFER;
            empty.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            empty.Buffer.NumElements=129;
            empty.Buffer.StructureByteStride=16;
            dev->CreateShaderResourceView(nullptr,&empty,cpu_at(i));
        } else if ((i<kDepthBase && (i%kSlotDescriptors==kBlitSrv+7""")

# Use the very same horizontal basis and measured handedness as camera::motion_at.
cp_after("camera.h","Pose pose_of(const FrameCam& c);",
         "bool marker_delta(const Pose& a,const Pose& b,float& yaw,float& pitch);")
edit("camera.cpp","Pose pose_of(const FrameCam& c) {","""bool marker_delta(const Pose& a,const Pose& b,float& yaw,float& pitch) {
    if(!a.ok || !b.ok || a.ngx || b.ngx || a.axis!=b.axis || a.up_side!=b.up_side ||
       b.t<a.t || b.t-a.t>qpc_freq()/10 || dot3(a.fwd,b.fwd)<.92f || dot3(a.right,b.right)<.92f)
        return false;
    Sample sample{};
    std::memcpy(sample.fwd,b.fwd,sizeof(sample.fwd));
    sample.pitch=b.pitch;
    const float sign=g_sens_yaw_n.load()>=5 && g_sens_yaw.load()<0.f ? -1.f : 1.f;
    const Rel r=relative(a,sample,sign,false,0);
    yaw=r.yaw;
    pitch=r.pitch;
    return std::isfinite(yaw) && std::isfinite(pitch);
}

Pose pose_of(const FrameCam& c) {""")
warp("ID3D12Resource* ui_target, D3D12_RESOURCE_STATES color_rest) {",
     "ID3D12Resource* ui_target, D3D12_RESOURCE_STATES color_rest, const CamParams* markerCam=nullptr) {")
warp("record_compose(p, f.gen.Get(), f.ui.Get(), kNpsr)", "record_compose(p, f.gen.Get(), f.ui.Get(), kNpsr, &cam)")

# The previous split contains only stationary HUD at screen coordinates.
# Read it before compose overwrites f.ui. Never use an unsplit UI as history.
cp_after("warp.cpp","    bool markerValid=false;", "    bool splitHistory=false;\n    bool nativeHudSuppressed=false;")
cp_after("warp.cpp","    ++g_fg.composed;", "    f.splitHistory=cp_frac && g_settings.cp_world_markers && cp_engine::markers_active() && p.markerFlags!=0 && ui_target==f.ui.Get();")
cp_after("warp.cpp","    s.held[0]=p.cp_src;", """    const unsigned ownerEpoch=cp_engine::marker_epoch();
    const bool reuseStatic=ownerEpoch==f.splitEpoch && g_fg.on && f.splitHistory && f.markerValid && f.markerToken==f.color_index && f.ui &&
        f.color_ok && f.last_ui_ok && f.mask_index==f.color_index &&
        p.present_index==f.color_index+1u && ms_since(f.color_time)<100.0 &&
        g_settings.cp_world_markers && cp_engine::markers_active();
    f.splitEpoch=ownerEpoch;
    f.splitHistory=false;
    cp_native_hud::note_convert(p.w,p.h);
    ID3D12Resource* nativeHud=cp_native_hud::current(p.w,p.h);
    const bool nativeSuppressed=nativeHud && cp_native_hud::is_suppressed();
    f.nativeHudSuppressed=nativeSuppressed;
    const uint32_t hudNits=uint32_t(std::clamp(g_settings.cp_hud_nits,80,1000));
    write_srv(p.base+kCpSrv+2,reuseStatic?f.ui.Get():nullptr,kWarpFormat);
    write_srv(p.base+kCpSrv+3,nativeHud,nativeSuppressed?DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:DXGI_FORMAT_R8G8B8A8_UNORM);
    L->SetComputeRoot32BitConstant(0,(reuseStatic?1u:0u)|(nativeHud?2u:0u)|(nativeSuppressed?4u:0u)|(hudNits<<8u),4);""")
edit("shaders.h","uint probe; float pin_threshold;", "uint probe; float pin_threshold; uint reuseStatic;")
cp_after("shaders.h","Texture2D<float4> finished : register(t1);",
         "Texture2D<float4> previousHUD : register(t2);\nTexture2D<float4> nativeHUD : register(t3);")
edit("shaders.h","""    float3 rgb=mode==255 ? fin : encodeScene(scene.Load(int3(id.xy,0)).rgb,mode);
    float alpha=0;
    float3 hud_rgb=0;
    if (mode!=255) {""","""    float3 rgb=fin;
    float alpha=0;
    float3 hud_rgb=0;
    [branch] if((reuseStatic & 4u)!=0u) {
        uint nw,nh;
        nativeHUD.GetDimensions(nw,nh);
        if(nw>0u && nh>0u) {
            float2 uv=(float2(id.xy)+0.5)/float2(dims);
            float cx=uv.x-0.5, cy2=(uv.y-0.5)*2.0;
            float2 d=float2(uv.x-(cy2*cy2)*cx*0.009017, uv.y-(cx*cx*2.0)*cy2*0.084242);
            if(all(d>=0.0) && all(d<=1.0)) {
                float2 fxy=d*float2(nw,nh)-0.5;
                int2 b0=clamp(int2(floor(fxy)),int2(0,0),int2(nw-1u,nh-1u));
                int2 b1=min(b0+int2(1,1),int2(nw-1u,nh-1u));
                float2 fr=saturate(fxy-float2(b0));
                float4 n00=nativeHUD.Load(int3(b0.x,b0.y,0));
                float4 n10=nativeHUD.Load(int3(b1.x,b0.y,0));
                float4 n01=nativeHUD.Load(int3(b0.x,b1.y,0));
                float4 n11=nativeHUD.Load(int3(b1.x,b1.y,0));
                float4 nhv=lerp(lerp(n00,n10,fr.x),lerp(n01,n11,fr.x),fr.y);
                alpha=saturate(nhv.a);
                if(alpha>0.0005 || any(nhv.rgb>0.0005)) {
                    float3 straight=alpha>0.0005 ? nhv.rgb/alpha : nhv.rgb;
                    if(mode==7u) {
                        hud_rgb=alpha>0.0005 ? encodeSRGB(straight*2.0)*alpha : encodeSRGB(nhv.rgb*2.0);
                    } else {
                        const float3x3 bt709_to_2020=float3x3(0.627404,0.329283,0.043313,
                            0.069097,0.919540,0.011363,0.016391,0.088013,0.895596);
                        float nits=float((reuseStatic>>8u)&2047u)*2.0;
                        float3 lin2020=mul(bt709_to_2020,max(straight,0.0))*nits;
                        hud_rgb=alpha>0.0005 ? encodePQ(lin2020)*alpha : encodePQ(lin2020);
                    }
                }
            }
        }
    } else {
        rgb=mode==255 ? fin : encodeScene(scene.Load(int3(id.xy,0)).rgb,mode);
        if (mode!=255) {""")
edit("shaders.h","        if (alpha>0.001) {","""        [branch] if((reuseStatic & 2u)!=0u) {
            uint nw,nh;
            nativeHUD.GetDimensions(nw,nh);
            if(nw>0u && nh>0u) {
                float2 uv=(float2(id.xy)+0.5)/float2(dims);
                float cx=uv.x-0.5, cy2=(uv.y-0.5)*2.0;
                float2 d=float2(uv.x-(cy2*cy2)*cx*0.009017, uv.y-(cx*cx*2.0)*cy2*0.084242);
                float2 fxy=d*float2(nw,nh)-0.5;
                int2 b0=clamp(int2(floor(fxy)),int2(0,0),int2(nw-1u,nh-1u));
                int2 b1=min(b0+int2(1,1),int2(nw-1u,nh-1u));
                float2 fr=saturate(fxy-float2(b0));
                float a00=nativeHUD.Load(int3(b0.x,b0.y,0)).a;
                float a10=nativeHUD.Load(int3(b1.x,b0.y,0)).a;
                float a01=nativeHUD.Load(int3(b0.x,b1.y,0)).a;
                float a11=nativeHUD.Load(int3(b1.x,b1.y,0)).a;
                float nativeA=lerp(lerp(a00,a10,fr.x),lerp(a01,a11,fr.x),fr.y);
                alpha=max(alpha,nativeA);
            }
        }
        if (alpha>0.001) {""")
edit("shaders.h","    converted[id.xy]=float4(rgb,alpha);","    }\n    converted[id.xy]=float4(rgb,alpha);")
edit("shaders.h","    hud_out[id.xy]=float4(hud_rgb,alpha);","""    // previousHUD holds only stationary HUD from the immediately preceding split
    // frame (guarded by ownerEpoch and frame continuity). Keep static HUD pinned
    // even when cp_contours rebases previousHUD on a moving scene.
    [branch] if((reuseStatic & 1u)!=0u && (alpha>.001 || any(hud_rgb>.002))) {
        float4 oldHUD=previousHUD.Load(int3(id.xy,0));
        if(oldHUD.a>.01 || any(oldHUD.rgb>.01))
            alpha=-max(alpha,0.0002);
    }
    hud_out[id.xy]=float4(hud_rgb,alpha);""")
both("saturate(hud_layer.a)", "saturate(abs(hud_layer.a))")
# Exclude static taps before interpolation to avoid dragging a coloured edge.
both("float4 sampleMarker6Dof(float2 uv, bool useEnd) {","""float4 markerTap(int2 xy) {
    float4 v=marker_hud.Load(int3(xy,0));
    return v.a<0 ? 0 : v;
}
float4 markerSample(float2 uv) {
    float2 xy=uv*size-.5;
    int2 base=int2(floor(xy));
    float2 t=frac(xy);
    return lerp(lerp(markerTap(base),markerTap(base+int2(1,0)),t.x),
                lerp(markerTap(base+int2(0,1)),markerTap(base+int2(1,1)),t.x),t.y);
}
float4 sampleMarker6Dof(float2 uv, bool useEnd) {""")
both("return marker_hud.SampleLevel(linear_clamp,uv,0);","return markerSample(uv);")
both("float4 s=marker_hud.SampleLevel(linear_clamp,src,0);","float4 s=markerSample(src);")
