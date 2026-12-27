"""Apply the STALKER 2 changes after the other warp.cpp patches."""
Path("src/stalker2.h").write_text(insert("stalker2.h"), encoding="utf-8")
warp('#include "warp.h"', '#include "warp.h"\n#include "stalker2.h"')
edit("settings.h", "    bool cp_hud = false;", """    bool stalker2_enhancements = false;
    bool cp_hud = false;""")
edit("settings.cpp", '    f("Cyberpunk2077HUD", s.cp_hud);', '''    f("Stalker2Enhancements", s.stalker2_enhancements);
    f("Cyberpunk2077HUD", s.cp_hud);''')
header = '    if (ImGui::CollapsingHeader("Game-specific", 0)) {'
edit("main.cpp", header, header + """
        changed(ImGui::Checkbox("STALKER 2 enhancements", &s.stalker2_enhancements));
        ImGui::SetItemTooltip("Adjusts mouse sensitivity for zoom, keeps DLSS depth within the MFG group and enables UI capture diagnostics. HUD capture requires Streamline. MFG works independently.");
        if (s.stalker2_enhancements && (!s.hud_enable || !s.hud_streamline))
            ImGui::TextDisabled("Enable HUD protection and Streamline capture for STALKER 2.");""")
warp("std::mutex g_hud_mutex;", "bool stalker2_active();\nstd::mutex g_hud_mutex;")
warp('    logf(Log::info, "frame textures created:', '''    if (stalker2_active())
        logf(Log::info, "STALKER2 Phase 2: %ux%u format=%d HUD=%d Streamline=%d FG support=%d present mode=%d",
             w, h, int(format), int(g_settings.hud_enable), int(g_settings.hud_streamline),
             int(g_settings.fg_support), int(g_settings.present_mode));
    logf(Log::info, "frame textures created:''')

# Use the exact same typed view allowlist for live UI and temporary snapshots.
source = Path("src/warp.cpp").read_text(encoding="utf-8")
anchor = "bool pick_ui(Prep& p, TagRing& ring, bool alpha_only) {"
start = source.index("    DXGI_FORMAT fmt = d.Format;", source.index(anchor))
stop = source.index("    p.sl_ui = tag;", start)
formats = source[start:stop]
warp(formats, """    DXGI_FORMAT fmt = d.Format;
    if (!supported_ui_format(fmt, alpha_only)) return false;
""")
warp(anchor, "bool supported_ui_format(DXGI_FORMAT& fmt, bool alpha_only) {\n" +
     formats.split("\n", 1)[1] + "    return true;\n}\n\n" + anchor)

# UI source is copied, never sampled directly. Reject unknown states, partial
# views and other queues. The regular tag ring owns the copy and fence lifetime.
warp("    const bool color = t.type == 2;", """    const bool color = t.type == 2;
    const bool ui = t.type == 23 || t.type == 69;
    if (ui) {
        const unsigned reads = D3D12_RESOURCE_STATE_COPY_SOURCE |
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        if (!t.state || ((t.state & ~reads) && t.state != D3D12_RESOURCE_STATE_RENDER_TARGET &&
                         t.state != D3D12_RESOURCE_STATE_UNORDERED_ACCESS)) return false;
    }""")
warp("(!color && !(t.state & kNpsr))", "(!color && !ui && !(t.state & kNpsr))")
warp("    } else if ((format != DXGI_FORMAT_R16G16_FLOAT && format != DXGI_FORMAT_R32G32_FLOAT) ||",
     """    } else if (ui) {
        if (!supported_ui_format(format, t.type == 69)) return false;
        std::lock_guard<std::mutex> lock(g_hud_mutex);
        if (!g_frame.bb_copy || !stalker2::full_view(d.Width, d.Height, t.extent, g_frame.w, g_frame.h))
            return false;
    } else if ((format != DXGI_FORMAT_R16G16_FLOAT && format != DXGI_FORMAT_R32G32_FLOAT) ||""")
warp("const bool consumed = color && e.read_until", "const bool consumed = (color || ui) && e.read_until")
warp("(!color && slot->index != t.index)", "(!color && !ui && slot->index != t.index)")
warp('t.type == 0 ? L"Reflex2Warp tagged depth"', 'ui ? L"FrameWarp temporary UI" : t.type == 0 ? L"Reflex2Warp tagged depth"')
marker = "// How far in front of the camera it turns around (0: around itself)."
warp(marker, insert("stalker2.inc") + "\n" + marker)
warp("""        if (t.until_present && t.has_index && g_settings.hud_enable && g_settings.hud_streamline)
            store_tag(t.type == 69 ? g_tags_alpha : g_tags_ui, t);""",
     """        if (!g_settings.hud_enable || !g_settings.hud_streamline) return;
        auto& ring = t.type == 69 ? g_tags_alpha : g_tags_ui;
        if (stalker2_active()) observe_stalker_ui(t, ring);
        else if (t.until_present && t.has_index) store_tag(ring, t);""")
