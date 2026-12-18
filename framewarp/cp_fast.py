# Applied after cyberpunk.py and side_bars.py.
def after(file,key,extra):
    edit(file,key,key+"\n"+extra)
after("settings.h","    bool cp_hud = false;","    bool cp_fast = true;\n    bool cp_transmission = false;")
after("settings.cpp",'    f("Cyberpunk2077HUD", s.cp_hud);','    f("CyberpunkFastHUD", s.cp_fast);\n    f("CyberpunkHUDTransmission", s.cp_transmission);')
key='        if (s.cp_hud) ImGui::TextWrapped("Check Advanced'
edit("main.cpp",key,'''        if (s.cp_hud) {
            ImGui::Indent();
            changed(ImGui::Checkbox("Optimized HUD composition", &s.cp_fast));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Combine HUD and rotation filtering during fresh mouse turns. Disable to compare the original HUD fix.");
            if (s.cp_fast) {
                changed(ImGui::Checkbox("Warp translucent HUD backgrounds", &s.cp_transmission));
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Estimate visible scenery under translucent panels during camera turns. Disable if text or icons shimmer.");
            }
            ImGui::Unindent();
        }
'''+key)
after("warp.cpp","    bool cp_failed=false;","    ComPtr<ID3D12PipelineState> cp_fast_pso;\n    bool cp_fast_failed=false;")
after("warp.cpp","    g_dev.cp_pso.Reset(); g_dev.cp_failed=false;","    g_dev.cp_fast_pso.Reset(); g_dev.cp_fast_failed=false;")
after("warp.cpp","    bool cp_active=false;","    bool cp_fast_active=false, cp_transmission_active=false;")
warp("    if (f.cp_active!=cp_enabled) {",'''    if (f.cp_active!=cp_enabled || (cp_enabled && (f.cp_fast_active!=g_settings.cp_fast || f.cp_transmission_active!=g_settings.cp_transmission))) {
        f.cp_fast_active=g_settings.cp_fast;
        f.cp_transmission_active=g_settings.cp_transmission;''')
after("warp.cpp","    UINT args[4]={p.w,p.h,1,0};",'''    const float threshold=g_settings.cp_fast ? (g_settings.cp_transmission ? -1.f : 1.f)*std::max(.001f,g_settings.hud_threshold) : 0.f;
    std::memcpy(&args[3],&threshold,4);''')
edit("shaders.h","uint reservedWord;","float pin_threshold;")
key="groupshared float scores[7*256];"
after("shaders.h",key,insert("transmission.hlsl"))
edit("shaders.h","    if (any(id.xy>=dims)) return;\n    uint mode=decision.Load(0);",'''    uint2 pixel=min(id.xy,dims-1);
    uint mode=decision.Load(0);''')
edit("shaders.h",'''    float3 rgb=mode==255 ? finished.Load(int3(id.xy,0)).rgb :
        encodeScene(scene.Load(int3(id.xy,0)).rgb,mode);
    converted[id.xy]=float4(rgb,1);''','''    float3 c=finished.Load(int3(pixel,0)).rgb;
    float3 rgb=mode==255 ? c : encodeScene(scene.Load(int3(pixel,0)).rgb,mode);
    if (pin_threshold<0) {
        store_pair(gi,rgb,c);
        GroupMemoryBarrierWithGroupSync();
    }
    if (any(id.xy>=dims)) return;
    float pin=1;
    float cutoff=abs(pin_threshold);
    if (cutoff>0) {
        float3 err=abs(rgb-c);
        float d=max(err.r,max(err.g,err.b));
        pin=d>cutoff ? 1 : min(.999,d/cutoff);
        [branch] if (pin_threshold<0 && d>cutoff)
            pin+=background_weight(gi,rgb,c);
    }
    converted[id.xy]=float4(rgb,pin);''')
warp("const uint32_t mode = native ?", "const uint32_t mode = p.cp_src && g_settings.cp_fast ? 4u : native ?")
edit("shaders.h","                [branch] if (mode >= 2) {",'''                [branch] if (mode==4) {
                    if (hudless.Load(int3(p,0)).a>=1) a=1;
                } else if (mode >= 2) {''')
