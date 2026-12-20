# Reticle capture and composition for the two confirmed shaders.
for name in ("cp_holo.h", "cp_holo.inc", "cp_optic.h"):
    Path("src",name).write_text(insert(name),encoding="utf-8")
cp_after("warp.cpp", '#include "cp_engine.h"', '#include "cp_holo.h"')
cp_after("warp.cpp", "struct Slot {", "    cp_holo::Ref holo[2];")
cp_after("warp.cpp","        s.cp_readback.Reset(); s.cp_pending=false; s.cp_epoch=0;",
         "        for (auto& layer:s.holo) layer.reset();")
cp_after("warp.cpp","    for (auto& r : s.held) r.Reset();","    for (auto& layer:s.holo) layer.reset();")
cp_after("warp.cpp","    stop_latch();\n    wait_idle();\n    release_latewarp(true);","    cp_holo::release();")
cp_after("warp.cpp","    hide_overlay(\"the game recreates its swap chain\");","    cp_holo::heartbeat=0;")
# Eight graphics SRVs fit all three existing eight-descriptor tables.
edit("shaders.h","SRV(t0, numDescriptors=5)", "SRV(t0, numDescriptors=8)")
edit("shaders.h","RootConstants(num32BitConstants=8, b0), CBV(b1,", "RootConstants(num32BitConstants=16, b0), CBV(b1,")
edit("shaders.h","uint max_hud_pixels; uint mask_slot; uint mask_flags; };",
     "uint max_hud_pixels; uint mask_slot; uint mask_flags; float4 autoLine; float4 autoGlass; };")
# Preserve the original pixel program, with the shared graphics root layout.
def blit_source():
    src=Path("src/shaders.h").read_text(encoding="utf-8")
    a=src.index("constexpr const char* kBlit =")
    return src[a:src.index(')hlsl";',a)+7]
plain=blit_source()
edit("shaders.h","float3 srgb_to_linear(float3 c)",insert("cp_holo.hlsl")+"\nfloat3 srgb_to_linear(float3 c)")
edit("shaders.h","    float4 c = warped.Load(p);\n    c.rgb = edge_smear(p.xy, c.rgb);",
     """    float4 c=0;
    [branch] if(convert==4u) c=prior_or_scene.Load(p);
    else { c=warped.Load(p); c.rgb=edge_smear(p.xy,c.rgb); }""")
edit("shaders.h","    const float peak = max(1.0, max(c.r, max(c.g, c.b)));",
     """    [branch] if ((mask_flags & 48u)!=0u) sight_over(c.rgb,p,i.pos.xy/size);
    const float peak = max(1.0, max(c.r, max(c.g, c.b)));""")
sight=blit_source()
edit("shaders.h",sight,plain+"\n"+sight.replace("kBlit =","kSightBlit ="))
warp("""    write_srv(p.base+kBlitSrv+4,filter_candidate?in.hudless:nullptr,filter_candidate?typed_format(in.hudless->GetDesc().Format):typed_format(f.format));
    // The warped picture into the back buffer.
    if (warped) {""",
"""    const bool sightOnly=!warped && sightFlags;
    auto* sampleSource=sightOnly?f.bb_copy.Get():filter_candidate?in.hudless:nullptr;
    write_srv(p.base+kBlitSrv+4,sampleSource,sampleSource?typed_format(sampleSource->GetDesc().Format):typed_format(f.format));
    // Preserve redirected layers even when one MFG slot has no valid warp.
    if (warped || sightOnly) {""")
warp("""        if (filter_candidate) barrier(L,in.hudless,kNpsr,kAllSrv);
        set_blit_params(L, view, filter_candidate?3u:0u, w, h, s.matrix.Get(), gpu_at(p.base + kBlitSrv));
        L->DrawInstanced(3, 1, 0, 0);
        if (filter_candidate) barrier(L,in.hudless,kAllSrv,kNpsr);""",
"""        if (sampleSource) barrier(L,sampleSource,kNpsr,kAllSrv);
        set_blit_params(L,view,sightOnly?4u:filter_candidate?3u:0u,w,h,s.matrix.Get(),gpu_at(p.base+kBlitSrv),
                        true,0,false,false,sightFlags);
        if(sightFlags)L->SetGraphicsRoot32BitConstants(0,8,autoScale,8);
        L->DrawInstanced(3, 1, 0, 0);
        if (sampleSource) barrier(L,sampleSource,kAllSrv,kNpsr);""")
