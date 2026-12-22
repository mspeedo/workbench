# Optional HDR10 HUD recovery for Cyberpunk 2077. The switch is independent
# of the generic HUD toggles and does not change their saved values.
edit("settings.h","    bool hud_enable = true;", "    bool cp_hud = false;\n    bool hud_enable = true;")
edit("settings.cpp",'    f("HudEnable", s.hud_enable);','    f("Cyberpunk2077HUD", s.cp_hud);\n    f("HudEnable", s.hud_enable);')
edit("main.cpp",'    if (!ImGui::CollapsingHeader("Advanced", 0)) {','''    if (ImGui::CollapsingHeader("Game-specific", 0)) {
        changed(ImGui::Checkbox("Cyberpunk 2077 HUD fix (experimental)", &s.cp_hud));
        ImGui::SetItemTooltip("HDR10 with Frame Generation in the game's frames. Matches the temporary FP16 scene to the real picture and reuses the mask during interpolation. Overrides the generic HUD switches.");
        if (s.cp_hud) ImGui::TextWrapped("Check Advanced > Debug > Tint the HUD. Look for CP2077 HUD in ReShade.log for matching and conversion results.");
    }
    if (!ImGui::CollapsingHeader("Advanced", 0)) {''')
edit("main.cpp",'        const char* hud = !s.hud_enable ?', '''        const bool show_hud = s.hud_enable || (s.cp_hud && !s.present_mode && st.fg_on);
        const char* hud = !show_hud ?''')
for term in ["st.hud_source == HudSource::streamline","st.hud_coverage >= 0.0f"]:
    edit("main.cpp","if (s.hud_enable && "+term,"if (show_hud && "+term)

edit("shaders.h","constexpr const char* kCoverage =", 'constexpr const char* kCPScene = R2W_CS_RS R"hlsl(\n'+insert("cyberpunk.hlsl")+'\n)hlsl";\nconstexpr const char* kCoverage =')
edit("../tools/check_shaders.cpp",'    ok &= compile(kCoverage,', '''    ComPtr<ID3DBlob> cp_scene;
    ok &= compile(kCPScene, "cp_scene", "main", "cs_5_1", cp_scene);
    ok &= compile(kCoverage,''')
edit("../tools/check_shaders.cpp","ID3DBlob* cs[] = {depth_copy.Get(),","ID3DBlob* cs[] = {cp_scene.Get(), depth_copy.Get(),")

# Preserve the existing descriptor tables. The extra pass owns two tables
# per slot so no descriptors bound by an earlier dispatch are overwritten.
warp("constexpr UINT kSlotDescriptors = 44;", "constexpr UINT kCpSrv=44, kCpUav=48;\nconstexpr UINT kSlotDescriptors = 52;")
warp("return (local >= kCovUav", "return local >= kCpUav || (local >= kCovUav")
warp("struct Dev {","""struct Dev {
    ComPtr<ID3D12PipelineState> cp_pso;
    bool cp_failed=false;""")
warp("    g_dev.pso_coverage.Reset();","    g_dev.cp_pso.Reset(); g_dev.cp_failed=false;\n    g_dev.pso_coverage.Reset();")
warp("    ComPtr<ID3D12Resource> stats, readback;","""    ComPtr<ID3D12Resource> cp_readback;
    bool cp_pending=false,stats_scope=false;
    uint64_t cp_epoch=0;
    ComPtr<ID3D12Resource> stats, readback;""")
warp("        s.readback.Reset();","        s.cp_readback.Reset(); s.cp_pending=false; s.cp_epoch=0;\n        s.readback.Reset();")
Path("src/cp_encoding.h").write_text(insert("cp_encoding.h"),encoding="utf-8")
warp('#include "warp.h"', '#include "warp.h"\n#include "cp_encoding.h"')
warp("struct Frame {","""struct Frame {
    ComPtr<ID3D12Resource> cp_color,cp_mode;
    CpEncoding cp_encoding;
    bool scopeMask=false,cp_direct=false;
    uint32_t scopeIndex=0;
    bool cp_inferred_depth=false;
    bool cp_active=false;""")
warp("struct Prep {","""struct Prep {
    bool cp_direct=false,scopeCoverage=false;
    bool cp_inferred_depth=false;
    ComPtr<ID3D12Resource> cp_src;""")
