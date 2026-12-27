"""Apply the STALKER 2 changes after the other warp.cpp patches."""
Path("src/stalker2.h").write_text(insert("stalker2.h"), encoding="utf-8")
warp('#include "warp.h"', '#include "warp.h"\n#include "stalker2.h"')
edit("settings.h", "    bool cp_hud = false;", """    bool stalker2_enhancements = false;
    int stalker2_preview = 0;
    bool s2_weapon = false;
    bool s2_weapon_preview = false;
    int s2_weapon_range = 10;
    int s2_weapon_strength = 100;
    bool cp_hud = false;""")
edit("settings.cpp", '    f("Cyberpunk2077HUD", s.cp_hud);', '''    f("Stalker2Enhancements", s.stalker2_enhancements);
    f("Stalker2HUDPreview", s.stalker2_preview);
    f("Stalker2FreshWeapon", s.s2_weapon);
    f("Stalker2FreshWeaponPreview", s.s2_weapon_preview);
    f("Stalker2FreshWeaponRange", s.s2_weapon_range);
    f("Stalker2FreshWeaponStrength", s.s2_weapon_strength);
    s.s2_weapon_range = std::clamp(s.s2_weapon_range,2,100);
    s.s2_weapon_strength = std::clamp(s.s2_weapon_strength,0,100);
    s.stalker2_preview = std::clamp(s.stalker2_preview,0,3);
    f("Cyberpunk2077HUD", s.cp_hud);''')
Path("src/stalker2_preset.h").write_text(insert("stalker2_preset.h"),encoding="utf-8")
edit("main.cpp",'#include "settings.h"', '#include "settings.h"\n#include "stalker2_preset.h"')
header = '    if (ImGui::CollapsingHeader("Game-specific", 0)) {'
edit("main.cpp", header, header + """
        changed(ImGui::Checkbox("STALKER 2 enhancements", &s.stalker2_enhancements));
        ImGui::SetItemTooltip("Adjusts mouse sensitivity for zoom, keeps DLSS depth within the MFG group and enables UI capture diagnostics. HUD preview is independent of Streamline capture.");
        if (s.stalker2_enhancements) {
            ImGui::Indent();
            static int64_t s2_preset_qpc = 0;
            if (ImGui::Button("Apply recommended STALKER 2 settings")) {
                stalker2::apply_recommended(s);
                save_settings();
                g_settings_dirty = false;
                s2_preset_qpc = qpc_now();
            }
            ImGui::SetItemTooltip("Applies and saves first-person FrameWarp, 5 ms mouse smoothing, FG pacing, Streamline HUD and depth. Turns off Cyberpunk enhancements. Keeps the MFG multiplier and HUD preview selection.");
            if (s2_preset_qpc && ms_since(s2_preset_qpc) < 8000.0)
                ImGui::TextColored(kGood, "Recommended STALKER 2 settings applied.");
            changed(ImGui::Checkbox("Protect weapon during fresh rotation (experimental)", &s.s2_weapon));
            ImGui::SetItemTooltip("Uses foreground depth in the subpixel pass. Close walls may also be affected.");
            if (s.s2_weapon) {
                changed(ImGui::Checkbox("Show weapon depth mask (green)", &s.s2_weapon_preview));
                changed(ImGui::SliderInt("Weapon depth range", &s.s2_weapon_range, 2, 100, "%d x near plane"));
                changed(ImGui::SliderInt("Weapon protection strength", &s.s2_weapon_strength, 0, 100, "%d%%"));
                if (!s.fg_fresh_mouse || !s.fg_subpixel || !s.follow_game_camera || !s.use_depth || !s.fg_support)
                    ImGui::TextWrapped("Enable FG support, camera following, game depth, fresh mouse and subpixel rotation.");
                if (s.stalker2_preview || s.debug_view)
                    ImGui::TextWrapped("Disable HUD preview and debug views to test weapon protection.");
                if (s.near_exclude > 0 || s.weapon_mask)
                    ImGui::TextWrapped("For an isolated test, disable first-person near exclusion and the generic weapon mask.");
            }
            const char* const previews[]={"Disabled","Native HUD color","Native HUD alpha","Native HUD overlay"};
            changed(ImGui::Combo("STALKER 2 HUD preview", &s.stalker2_preview, previews, 4, -1));
            ImGui::SetItemTooltip("Saved until manually changed. Overlay highlights candidate HUD opacity in green. Use In the game's frames.");
            if (s.stalker2_preview) ImGui::TextDisabled("HUD snapshots this session: %u", stalker2::captured.load());
            ImGui::Unindent();
        }""")