cp_after("../tools/check_shaders.cpp",'#include "../src/shaders.h"','#include "../src/cp_holo.h"')
cp_after("../tools/check_shaders.cpp","    ComPtr<ID3D12RootSignature> cs_rs, gfx_rs;",
"""    {
        namespace h=r2w::cp_holo;
        const auto all=r2w::cp_cal::entireShader;
        auto batch=h::reserve(dev.Get(),0,97,64,32,7,{101,102,6,all,11,0});
        if(!batch || h::appendLayer(0,97,7,64,32,{101,333,12,all,23,10})!=batch ||
           h::appendLayer(0,97,7,64,32,{104,102,6,all,11,0})) return 1;
        auto pane=h::reserve(dev.Get(),1,97,48,24,7,{104,201,768,all,40,0});
        if(!pane || h::appendLayer(1,97,7,48,24,{104,202,36,all,41,20})!=pane ||
           h::appendLayer(1,97,7,64,32,{104,202,36,all,41,20}) ||
           h::appendLayer(1,97,7,48,24,{101,102,6,all,11,0})) return 1;
        if(batch->signature[1]!=333 || pane->signature[1]!=202)return 1;
        h::submitted(7);
        if(h::pending.load() || h::pick(0,97)!=batch || h::pick(1,97)!=pane)return 1;
        h::release();
        auto a=h::reserve(dev.Get(),0,101,64,32,1);
        auto b=h::reserve(dev.Get(),1,101,48,24,2);
        if(!a || !b || h::pick(0,101) || h::pick(1,101)) return 1;
        if(h::appendLayer(1,101,2,48,24,{})!=b || h::appendLayer(1,101,1,48,24,{}))return 1;
        if(h::appendLayer(0,101,1,64,32,{})!=a || h::appendLayer(1,101,1,64,32,{}))return 1;
        if(h::appendLayer(0,101,1,64,32,{1,2,6}))return 1;
        h::submitted(1);
        if(h::appendLayer(0,101,1,64,32,{}))return 1;
        if(h::pick(0,101)!=a || h::pick(1,101) || h::pick(0,100)) return 1;
        h::submitted(2);
        if(h::appendLayer(1,101,2,48,24,{}))return 1;
        if(h::pick(1,101)!=b || h::reserve(dev.Get(),1,101,48,24,2)) return 1;
        auto next=h::reserve(dev.Get(),0,104,64,32,3);
        if(!next || next==a) return 1;
        h::release();
        if(h::pick(0,101)) return 1;
        std::puts("Holo FP16 targets, pairing and lease checks passed");
    }""")

for file in ("cp_fit.h","cp_cal.h","cp_cal.inc","cp_native.h","cp_reference.inc"):
    Path("src",file).write_text(insert(file),encoding="utf-8")
cp_after("warp.cpp","    cp_holo::Ref holo[2];","    cp_cal::Readback calibration;")
cp_after("warp.cpp","        for (auto& layer:s.holo) layer.reset();","        s.calibration={};")
cp_after("warp.cpp","    for (auto& r : s.held) r.Reset();","    calibrationRead(s.calibration);")
warp("bool begin_frame(Prep& p, WarpStatus& st) {", '#include "cp_cal.inc"\n\nbool begin_frame(Prep& p, WarpStatus& st) {')
warp("    L->SetGraphicsRoot32BitConstants(0, 8, &c, 0);", """    L->SetGraphicsRoot32BitConstants(0, 8, &c, 0);
    const UINT emptyScales[8]={};
    L->SetGraphicsRoot32BitConstants(0,8,emptyScales,8);""")

# Prepare compact premultiplied reticle tiles ahead of Latewarp.
Path("src/cp_pack.inc").write_text(insert("cp_pack.inc"),encoding="utf-8")
edit("shaders.h","constexpr const char* kCPScene =", 'constexpr const char* kSightPack = R2W_CS_RS R"hlsl(\n'+insert("cp_pack.hlsl")+'\n)hlsl";\nconstexpr const char* kCPScene =')
edit("../tools/check_shaders.cpp","    ComPtr<ID3DBlob> cp_scene;", '''    ComPtr<ID3DBlob> cp_scene,sight_pack;
    ok &= compile(kSightPack, "sight_pack", "main", "cs_5_1", sight_pack);''')