warp("        s.held[4] = p.sl_ui.res;", """        if (native && stalker2_active())
            ++(p.alpha_only ? s2_alpha : s2_color).selected;
        s.held[4] = p.sl_ui.res;""")
warp("        trace->hud=p.hud_used;", """        trace->hud=p.hud_used;
        if (stalker2_active()) {
            trace->sceneSource=int(p.hud_source);
            trace->sceneMatch=p.hud_match;
            trace->uiTag=p.sl_ui.res ? (p.alpha_only ? 69 : 23) : 0;
            trace->uiSnapshot=p.sl_ui.snapshot;
            trace->uiMeasured=p.hud_measured && p.sl_ui.res;
            trace->depthSource=int(p.depth_source);
            trace->depthWidth=p.depth_w;
            trace->depthHeight=p.depth_h;
            trace->motionUsed=p.character_motion;
        }""")

# Leave live UI tags available to the generic path. Ignore previously copied
# UI when disabled without releasing textures still in flight on the GPU.
warp("        if (ms_since(e.qpc) > lifetime) continue;", """        if (ms_since(e.qpc) > lifetime) continue;
        if (e.snapshot && (&ring == &g_tags_ui || &ring == &g_tags_alpha) && !stalker2_active()) continue;""")
warp("    bool color_ok = false, depth_ok = false, last_ui_ok = false, native_ui = false, draw_ui = false;",
     """    bool temporary_ui_mask = false;
    bool color_ok = false, depth_ok = false, last_ui_ok = false, native_ui = false, draw_ui = false;""")
warp("            f.native_ui = native;", """            f.temporary_ui_mask = native && p.sl_ui.snapshot;
            f.native_ui = native;""")
warp("    const bool autoFP16=g_settings.hud_enable", """    if (f.temporary_ui_mask && !stalker2_active()) {
        f.temporary_ui_mask = f.last_ui_ok = f.native_ui = f.previous_ok = false;
    }
    const bool autoFP16=g_settings.hud_enable""")

# Share process detection with the camera, Streamline bridge and HUD recorder.
edit("hud_capture.cpp", "    if (g_trace_request.exchange(false)) {", """    if (stalker2::trace_requested.load(std::memory_order_relaxed) &&
        stalker2::trace_requested.exchange(false) && stalker2::enabled()) request_trace();
    if (g_trace_request.exchange(false)) {""")
warp("Warp g_warp;", """bool stalker2::detected() {
    static const bool result=[] {
        wchar_t path[32768];
        const DWORD size=GetModuleFileNameW(nullptr,path,32768);
        if (!size || size>=32768) return false;
        const auto* slash=std::wcsrchr(path,L'\\\\');
        return stalker2::matches(slash ? slash+1 : path);
    }();
    return result;
}
bool stalker2::enabled() { return g_settings.stalker2_enhancements && stalker2::detected(); }
extern "C" bool WarpStalkerProcess() { return stalker2::detected(); }
Warp g_warp;""")
# One bounded render-pass trace per long recording. Include a whole MFG burst.
warp("            trace_state.store(1);","""            if (max_seconds==60 && stalker2_active()) {
                stalker2::trace_requested.store(true);
                hooks::stalker_report();
            }
            trace_state.store(1);""")
warp("        trace_state.store(ok?2:3);", """        if (stalker2_active()) hooks::stalker_report();
        trace_state.store(ok?2:3);""")
edit("hud_capture.cpp",'#include "hud_capture.h"', '#include "hud_capture.h"\n#include "stalker2.h"')
edit("hud_capture.cpp","        g_trace_to = frame + 1 + kTraceFrames;", """        const uint64_t span=stalker2::enabled() ? 8 : kTraceFrames;
        g_trace_to = frame + 1 + span;""")
edit("hud_capture.cpp","static_cast<unsigned long long>(frame + kTraceFrames)", "static_cast<unsigned long long>(frame + span)")
edit("hooks.h","namespace r2w::hooks {","namespace r2w::hooks {\nvoid stalker_report();")
edit("hooks.cpp",'#include "warp.h"', '#include "warp.h"\n#include "stalker2.h"')