warp("std::mutex g_hud_mutex;", "bool stalker2_active();\nstd::mutex g_hud_mutex;")
warp('    logf(Log::info, "frame textures created:', '''    if (stalker2_active())
        logf(Log::info, "STALKER2 Phase 3: %ux%u format=%d HUD=%d Streamline=%d FG support=%d present mode=%d",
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
extern "C" bool WarpStalkerEnabled() { return stalker2::enabled(); }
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
bool s2_tracking = false;""")
edit("camera.cpp","void judge(const Step& step, bool direct) {","void judge(const Step& step, bool direct, float s2_fov) {")
edit("camera.cpp","    sensitivity(yaw, pitch);","""    sensitivity(yaw, pitch);
    if (s2_fov > 0) stalker2::optic.apply(s2_fov, yaw, pitch, g_settings.sens_auto);""")
edit("camera.cpp","    judge(sample, b.ngx);","""    const bool tracking = g_settings.stalker2_enhancements && stalker2::enabled() && !b.ngx;
    if (tracking != s2_tracking) {
        s2_tracking = tracking;
        g_stretch = {};
        stalker2::optic.reference.store(0);
        stalker2::optic.reset_zoom();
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
                optic.add(b.vfov,horizontal,value);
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
            if (diagnostic) {
                ++s2_tags.resource;
                if (!res) ++s2_tags.empty;
                else ++s2_tags.mismatch;
                static std::atomic<unsigned> samples{0};
                if (samples.load(std::memory_order_relaxed)<12 && samples.fetch_add(1)<12) {
                    uint32_t words[6]={};
                    const bool readable=res && safe_read(res+8,words,sizeof(words));
                    logf(Log::info,"STALKER2 rejected type=%u lifetime=%u reason=%s guid=%08X-%08X-%08X-%08X version=%u",
                        type,lifecycle,!res?"null":readable?"identifier":"unreadable",
                        words[0],words[1],words[2],words[3],words[4]);
                }
            }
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
extern "C" void WarpStalkerNormalized(uint32_t type) {
    if (++s2_tags.normalized==1) logf(Log::info,"STALKER2 normalized SDK resource type=%u",type);
}
void stalker_report() {
    const auto& t=s2_tags;
    logf(Log::info,"STALKER2 resources null=%u mismatched=%u normalized=%u preview=%u",
        t.empty.load(),t.mismatch.load(),t.normalized.load(),stalker2::captured.load());
    logf(Log::info,"STALKER2 SL totals: SetTag=%u SetTagForFrame=%u Evaluate=%u inline=%u invalid=%u bad_guid=%u bad_stride=%u bad_resource=%u valid=%u textures_checked=%u",
        t.plain.load(),t.framed.load(),t.eval.load(),t.inline_tags.load(),t.invalid.load(),t.guid.load(),
        t.stride.load(),t.resource.load(),t.valid.load(),t.textures.load());
}
}  // namespace r2w::hooks""")

# Preview is a saved game setting, independent of the short diagnostic trace.
edit("main.cpp",'#include "warp.h"', '#include "warp.h"\n#include "stalker2.h"')
edit("hud_capture.cpp","struct ListState {","""bool preview_on() {
    return g_settings.stalker2_preview && g_settings.enabled && !g_settings.present_mode && stalker2::enabled();
}
struct ListState {
    stalker2::Candidate preview;""")
edit("hud_capture.cpp","    if (!trace && !(t_hud_draw.rendering && t_hud_draw.list == cmd)) return false;",
"""    const bool preview=preview_on();
    if (!trace && !preview && !(t_hud_draw.rendering && t_hud_draw.list == cmd)) return false;""")
anchor="    if (t_hud_draw.list == cmd && t_hud_draw.target == res) t_hud_draw.copy(nullptr, 0);"
edit("hud_capture.cpp",anchor,anchor+"""
    if (preview && res) {
        auto& candidate=list_state(cmd).preview;
        if (candidate.res==res) candidate={};
        if (color && !color[0] && !color[1] && !color[2] && !color[3]) {
            const auto d=dev->get_resource_desc(resource{res});
            if (screen_sized(d) && d.texture.samples==1 && d.texture.levels==1 &&
                d.texture.depth_or_layers==1 && uint32_t(d.texture.format)==90)
                candidate={res,0};
        }
    }""")
anchor="    const uint8_t blend = s.info & kBlendMask;"
edit("hud_capture.cpp",anchor,anchor+"""
    if (s.preview.res && s.bound==s.preview.res)
        s.preview.draw(known && !depth_tested && blend==kBlendAlpha);""")
edit("hud_capture.cpp","    if (!trace && !patterns) return;",
     "    if (!trace && !patterns && !t_list.preview.res) return;")
anchor="        const uint32_t before = uint32_t(old_states[i]), after = uint32_t(new_states[i]);"
edit("hud_capture.cpp",anchor,anchor+"""
        if (s.preview.res==res && before==4) {
            const auto candidate=s.preview;
            s.preview={};
            if (!s.in_pass && candidate.ready(res,before,after) && preview_on())
                stalker2::snapshot(cmd->get_native(),res,candidate.alpha);
        }""")
warp("struct Frame {","struct Frame {\n    ComPtr<ID3D12Resource> s2_preview;")
warp("    bury(std::move(f.hud[1]));","    bury(std::move(f.hud[1]));\n    bury(std::move(f.s2_preview));")
anchor="void Warp::on_sl_tag(const SlTag& t) {"
warp(anchor,"""// ReShade emits this event after the transition. Restore the shader-read
// state and keep only our private copy across presentations.
void stalker2::snapshot(uint64_t cmd,uint64_t texture,unsigned draws) {
    auto* list=reinterpret_cast<ID3D12GraphicsCommandList*>(cmd);
    auto* src=reinterpret_cast<ID3D12Resource*>(texture);
    if (!list || !src || list->GetType()!=D3D12_COMMAND_LIST_TYPE_DIRECT) return;
    std::shared_lock<std::shared_mutex> device(g_dev_lock,std::try_to_lock);
    if (!device.owns_lock() || !g_dev.ready.load()) return;
    ComPtr<ID3D12Device> dev;
    if (FAILED(list->GetDevice(IID_PPV_ARGS(&dev))) ||
        (dev.Get()!=g_dev.dev.Get() && dev.Get()!=g_dev.native)) return;
    const auto d=src->GetDesc();
    std::lock_guard<std::mutex> guard(g_hud_mutex);
    auto& f=g_frame;
    if (!f.bb_copy || d.Width!=f.w || d.Height!=f.h || d.Format!=DXGI_FORMAT_B8G8R8A8_TYPELESS ||
        d.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.MipLevels!=1 ||
        d.DepthOrArraySize!=1 || d.SampleDesc.Count!=1) return;
    if (!f.s2_preview) {
        f.s2_preview=make_texture(f.w,f.h,DXGI_FORMAT_B8G8R8A8_UNORM,D3D12_RESOURCE_FLAG_NONE,
                                  kAllSrv,L"FrameWarp STALKER 2 HUD preview");
        if (!f.s2_preview) return;
        logf(Log::info,"STALKER2 HUD candidate %ux%u, %u alpha draws, format 90",f.w,f.h,draws);
    }
    record_copy(list,src,kAllSrv,f.s2_preview.Get(),nullptr,kAllSrv);
    ++captured;
}

"""+anchor)

# STALKER 2 and Cyberpunk never share a process. Reuse the t8 SRV and
# existing final draw, including the original-image route when warp skips.
warp("    const bool hudOnly=!warped && hudFallback;", """    unsigned s2_view=0;
    if (g_settings.stalker2_preview && !p.markerFlags && stalker2_active()) {
        std::lock_guard<std::mutex> guard(g_hud_mutex);
        if (f.s2_preview) {
            s2_view=unsigned(g_settings.stalker2_preview);
            write_srv(p.base+kBlitSrv+8,f.s2_preview.Get(),DXGI_FORMAT_B8G8R8A8_UNORM);
        }
    }
    const bool hudOnly=!warped && (hudFallback || s2_view);""")
warp("    write_srv(p.base+kBlitSrv+8,p.markerFlags?f.markerHUD.Get():nullptr,kWarpFormat);",
     "    if (!s2_view) write_srv(p.base+kBlitSrv+8,p.markerFlags?f.markerHUD.Get():nullptr,kWarpFormat);")
warp("        set_blit_params(L,view,(sightOnly||hudOnly)?4u:",
     "        if (s2_view) view=10u+s2_view;\n        set_blit_params(L,view,(sightOnly||hudOnly)?4u:")
anchor="float4 ps_main(V i) : SV_Target\n{"
both(anchor,anchor+"""
    [branch] if (debug_view>=11u && debug_view<=13u) {
        int3 q=int3(i.pos.xy,0);
        float4 layer=marker_hud.Load(q);
        if(debug_view==11u) return float4(layer.rgb*0.58,1);
        if(debug_view==12u) return float4(layer.aaa*0.58,1);
        float3 scene=convert==4u ? prior_or_scene.Load(q).rgb : warped.Load(q).rgb;
        return float4(lerp(scene,float3(0.10,0.65,0.15),saturate(layer.a)*0.85),1);
    }""")

# t8 is unused in the STALKER 2 final draw outside native UI preview.
# Only touch the converted, output-sized depth after Latewarp is done.
warp("    if (!s2_view) write_srv(p.base+kBlitSrv+8,p.markerFlags?f.markerHUD.Get():nullptr,kWarpFormat);",
"""    const bool s2_weapon = g_settings.s2_weapon && warped && !p.markerFlags && !sightFlags &&
        !g_settings.stalker2_preview && !g_settings.debug_view && !g_settings.cp_hud &&
        (filter_candidate || g_settings.s2_weapon_preview) && g_fg.on && !big_ui &&
        p.depth_source!=DepthSource::none && p.cam_match==2 && !p.cam.ngx &&
        p.cam.depth_ok && p.near_o>0 && p.far_o>p.near_o && stalker2_active();
    if (s2_weapon) write_srv(p.base+kBlitSrv+8,f.depth.Get(),kWarpDepthFormat);
    else if (!s2_view) write_srv(p.base+kBlitSrv+8,p.markerFlags?f.markerHUD.Get():nullptr,kWarpFormat);""")
warp("        if (s2_view) view=10u+s2_view;", """        if (s2_weapon) {
            barrier(L,f.depth.Get(),kNpsr,kAllSrv);
            view=g_settings.s2_weapon_preview?15u:14u;
        }
        if (s2_view) view=10u+s2_view;""")
warp("        if (sampleSource) barrier(L,sampleSource,kAllSrv,kNpsr);",
"""        if (s2_weapon) barrier(L,f.depth.Get(),kAllSrv,kNpsr);
        if (sampleSource) barrier(L,sampleSource,kAllSrv,kNpsr);""")
# Reuse the three padding floats before marker_to_ink. Never shift the matrix.
warp("""    if (filter_candidate) {
        s.matrix_ptr[32]=filtered?1.f:0.f;""",
"""    if (filter_candidate || s2_weapon) {
        s.matrix_ptr[32]=filtered?1.f:0.f;
        if (s2_weapon) {
            s.matrix_ptr[33]=1.f-p.near_o/p.far_o;
            s.matrix_ptr[34]=float(g_settings.s2_weapon_range);
            s.matrix_ptr[35]=float(g_settings.s2_weapon_strength)*.01f;
        }""")
both("float filter_rotation; row_major float4x4 marker_to_ink;",
     "float filter_rotation; float3 weapon_params; row_major float4x4 marker_to_ink;")
anchor="SamplerState linear_clamp : register(s0);"
both(anchor,anchor+"""
// Standard Z from kDepthConvert. Use near-plane multiples so UE units cancel.
float s2_foreground(float2 pixel)
{
    float2 uv=(pixel+0.5)/size;
    float region=smoothstep(.22,.40,uv.y)*(1-smoothstep(.30,.47,abs(uv.x-.5)));
    float d=marker_hud.SampleLevel(linear_clamp,uv,0).r;
    float inverseZ=1-d*weapon_params.x;
    return region*smoothstep(.8,1.2,inverseZ*weapon_params.y);
}
""")
anchor="            float2 xy = (src.xy / max(src.w,1e-6) * float2(0.5,-0.5) + 0.5) * size - 0.5;"
both(anchor,anchor+"""
            // Modify a single source coordinate, never blend two images of the gun.
            // Cover both ends of the displacement and taper beyond the silhouette.
            [branch] if ((debug_view==14u || debug_view==15u) && src.w>1e-6 &&
                         all(xy>=0) && all(xy<size-1) && i.pos.y>size.y*.20)
            {
                float2 dst=float2(p.xy);
                float2 delta=xy-dst;
                float protection=max(s2_foreground(dst),s2_foreground(xy));
                protection=max(protection,s2_foreground(dst+delta*.5));
                protection=max(protection,.5*max(s2_foreground(dst-.5*delta),s2_foreground(xy+.5*delta)));
                xy=lerp(xy,dst,saturate(protection*weapon_params.z));
            }""")
anchor="    if (debug_view == 1) c.rgb = lerp(c.rgb, float3(1, 0, 1) * peak, 0.6 * ui.Load(p).a);"
both(anchor,"""    [branch] if (debug_view==15u)
        c.rgb=lerp(c.rgb,float3(.06,.68,.12),.8*s2_foreground(float2(p.xy)));
"""+anchor)