warp("TagRing g_tags_hudless,", "std::atomic<int64_t> g_tags_cp_seen{0};\nTagRing g_tags_cp, g_tags_cp_depth, g_tags_hudless,")
warp("{&g_tags_hudless, &g_tags_draw", "{&g_tags_cp, &g_tags_cp_depth, &g_tags_hudless, &g_tags_draw")
warp("        g_tags_hudless = TagRing{};", "        g_tags_cp_seen = 0;\n        g_tags_cp = TagRing{};\n        g_tags_cp_depth = TagRing{};\n        g_tags_hudless = TagRing{};")
warp("        copy = hud_copy(t.resource, t.extent);", """        if (&ring==&g_tags_cp) {
            const DXGI_FORMAT bb_fmt = typed_format(g_frame.format);
            if (format!=kWarpFormat || d.Width!=g_frame.w || d.Height!=g_frame.h ||
                bb_fmt==kWarpFormat || bb_fmt==DXGI_FORMAT_UNKNOWN ||
                t.extent[0] || t.extent[1] || (t.extent[2] && t.extent[2]!=d.Width) ||
                (t.extent[3] && t.extent[3]!=d.Height)) return false;
            copy.ok=true;
        } else copy = hud_copy(t.resource, t.extent);""")
warp("        format = typed_format(g_frame.format);","        if (&ring!=&g_tags_cp) format = typed_format(g_frame.format);")
# Only consider a recent indexed Streamline camera. A local DLSS evaluation
# can arrive after it, so do not simply take the newest camera of either type.
edit("camera.h","int find(bool by_index,", "bool cp_frame(uint32_t& index, int64_t* depth_stamp=nullptr);\nint find(bool by_index,")
edit("camera.cpp","int find(bool by_index,", """bool cp_frame(uint32_t& index, int64_t* depth_stamp) {
    std::lock_guard<std::mutex> lock(g_mutex);
    const FrameCam* newest=nullptr;
    for (const auto& c:g_frames)
        if (c.valid && !c.ngx && c.has_index && (!newest || c.qpc>newest->qpc)) newest=&c;
    if (!newest || ms_since(newest->qpc)>50.0) return false;
    if (depth_stamp) {
        if (!newest->depth_ok || !newest->qpc || ms_since(newest->qpc)>10.0) return false;
        *depth_stamp=newest->qpc;
    }
    index=newest->index;
    return true;
}

int find(bool by_index,""")
warp("        if (!g_settings.hud_enable || !g_settings.hud_streamline) return;", """        if ((g_settings.cp_hud || (g_settings.hud_enable && g_settings.hud_streamline)) &&
            !g_settings.present_mode && saving_fg_tags() &&
            t.resource->GetDesc().Format==kWarpFormat) {
            SlTag cp=t;
            const bool paired=cp.has_index || camera::cp_frame(cp.index);
            cp.has_index=paired;
            const bool copied=paired && snapshot_fg_tag(g_tags_cp,cp);
            static std::atomic<unsigned> events{0};
            const unsigned seq=++events;
            if (seq<=3 || seq%600==0)
                logf(Log::info,"FP16 HUDless tag %u: index %u (%s), snapshot %s",seq,cp.index,
                     t.has_index?"explicit":paired?"camera":"missing",copied?"ok":"skipped");
            if (copied) {
                g_tags_cp_seen.store(qpc_now(), std::memory_order_relaxed);
                return;
            }
        }
        if (!g_settings.hud_enable || !g_settings.hud_streamline) return;""")
warp("bool begin_frame(Prep& p, WarpStatus& st) {",insert("cyberpunk.inc")+"\nbool begin_frame(Prep& p, WarpStatus& st) {")
warp("    read_depth_probes(slot_index, done);","""    read_depth_probes(slot_index, done);
    p.cp_direct=CpEncoding::directPQ(cp_engine::is_cyberpunk(),g_settings.cp_hud,
        typed_format(g_frame.format)==DXGI_FORMAT_R10G10B10A2_UNORM);
    // Drop any delayed generic probe when switching to direct PQ.
    if(p.cp_direct)s.cp_pending=false;
    const uint64_t cp_epoch=p.cp_direct ? 0 : s.cp_epoch;
    s.cp_epoch=0;
    unsigned cp_result=p.cp_direct ? 0u : 512u;
    if (s.cp_pending) {
        s.cp_pending=false;
        cp_result=255;
        void* data=nullptr;
        D3D12_RANGE read{0,4},none{0,0};
        if (s.stats_pending && s.cp_readback && SUCCEEDED(s.cp_readback->Map(0,&read,&data)) && data) {
            cp_result=*static_cast<const UINT*>(data);
            s.cp_readback->Unmap(0,&none);
            static unsigned samples=0;
            if (++samples<=5 || samples%300==0)
                logf(Log::info,"FP16 HUDless real frame %u: conversion %u (255 = rejected)",s.stats_index,cp_result&255u);
        }
    }""")