edit("../tools/check_shaders.cpp","ID3DBlob* cs[] = {cp_scene.Get(),","ID3DBlob* cs[] = {sight_pack.Get(), cp_scene.Get(),")
warp("constexpr UINT kSlotDescriptors = 52;", "constexpr UINT kSightSrv=52, kSightUav=56, kSlotDescriptors=60;")
warp("return local >= kCpUav ||", "return local>=kSightUav || (local>=kCpUav && local<kSightSrv) ||")
cp_after("warp.cpp","struct Frame {", """    ComPtr<ID3D12Resource> sightPacket;
    bool sightReady=false;
    int64_t sightStamp[2]{};
    float sightGains[8]{};""")
cp_after("warp.cpp","    ComPtr<ID3D12PipelineState> cp_pso;", """    ComPtr<ID3D12PipelineState> sight_pso,sightBlit;
    DXGI_FORMAT sightFormat=DXGI_FORMAT_UNKNOWN;""")
cp_after("warp.cpp","    g_dev.cp_pso.Reset(); g_dev.cp_failed=false;",
         "    g_dev.sight_pso.Reset(); g_dev.sightBlit.Reset(); g_dev.sightFormat=DXGI_FORMAT_UNKNOWN;")
Path("src/cp_sight_pso.inc").write_text(insert("cp_sight_pso.inc"),encoding="utf-8")
cp_after("warp.cpp",'#include "cp_cal.inc"', '#include "cp_sight_pso.inc"')
warp("        L->SetPipelineState(g_dev.pso_blit.Get());",
     "        L->SetPipelineState(sightFlags?g_dev.sightBlit.Get():g_dev.pso_blit.Get());")
edit("../tools/check_shaders.cpp",'    ComPtr<ID3DBlob> cp_scene,sight_pack;', """    ComPtr<ID3DBlob> cp_scene,sight_pack,sight_blit;
    ok &= compile(kSightBlit,"sight_blit","ps_main","ps_5_1",sight_blit);""")
cp_after("../tools/check_shaders.cpp","    for (DXGI_FORMAT f : formats) {",
         "        ok &= SUCCEEDED(gfx_pso(sight_blit.Get(), &f, 1));")
cp_after("warp.cpp",'#include "cp_cal.inc"', '#include "cp_pack.inc"')
warp("    View submitted;\n    if (!big_ui && timed) {",'''    unsigned sightFlags=0;
    float autoScale[8]={};
    const bool sightOn=cp_holo::enabled.load();
    const bool sightAvailable=sightOn && f.cp_active && p.by_index && !big_ui && ensureSightPipeline(bbd.Format);
    if(sightAvailable){
        const uint32_t token=p.present_index-(p.generated?1u:0u);
        cp_cal::Optic optic{};
        for(unsigned i=0;i<2;++i){
            auto& layer=s.holo[i];
            layer=cp_holo::pick(i,token);
            if(!layer)continue;
            if(!i && (layer->w!=w || layer->h!=h)){layer.reset();continue;}
            write_srv(p.base+kBlitSrv+5+i,layer->texture.Get(),kWarpFormat);
            optic[i]=layer->signature;
            sightFlags|=16u<<i;
        }
        referenceTick(p,f,s,optic,sightFlags);
        if(sightFlags){
            if(p.hud_used)sightFlags|=64u;
            if(packSight(p,f,s,sightFlags,optic,autoScale))sightFlags|=128u;
        }
    }
    View submitted;
    if (!big_ui && timed) {''')
cp_after("warp.cpp","    const bool warped = !big_ui && timed && evaluate_latewarp(L, in);",
'''    if(sightAvailable && warped && composed){
        cp_holo::outputSize=(uint64_t(w)<<32)|h;
        cp_holo::heartbeat=qpc_now();
    }''')
warp("    if (warped) g_lw.routes.submitted(in.route, frame, qpc_now());",
'''    if(sightFlags&128u)f.sightReady=true;
    if (warped) g_lw.routes.submitted(in.route, frame, qpc_now());''')
