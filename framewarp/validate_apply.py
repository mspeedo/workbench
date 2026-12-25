for name in ('direct.inc','direct_hooks.inc','margin.h','validate.h','timer.inc','validate_report.inc'):
    Path("src",name).write_text(insert(name),encoding="utf-8")
warp('constexpr UINT kHeapSize = kRangeBase + kSlots * 12;', '''constexpr UINT kValidateBase = kRangeBase + kSlots * 12;
constexpr UINT kHeapSize = kValidateBase + kSlots * 4;''')
cp_after("warp.cpp","    bool rawValid=false;","    float rawA=0,rawB=0;")
cp_after("warp.cpp","                        f.depth_index = p.present_index;",
         "                        f.rawA=p.cam.lin_a;f.rawB=p.cam.lin_b;")
cp_after("warp.cpp","    struct GunSample {","""        std::shared_ptr<silhouette::Snapshot> raw;
        silhouette::Timer timer;
        unsigned token=0,sw=0,sh=0;
        std::shared_ptr<silhouette::Direct> direct;
        float linA=0,linB=0;
        float cap=0;bool remap=false,inferred=false;""")
warp("                    L->SetPipelineState(g_dev.pso_gun.Get());",insert("validate_record.inc")+"\n                    L->SetPipelineState(g_dev.pso_gun.Get());")
cp_after("warp.cpp","            ++gd::frames;",insert("validate_read.inc"))
cp_after("main.cpp","    const auto& h=gd::hands;",insert("validate_ui.inc"))
edit("shaders.h","#undef R2W_CS_RS",'constexpr const char* kValidate = R2W_CS_RS R"hlsl(\n'+insert("validate.hlsl")+'\n)hlsl";\n#undef R2W_CS_RS')
warp("mask, gun_depth_cs, near_mask", "mask, direct_cs, validate_cs, gun_depth_cs, near_mask")
cp_after("warp.cpp",'                    one(shaders::kMask, "mask", "main", "cs_5_1", g_blobs.mask) &&',
         '                    one(shaders::kValidate, "validate", "main", "cs_5_1", g_blobs.validate_cs) &&')
warp("pso_mask, pso_gun,", "pso_mask, pso_validate, pso_gun,")
cp_after("warp.cpp","    g_dev.pso_gun.Reset();","    g_dev.pso_validate.Reset();")
cp_after("warp.cpp",'    if (FAILED(hr = compute_pso(g_blobs.gun_depth_cs.Get(), g_dev.pso_gun))) return fail("CreateComputePipelineState (gun depth)", hr);',
         '    if (FAILED(hr = compute_pso(g_blobs.validate_cs.Get(), g_dev.pso_validate))) return fail("CreateComputePipelineState (depth validation)", hr);')
cp_after("../tools/check_shaders.cpp",'    ok &= compile(kGunDepth,"gun_depth","main","cs_5_1",gunDepth);',
         '    ComPtr<ID3DBlob> validate;\n    ok &= compile(kValidate,"validate","main","cs_5_1",validate);')

cp_after("warp.cpp",'#include "gun_depth.h"','#include "validate_report.inc"')
cp_after("main.cpp",'#include "weapon_probe.inc"','#include "validate_report.inc"')

edit("shaders.h","#undef R2W_CS_RS",'constexpr const char* kDirect = R2W_CS_RS R"hlsl(\n'+insert("direct.hlsl")+'\n)hlsl";\n#undef R2W_CS_RS')
cp_after("warp.cpp",'                    one(shaders::kMask, "mask", "main", "cs_5_1", g_blobs.mask) &&',
         '                    one(shaders::kDirect, "direct", "main", "cs_5_1", g_blobs.direct_cs) &&')
cp_after("warp.cpp",'    if (FAILED(hr = compute_pso(g_blobs.validate_cs.Get(), g_dev.pso_validate))) return fail("CreateComputePipelineState (depth validation)", hr);',
         '    silhouette::directRoot=g_dev.cs_rs;\n    if (FAILED(hr=compute_pso(g_blobs.direct_cs.Get(),silhouette::directPSO)))return fail("Direct depth PSO",hr);')
cp_after("../tools/check_shaders.cpp",'    ok &= compile(kGunDepth,"gun_depth","main","cs_5_1",gunDepth);',
         '    ComPtr<ID3DBlob> directCode;\n    ok &= compile(kDirect,"direct","main","cs_5_1",directCode);')
