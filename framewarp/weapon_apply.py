for name in ("weapon_policy.h","weapon_gpu.h","cp_weapon.inc","weapon_mask.inc"):
    Path("src",name).write_text(insert(name),encoding="utf-8")
cp_after("main.cpp",'#include "cp_holo.inc"','#include "cp_weapon.inc"')
cp_after("main.cpp",'    f8_down = down;', '    if(weapon::installed)weapon::tick(game_in_foreground());')
for add in ("true","false"):
    cp_after("main.cpp",f"            cp_sight::events({add});",f"            weapon::events({add});")
cp_after("warp.cpp",'#include "cp_holo.h"','#include "weapon_gpu.h"')
cp_after("warp.cpp","    cp_holo::Ref holo[2];","    weapon::Ref weaponSample;\n    ComPtr<ID3D12Resource> weaponHistory;")
cp_after("warp.cpp","    cp_holo::release();","    weapon::release();")
for pad in ("    ","        "):
    cp_after("warp.cpp","\n"+pad+"for (auto& layer:s.holo) layer.reset();",pad+"s.weaponSample.reset();s.weaponHistory.Reset();")
cp_after("warp.cpp","struct Prep {","    uint64_t weaponQueue=0;")
cp_after("warp.cpp","    p.trace=present_trace.row;","    p.weaponQueue=queue->get_native();")
cp_after("warp.cpp","struct Frame {","""    ComPtr<ID3D12Resource> weaponHistory;
    weapon::Group weaponGroup;
    uint64_t weaponQueue=0;
    float weaponA=0,weaponB=0;""")
cp_after("warp.cpp","                        f.depth_index = p.present_index;",
         "                        f.weaponA=p.cam.lin_a;f.weaponB=p.cam.lin_b;")
warp("void record_common(Prep& p,", '#include "weapon_mask.inc"\nvoid record_common(Prep& p,')
warp("mask, near_mask, character_mask, blit_vs","mask, weapon_depth, weapon_resolve, near_mask, character_mask, blit_vs")
warp("pso_mask, pso_near_mask,", "pso_mask, pso_weapon_resolve, pso_near_mask,")
cp_after("warp.cpp","    g_dev.pso_mask.Reset();","    g_dev.pso_weapon_resolve.Reset();")
cp_after("warp.cpp",'    if (FAILED(hr = compute_pso(g_blobs.mask.Get(), g_dev.pso_mask))) return fail("CreateComputePipelineState (mask)", hr);',
         '''    if(cp_engine::is_cyberpunk()){
        std::lock_guard<std::mutex> guard(weapon::lock);
        weapon::weaponRoot=g_dev.cs_rs;
        if(FAILED(hr=compute_pso(g_blobs.weapon_depth.Get(),weapon::depthPSO)) ||
           FAILED(hr=compute_pso(g_blobs.weapon_resolve.Get(),g_dev.pso_weapon_resolve))){
            weapon::depthPSO.Reset();
            logf(Log::info,"Weapon depth unavailable, using fixed exclusion (0x%08X)",unsigned(hr));
        }
    }''')
for name in ("weapon_depth","weapon_resolve"):
    edit("shaders.h","#undef R2W_CS_RS",'constexpr const char* k'+name+' = R2W_CS_RS R"hlsl(\n'+insert(name+".hlsl")+'\n)hlsl";\n#undef R2W_CS_RS')
    cp_after("warp.cpp",'                    one(shaders::kMask, "mask", "main", "cs_5_1", g_blobs.mask) &&',
             f'                    one(shaders::k{name}, "{name}", "main", "cs_5_1", g_blobs.{name}) &&')
    cp_after("../tools/check_shaders.cpp",'    ok &= compile(kMask, "mask", "main", "cs_5_1", mask);',
             f'    ComPtr<ID3DBlob> {name};\n    ok &= compile(k{name},"{name}","main","cs_5_1",{name});')
edit("../tools/check_shaders.cpp",'#include "../src/cp_holo.h"','#include "../src/cp_holo.h"\n#include "../src/weapon_gpu.h"')
edit("../tools/check_shaders.cpp","ID3DBlob* cs[] = {sight_pack.Get()",insert("weapon_check.inc")+'\n    ID3DBlob* cs[] = {weapon_depth.Get(),weapon_resolve.Get(),sight_pack.Get()')

cp_after("warp.cpp","        g_fg.on = on;","        weapon::frameGeneration=on; ++weapon::generation;")
warp("        else if (uav)\n            write_uav(i, nullptr, DXGI_FORMAT_R32_FLOAT);",
     """        else if(i<kDepthBase && i%kSlotDescriptors==kMaskUav+1)
            write_uav_raw(i,nullptr,4);
        else if (uav)
            write_uav(i, nullptr, DXGI_FORMAT_R32_FLOAT);""")
warp("    s.weaponSample.reset();s.weaponHistory.Reset();\n    read_depth_probes", """    if(s.weaponHistory)write_uav_raw(slot_index*kSlotDescriptors+kMaskUav+1,nullptr,4);
    if(s.weaponSample)write_srv(slot_index*kSlotDescriptors+kMaskSrv+2,nullptr,DXGI_FORMAT_R32_FLOAT);
    s.weaponSample.reset();s.weaponHistory.Reset();
    read_depth_probes""")
# Respect the user's prior opt-out on upgrade, but write only the new key.
edit("settings.cpp",'            if (!GetPrivateProfileStringW(L"Reflex2Warp", wkey, L"", wtext, 64, path.c_str())) return;',
     """            if (!GetPrivateProfileStringW(L"Reflex2Warp", wkey, L"", wtext, 64, path.c_str())) {
                if(lstrcmpW(wkey,L"CyberpunkWeaponDepth") ||
                   !GetPrivateProfileStringW(L"Reflex2Warp",L"CyberpunkWeaponBounds",L"",wtext,64,path.c_str()))return;
            }""")