# Keep the delayed stats verdict tied to the measured slot, even after leaving ADS.
warp("float g_last_coverage = -1.0f;", "float g_last_coverage = -1.0f;\nbool g_last_scope_coverage=false;")
warp("        g_last_coverage = -1.0f;", "        g_last_coverage = -1.0f;\n        g_last_scope_coverage=false;")
warp("        s.stats_pixels = p.w * p.h;", "        s.stats_pixels = p.w * p.h;\n        s.stats_scope=mode==4u && f.scopeMask && f.scopeIndex==p.present_index;")
warp("st.hud_trusted = g_fg.on ? g_last_coverage <= g_settings.hud_max_coverage",
     "st.hud_trusted = g_fg.on ? (g_last_scope_coverage || g_last_coverage <= g_settings.hud_max_coverage)")
warp("            const bool within = g_last_coverage <= g_settings.hud_max_coverage;", """            g_last_scope_coverage=s.stats_scope;
            const bool within = s.stats_scope || g_last_coverage <= g_settings.hud_max_coverage;
            if (cp_epoch) g_frame.cp_encoding.observe(cp_epoch,cp_result,within);""")
warp("""    if (g_fg.on) {
        if (!p.by_index || !g_settings.hud_enable || !g_settings.hud_streamline ||""","""    const DXGI_FORMAT bb_fmt=typed_format(f.format);
    const bool autoFP16=g_settings.hud_enable && g_settings.hud_streamline && bb_fmt!=kWarpFormat;
    bool cp_enabled=false;
    if(g_fg.on && !g_overlay_mode) {
        if(p.cp_direct) cp_enabled=true;
        else if(autoFP16 && p.by_index) {
            // A recent copy is only a hint. Require an exact snapshot on each
            // real frame and fall through to generic tags immediately on a miss.
            if(g_fg.cadence.original()) {
                const auto seen=g_tags_cp_seen.load(std::memory_order_relaxed);
                if(seen && ms_since(seen)<100.0 && ensure_fg_snapshots()) cp_select(p,f);
                cp_enabled=p.cp_src!=nullptr;
            } else cp_enabled=f.cp_active && f.color_ok && ms_since(f.color_time)<100.0;
        }
    }
    if (f.cp_active!=cp_enabled || f.cp_direct!=p.cp_direct) {
        f.cp_direct=p.cp_direct;
        f.scopeMask=false;
        if(cp_enabled && p.cp_direct)
            logf(Log::info,"CP2077 HDR10: direct PQ mode 0, encoding probe and mode readback disabled");
        if (f.cp_inferred_depth) f.depth_ok=f.character_ok=f.cp_inferred_depth=false;
        f.cp_active=cp_enabled;
        f.cp_encoding=CpEncoding{};
        f.last_ui_ok=f.previous_ok=f.color_ok=false;
    }
    if (cp_enabled) {
        if (!p.by_index || (f.color_ok && ms_since(f.color_time)>100.0))
            f.last_ui_ok=f.previous_ok=f.color_ok=false;
        if (!p.cp_src && p.by_index && ensure_fg_snapshots()) cp_select(p,f);
    } else if (g_fg.on) {
        if (!p.by_index || !g_settings.hud_enable || !g_settings.hud_streamline ||""")
warp("write_srv(base + kCovSrv + 1, p.hudless, view_format);","write_srv(base + kCovSrv + 1, p.hudless, f.cp_active ? kWarpFormat : view_format);")
warp("write_srv(table + 1, p.hudless, typed);","write_srv(table + 1, p.hudless, f.cp_active ? kWarpFormat : typed);")
warp("    L->SetComputeRootSignature(g_dev.cs_rs.Get());","    L->SetComputeRootSignature(g_dev.cs_rs.Get());\n    if (p.cp_src) cp_convert(p,f,s);")
warp("    if (g_fg.on && g_settings.hud_enable && !p.hud_used) ++g_fg.bare;", "    if (g_fg.on && (g_settings.hud_enable || f.cp_active) && !p.hud_used) ++g_fg.bare;")
# If a CP frame fails the coverage test, don't combine an old mask with
# this potentially unrelated new scene.
warp("    const bool previous = f.previous_ok && p.hud_match == 2", "    const bool previous = !f.cp_active && f.previous_ok && p.hud_match == 2")
warp("    if (FAILED(L->Close())) {\n        s.stats_pending = false;\n        s.probe_qpc = 0;",
     "    if (FAILED(L->Close())) {\n        s.stats_pending = false;\n        s.cp_pending = false;\n        s.cp_epoch = 0;\n        s.probe_qpc = 0;")