# Store optic measurements separately from the hip-fire median. Both the
# camera-follow classifier and the final warp use the same per-frame scale.
edit("camera.cpp", '#include "camera.h"', '#include "camera.h"\n#include "stalker2.h"')
edit("camera.cpp","Ratios g_yaw_ratios, g_pitch_ratios;", """Ratios g_yaw_ratios, g_pitch_ratios;
Ratios s2_zoom_x, s2_zoom_y;
bool s2_tracking = false;""")
edit("camera.cpp","void judge(const Step& step, bool direct) {","void judge(const Step& step, bool direct, float s2_fov) {")
edit("camera.cpp","    sensitivity(yaw, pitch);","""    sensitivity(yaw, pitch);
    if (s2_fov > 0) stalker2::optic.apply(s2_fov, yaw, pitch, g_settings.sens_auto);""")
edit("camera.cpp","    judge(sample, b.ngx);","""    const bool tracking = g_settings.stalker2_enhancements && stalker2::enabled() && !b.ngx;
    if (tracking != s2_tracking) {
        s2_tracking = tracking;
        g_stretch = {};
        stalker2::optic.reference.store(0);
        stalker2::optic.reset_zoom(0);
        s2_zoom_x = s2_zoom_y = {};
    }
    judge(sample, b.ngx, tracking ? b.vfov : 0.f);""")
edit("camera.cpp","    if (g_follow.load() != 1) {","""    if (s2_tracking && (!stalker2::valid(a.vfov) || !stalker2::valid(b.vfov) ||
        std::fabs(a.vfov-b.vfov)>0.001f || !a.has_index || !b.has_index || b.index!=a.index+1)) {
        s = {};
        return;
    }
    if (g_follow.load() != 1) {""")
edit("camera.cpp","    if (std::fabs(s.dx) >= 30.0 && std::fabs(s.yaw) >= 0.1 &&", """    auto& optic = stalker2::optic;
    auto submit_ratio = [&](bool horizontal, float value) {
        if (s2_tracking) {
            const float ref = optic.reference.load();
            if (!ref) {
                // Starting a session inside a magnified scope must not train hip fire.
                if (b.vfov < 0.60f) return;
                optic.reference.store(b.vfov);
            } else if (std::fabs(b.vfov-ref) >= 0.002f) {
                if (std::fabs(b.vfov-optic.fov.load()) >= 0.002f) {
                    optic.reset_zoom(b.vfov);
                    s2_zoom_x = s2_zoom_y = {};
                }
                if (horizontal) push_ratio(s2_zoom_x,value,optic.yaw,optic.nx);
                else push_ratio(s2_zoom_y,value,optic.pitch,optic.ny);
                return;
            }
        }
        if (horizontal) push_ratio(g_yaw_ratios,value,g_sens_yaw,g_sens_yaw_n);
        else push_ratio(g_pitch_ratios,value,g_sens_pitch,g_sens_pitch_n);
    };
    if (std::fabs(s.dx) >= 30.0 && std::fabs(s.yaw) >= 0.1 &&""")
edit("camera.cpp", "push_ratio(g_yaw_ratios, float(r), g_sens_yaw, g_sens_yaw_n);", "submit_ratio(true,float(r));")
edit("camera.cpp", "push_ratio(g_pitch_ratios, float(r), g_sens_pitch, g_sens_pitch_n);", "submit_ratio(false,float(r));")
warp("    c.yaw_per_count = yaw * d2r;", """    if (stalker2_active() && p.cam_match == 2 && !p.cam.ngx && p.cam.has_index &&
        p.cam.index == p.present_index && stalker2::valid(p.cam.vfov)) {
        stalker2::optic.apply(p.cam.vfov,yaw,pitch,g_settings.sens_auto);
    }
    c.yaw_per_count = yaw * d2r;""")

# Track a DLSS ring slot only for the exact MFG group that selected it.
warp("struct Frame {", "struct Frame {\n    stalker2::DepthGroup s2_depth;")
warp("struct DepthEntry {","struct DepthEntry {\n    uint64_t serial=0;")
warp("    e.camera_qpc = camera_qpc;", """    static uint64_t capture_serial=0; // protected by g_depth_mutex
    if (g_settings.stalker2_enhancements && stalker2_active()) e.serial=++capture_serial;
    else e.serial=0;
    e.camera_qpc = camera_qpc;""")