# The debug layer checks t7 even when the reticle branch is inactive.
warp("bool init_device(", """void clearSightPacket(UINT index){
    D3D12_SHADER_RESOURCE_VIEW_DESC emptyPacket{};
    emptyPacket.Format=DXGI_FORMAT_R32_TYPELESS;
    emptyPacket.ViewDimension=D3D12_SRV_DIMENSION_BUFFER;
    emptyPacket.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    emptyPacket.Buffer.NumElements=1;
    emptyPacket.Buffer.Flags=D3D12_BUFFER_SRV_FLAG_RAW;
    g_dev.dev->CreateShaderResourceView(nullptr,&emptyPacket,cpu_at(index));
}
bool init_device(""")
warp("        if (uav)\n            write_uav(i, nullptr, DXGI_FORMAT_R32_FLOAT);", """        if ((i<kDepthBase && (i%kSlotDescriptors==kBlitSrv+7 || i%kSlotDescriptors==kComposeSrv+7)) ||
            (i>=kPresBase && (i-kPresBase)%kPSlotDescriptors==7))
            clearSightPacket(i);
        else if (uav)
            write_uav(i, nullptr, DXGI_FORMAT_R32_FLOAT);""")
cp_after("warp.cpp","    calibrationRead(s.calibration);", """    if(s.holo[0] || s.holo[1]){
        const UINT at=slot_index*kSlotDescriptors+kBlitSrv;
        clearSightPacket(at+7);
        for(unsigned i=0;i<2;++i)if(s.holo[i])write_srv(at+5+i,nullptr,kWarpFormat);
    }""")

# Retire submitted resources behind the next successful present fence, without
# waiting or releasing any texture still referenced by an open game list.
cp_after("warp.cpp","    cp_cal::Readback calibration;", """    struct RetiredSight {
        cp_holo::Ref layers[2][6];
        ComPtr<ID3D12Resource> packet;
        ComPtr<ID3D12PipelineState> pack,blit;
    } retiredSight;""")
cp_after("warp.cpp","        s.calibration={};","        s.retiredSight={};")
warp("    calibrationRead(s.calibration);", """    if(s.retiredSight.blit || s.retiredSight.pack)s.retiredSight={};
    if(cp_holo::enabled.load())calibrationRead(s.calibration);
    else if(s.calibration.after)s.calibration={};""")
cp_after("warp.cpp","    if(sightFlags&128u)f.sightReady=true;", """    if(!sightOn && g_dev.sightFormat!=DXGI_FORMAT_UNKNOWN){
        auto& old=s.retiredSight;
        old.packet=std::move(f.sightPacket);
        old.pack=std::move(g_dev.sight_pso);
        old.blit=std::move(g_dev.sightBlit);
        g_dev.sightFormat=DXGI_FORMAT_UNKNOWN;
        f.sightReady=false;
        f.sightStamp[0]=f.sightStamp[1]=0;
        std::lock_guard<std::mutex> guard(cp_holo::lock);
        for(unsigned i=0;i<2;++i)for(unsigned j=0;j<6;++j){
            auto& layer=cp_holo::pool[i][j];
            if(layer && layer->submitted)old.layers[i][j]=std::move(layer);
        }
    }""")

cp_after("warp.cpp","    cp_cal::Readback calibration;", """    cp_cal::Buffer nativeLease;
    bool nativeFinal=false,nativeSent=false;""")
cp_after("warp.cpp",'#include "cp_cal.inc"', '#include "cp_reference.inc"')
cp_after("warp.cpp","        s.calibration={};","        s.nativeLease.Reset();s.nativeSent=false;")
cp_after("warp.cpp","    cp_holo::release();","    cp_cal::pair={};")
cp_after("warp.cpp","    for (auto& r : s.held) r.Reset();", """    if(s.nativeLease){
        if(s.nativeFinal && s.nativeSent && s.nativeLease.Get()==cp_cal::pair.pixels.Get())
            cp_cal::pair.ready=true;
        s.nativeLease.Reset();s.nativeSent=false;s.nativeFinal=false;
    }""")
cp_after("warp.cpp","    if(sightFlags&128u)f.sightReady=true;", """    if(s.nativeLease){
        s.nativeSent=true;
        if(!s.nativeFinal && s.nativeLease.Get()==cp_cal::pair.pixels.Get())cp_cal::pair.clean=true;
    }""")