# Cyberpunk 2077 also tags depth (type 0) via legacy slSetTag without frame tokens;
# pair unindexed depth tags with the active indexed Streamline camera in FG mode,
# and keep DLSS depth fallback alive across 3x-6x MFG groups.
warp("""    } else if (t.type == 0) {
        if (!g_settings.use_depth) return;
        if (t.until_present) {
            store_tag(g_tags_depth, t);
            g_sl_depth_qpc = qpc_now();
        } else if (snapshot_fg_tag(g_tags_depth, t)) {
            g_snapshot_depth_qpc = qpc_now();
        }
    }""", """    } else if (t.type == 0) {
        if (!g_settings.use_depth) return;
        // A guessed index must never replace a real tag or suppress DLSS capture.
        if (!t.has_index && g_settings.cp_hud && !g_settings.present_mode && saving_fg_tags()) {
            bool hdr10;
            {
                std::lock_guard<std::mutex> lock(g_hud_mutex);
                hdr10=g_frame.bb_copy && typed_format(g_frame.format)==DXGI_FORMAT_R10G10B10A2_UNORM;
            }
            if (!hdr10) {
                if (t.until_present) {
                    store_tag(g_tags_depth,t);
                    g_sl_depth_qpc=qpc_now();
                }
                return;
            }
            SlTag d=t;
            int64_t stamp=0;
            if (camera::cp_frame(d.index,&stamp)) {
                d.has_index=true;
                if (d.until_present) store_tag(g_tags_cp_depth,d,stamp);
                else snapshot_fg_tag(g_tags_cp_depth,d,stamp);
            }
            return;
        }
        if (t.until_present) {
            store_tag(g_tags_depth, t);
            g_sl_depth_qpc = qpc_now();
        } else if (snapshot_fg_tag(g_tags_depth, t)) {
            g_snapshot_depth_qpc = qpc_now();
        }
    }""")
warp("if (k >= 0 && g_depth[k].tex && g_depth[k].frame != ~0ull && (p.grouped_camera || g_depth[k].frame + 2 >= p.frame)) {",
     "const uint64_t depth_span = f.cp_active && p.cam_match==2 && g_fg.cadence.size > 1 ? uint64_t(g_fg.cadence.size) + 1 : 2;\n        if (k >= 0 && g_depth[k].tex && g_depth[k].frame != ~0ull && (p.grouped_camera || g_depth[k].frame + depth_span >= p.frame)) {")
edit("hooks.cpp",
     "    static std::atomic<int> logged{0};\n    if (logged.fetch_add(1) == 0) {",
     "    static std::atomic<int> logged{0};\n    const int log_bit = (c.depth_ok && c.orientation_ok) ? 2 : 1;\n    if ((logged.fetch_or(log_bit) & log_bit) == 0) {")


# Keep inferred depth in a separate ring. Match the precise camera sample and
# never carry an inferred silhouette forward into the next MFG group.
warp("void store_tag(TagRing& ring, const SlTag& t) {",
     "void store_tag(TagRing& ring, const SlTag& t, int64_t stamp=0) {")
warp("    e.has_index = t.has_index;", "    e.scene_tag=stamp;\n    e.has_index = t.has_index;")
warp("            const FgTag got = pick_fg_tag(g_tags_depth, p.present_index, g_fg.cadence.place, p.sl_depth);",
     """            FgTag got = pick_fg_tag(g_tags_depth, p.present_index, g_fg.cadence.place, p.sl_depth);
            if (got!=FgTag::found && got!=FgTag::late && f.cp_active &&
                p.cam_match==2 && p.cam.depth_ok && p.cam.qpc && p.cam.index==p.present_index) {
                got=pick_fg_tag(g_tags_cp_depth,p.present_index,g_fg.cadence.place,p.sl_depth,p.cam.qpc);
                p.cp_inferred_depth=(got==FgTag::found || got==FgTag::late);
            }""")
warp("if (f.depth_ok && uint32_t(p.present_index - f.depth_index) <= kFgReuse)",
     "if (f.depth_ok && !f.cp_inferred_depth && uint32_t(p.present_index - f.depth_index) <= kFgReuse)")
warp("                        f.depth_ok = true;", """                        f.cp_inferred_depth=p.cp_inferred_depth;
                        f.depth_ok = true;""")