warp("        const int k = depth_copy_for(p);", """        int k = depth_copy_for(p);
        bool paired_depth=false;
        if (g_settings.stalker2_enhancements && stalker2_active()) {
            auto& group=f.s2_depth;
            const uint32_t place=g_fg.cadence.place, count=g_fg.cadence.size;
            const bool exact=g_fg.on && p.by_index && !p.cam.ngx && p.cam_match==2 &&
                p.cam.has_index && p.cam.index==p.present_index && p.cam.depth_ok &&
                p.cam.orientation_ok && ms_since(p.cam.qpc)<100.0 && count>=2 && count<=8 &&
                place<count && stalker2::valid(p.cam.vfov);
            if (!exact || !place) group={};
            if (exact && !place && k>=0 && g_depth[k].tex && g_depth[k].serial &&
                g_depth[k].frame<=p.frame && p.frame-g_depth[k].frame<=2) {
                group={g_depth[k].serial,p.frame,p.present_index,count,k,p.cam.vfov};
            } else if (exact && place && group.slot>=0 && group.slot<kDepthEntries &&
                       group.matches(p.present_index,count,place,p.frame,p.cam.vfov,g_depth[group.slot].serial)) {
                k=group.slot;
                paired_depth=true;
            }
        }""")
warp("(p.grouped_camera || g_depth[k].frame + depth_span >= p.frame)",
     "(paired_depth || p.grouped_camera || g_depth[k].frame + depth_span >= p.frame)")

tag_entry="void handle_tags(const void* tags, uint32_t count, void* cmd, bool has_index, uint32_t index) {"
edit("hooks.cpp", tag_entry, insert("stalker2_tags.inc")+"\n"+tag_entry+"""
    const bool diagnostic=g_settings.stalker2_enhancements && stalker2::enabled();
    if (diagnostic && (!tags || !count || count>64)) ++s2_tags.invalid;""")
edit("hooks.cpp","    if (!guid_is(base, 0x4c6a5aad, 0xb445, 0x496c, kResourceTagD4)) return;",
     "    if (!s2_tag(base)) { if (diagnostic) ++s2_tags.guid; return; }")
edit("hooks.cpp","        if (!stride) return;", """        if (!stride || (diagnostic && stride<64)) {
            if (diagnostic) ++s2_tags.stride;
            return;
        }""")
edit("hooks.cpp","        const uint8_t* tag = base + i * stride;", """        const uint8_t* tag = base + i * stride;
        if (diagnostic && i>=2 && !s2_tag(tag)) { ++s2_tags.stride; continue; }""")
edit("hooks.cpp","        if (!res || !guid_is(res, 0x3a9d70cf, 0x2418, 0x4b72, kResourceD4)) continue;", """        if (!res || !guid_is(res, 0x3a9d70cf, 0x2418, 0x4b72, kResourceD4)) {
            if (diagnostic) ++s2_tags.resource;
            continue;
        }
        if (diagnostic) {
            if (lifecycle>2) { ++s2_tags.invalid; continue; }
            ++s2_tags.valid;
        }""")
edit("hooks.cpp","        if (first) {\n            const D3D12_RESOURCE_DESC d = r->GetDesc();", """        if (diagnostic) ++s2_tags.textures;
        if (first) {
            const D3D12_RESOURCE_DESC d = r->GetDesc();""")
edit("hooks.cpp","    handle_tags(tags, count, cmd, false, 0);", """    if (g_settings.stalker2_enhancements && stalker2::enabled()) ++s2_tags.plain;
    handle_tags(tags, count, cmd, false, 0);""")
edit("hooks.cpp","    handle_tags(tags, count, cmd, has_index, index);", """    if (g_settings.stalker2_enhancements && stalker2::enabled()) ++s2_tags.framed;
    handle_tags(tags, count, cmd, has_index, index);""")
edit("hooks.cpp","}  // namespace r2w::hooks", """extern "C" void ObserveStalkerEval(uint32_t feature,const void* inputs,uint32_t count) {
    s2_evaluate(feature,inputs,count);
}
void stalker_report() {
    const auto& t=s2_tags;
    logf(Log::info,"STALKER2 SL totals: SetTag=%u SetTagForFrame=%u Evaluate=%u inline=%u invalid=%u bad_guid=%u bad_stride=%u bad_resource=%u valid=%u textures_checked=%u",
        t.plain.load(),t.framed.load(),t.eval.load(),t.inline_tags.load(),t.invalid.load(),t.guid.load(),
        t.stride.load(),t.resource.load(),t.valid.load(),t.textures.load());
}
}  // namespace r2w::hooks""")
