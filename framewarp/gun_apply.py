Path("src/gun_depth.h").write_text(insert("gun_depth.h"),encoding="utf-8")
cp_after("main.cpp","            const cp_engine::Status cs = cp_engine::status();",insert("gun_panel.inc"))
cp_after("warp.cpp",'#include "silhouette.h"','#include "gun_depth.h"')
cp_after("warp.cpp","    silhouette::Ref silhouettes[7];","""    struct GunSample {
        ComPtr<ID3D12Resource> hist,readback;
        uint64_t oldFence=0;
        unsigned batch=0;float cutoff=0;int64_t recorded=0;
        bool pending=false;
    } measure;""")
cp_after("warp.cpp","        s.stats.Reset();","        s.measure=Slot::GunSample{};")
warp("bool begin_frame(Prep& p, WarpStatus& st) {",insert("gun_measure.inc")+"\nbool begin_frame(Prep& p, WarpStatus& st) {")
warp("    read_depth_probes(slot_index, done);","    if(done!=UINT64_MAX)finishGunSample(s);\n    read_depth_probes(slot_index, done);")
cp_after("warp.cpp","    // 5. Weapon mask from the DLSS depth.", "    float measureBox[5]{};")
cp_after("warp.cpp","        if (!wb_empty) {","""            measureBox[0]=wb_u0;measureBox[1]=wb_v0;measureBox[2]=wb_u1;
            measureBox[3]=wb_v1;measureBox[4]=wb_limit;""")
cp_after("warp.cpp","    if (!p.masked) record_character_mask(p, depth_target, mask_target);",insert("gun_record.inc"))
warp_anchor="void draw_overlay(reshade::api::effect_runtime*) {"
edit("main.cpp",warp_anchor,insert("gun_live.inc")+"\n"+warp_anchor)
for action in ("register","unregister"):
    cp_after("main.cpp","            reshade::"+action+"_overlay(nullptr, &draw_overlay);",
             "            reshade::"+action+"_event<reshade::addon_event::reshade_overlay>(gun_live_overlay);")
warp("g_dev.zeros = make_buffer(kStatsBytes,", "g_dev.zeros = make_buffer(kStatsBytes+gun_depth::bytes,")
warp("std::memset(p, 0, kStatsBytes);","std::memset(p, 0, kStatsBytes+gun_depth::bytes);")
edit("shaders.h","#undef R2W_CS_RS",'constexpr const char* kGunDepth = R2W_CS_RS R"hlsl(\n'+insert("gun_depth.hlsl")+'\n)hlsl";\n#undef R2W_CS_RS')
warp("mask, near_mask, character_mask, blit_vs","mask, gun_depth_cs, near_mask, character_mask, blit_vs")
cp_after("warp.cpp",'                    one(shaders::kMask, "mask", "main", "cs_5_1", g_blobs.mask) &&',
         '                    one(shaders::kGunDepth, "gun_depth", "main", "cs_5_1", g_blobs.gun_depth_cs) &&')
warp("pso_mask, pso_near_mask,", "pso_mask, pso_gun, pso_near_mask,")
cp_after("warp.cpp","    g_dev.pso_mask.Reset();","    g_dev.pso_gun.Reset();")
cp_after("warp.cpp",'    if (FAILED(hr = compute_pso(g_blobs.mask.Get(), g_dev.pso_mask))) return fail("CreateComputePipelineState (mask)", hr);',
         '    if (FAILED(hr = compute_pso(g_blobs.gun_depth_cs.Get(), g_dev.pso_gun))) return fail("CreateComputePipelineState (gun depth)", hr);')
cp_after("../tools/check_shaders.cpp",'    ok &= compile(kMask, "mask", "main", "cs_5_1", mask);',
         '    ComPtr<ID3DBlob> gunDepth;\n    ok &= compile(kGunDepth,"gun_depth","main","cs_5_1",gunDepth);')
edit("../tools/check_shaders.cpp","ID3DBlob* cs[] = {sight_pack.Get()", "ID3DBlob* cs[] = {gunDepth.Get(),sight_pack.Get()")
cp_after("../tools/check_shaders.cpp",'#include "../src/silhouette.h"','#include "../src/gun_depth.h"')
cp_after("../tools/check_shaders.cpp",'            if(sil::pick(display,t+4,picked))return 1;',insert("gun_check.inc"))