edit("shaders.h","float filter_rotation; };","float filter_rotation; row_major float4x4 cp_reference; };")
edit("shaders.h","numDescriptors=5","numDescriptors=6")
warp("graphics tables cover t0..t4","graphics tables cover t0..t5")
sh=Path("src/shaders.h").read_text(encoding="utf-8")
body=sh[sh.index('                    float3 c00=prior_or_scene.Load'):sh.index('                    c.rgb = hud.rgb + sampled')]
body=body.replace("mask.Load(", "cp_outer(")
key="[RootSignature(RS)]\nfloat4 ps_main(V i)"
edit("shaders.h",key,insert("cp_fast.hlsl").replace("CP_FILTER_BODY",body)+"\n"+key)
warp("bool record_compose(Prep& p,",insert("cp_fast.inc")+"\nbool record_compose(Prep& p,")
warp("    const bool composed = g_fg.on && record_compose(",'''    const bool fused = g_fg.on && timed && target.fresh.marker && cp_fast_ready(p,f,cam);
    const bool composed = g_fg.on && !fused && record_compose(''')
warp("if (g_fg.on && !composed) p.hud_used", "if (g_fg.on && !fused && !composed) p.hud_used")
for i in [1,2]:
    key=f"    write_srv(p.base + kBlitSrv + {i},"
    warp(key,"    if (!fused) "+key.strip())
warp("in.hudless = composed ?", "in.hudless = fused ? f.bb_copy.Get() : composed ?")
warp("in.ui = p.hud_used ?", "in.ui = !fused && p.hud_used ?")
warp("L->SetPipelineState(g_dev.pso_blit.Get());","L->SetPipelineState(fused ? g_dev.cp_fast_pso.Get() : g_dev.pso_blit.Get());")
after("warp.cpp","        if (filter_candidate) barrier(L,in.hudless,kNpsr,kAllSrv);","        if (fused) barrier(L,p.hudless,kNpsr,kAllSrv);")
warp("gpu_at(p.base + kBlitSrv));","gpu_at(p.base + kBlitSrv), true, f.mask_slot);")
after("warp.cpp","        if (filter_candidate) barrier(L,in.hudless,kAllSrv,kNpsr);","        if (fused) barrier(L,p.hudless,kAllSrv,kNpsr);")
after("warp.cpp","        s.matrix_ptr[32]=filtered?1.f:0.f;",'''        if (fused && filtered) {
            static bool seen[2]={};
            if (!seen[p.generated]) {
                seen[p.generated]=true;
                logf(Log::info,"CP2077 fast HUD active (%s)",p.generated?"generated":"real");
            }
        }''')
check="../tools/check_shaders.cpp"
after(check,'    ok &= compile(kBlit, "blit_ps", "ps_main", "ps_5_1", ps);','''    ComPtr<ID3DBlob> cp_fast;
    ok &= compile(kBlit, "cp_fast", "ps_cp", "ps_5_1", cp_fast);''')
key="        hr = gfx_pso(ps.Get(), &f, 1);"
edit(check,key,'''        if (f==DXGI_FORMAT_R10G10B10A2_UNORM)
            ok &= SUCCEEDED(gfx_pso(cp_fast.Get(), &f, 1));
'''+key)
# Cooperatively load the dilated neighbourhood once per real frame tile.
after("shaders.h","groupshared uint g_count;","groupshared uint cp_tile[576];")
key="    if (gi == 0) g_count = 0;\n    GroupMemoryBarrierWithGroupSync();"
edit("shaders.h",key,'''    if (gi == 0) g_count = 0;
    uint span=16+2*radius;
    if (mode==4) {
        int2 origin=int2(id.xy)-int2(gi%16,gi/16)-int(radius);
        for (uint n=gi;n<span*span;n+=256) {
            int2 at=clamp(origin+int2(n%span,n/span),int2(0,0),int2(size)-1);
            cp_tile[n]=hudless.Load(int3(at,0)).a>=1 ? 1u : 0u;
        }
    }
    GroupMemoryBarrierWithGroupSync();''')
edit("shaders.h","if (hudless.Load(int3(p,0)).a>=1) a=1;",
     "if (cp_tile[uint(int(gi/16)+y+r)*span+uint(int(gi%16)+x+r)]!=0) a=1;")
