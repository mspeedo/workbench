# Companion-specific communication stays separate from the game's input and MFG hooks.
Path("src/fw_remote.h").write_text(insert("fw_remote.h"),encoding="utf-8")
for unit in ("main.cpp","warp.cpp","hud_capture.cpp"):
    edit(unit,'#include "warp.h"','#include "warp.h"\n#include "fw_remote.h"')
edit("main.cpp",'#include <algorithm>','#include <algorithm>\n#include <objbase.h>\n#include <mutex>')
anchor="HMODULE self_module() { return g_module; }"
edit("main.cpp",anchor,anchor+"\n"+insert("fw_remote.inc"))
edit("main.cpp","    reshade::log::message(static_cast<reshade::log::level>(level), text);",
     """    remote::note(text+prefix);
    reshade::log::message(static_cast<reshade::log::level>(level), text);""")
anchor="    changed(ImGui::Checkbox(\"Frame Warp on\", &s.enabled));"
edit("main.cpp",anchor,"    remote::panel();\n"+anchor)
anchor="    hud::on_present(g_warp.present_count());"
edit("main.cpp",anchor,"    if (remote::active) remote::tick(game_in_foreground());\n"+anchor)
edit("main.cpp","            reshade::unregister_overlay(nullptr, &draw_overlay);",
     """            remote::close_link();
            reshade::unregister_overlay(nullptr, &draw_overlay);""")
warp("            max_seconds=(request==6 || gpuTiming)?60:5;", """            max_seconds=(request==6 || gpuTiming)?60:5;
            if (const unsigned remote_seconds=remote::duration.load()) max_seconds=remote_seconds;""")
warp("        trace_state.store(ok?2:3);", """        if (!visual) remote::saved(name,ok);
        trace_state.store(ok?2:3);""")
warp("        if (stalker2_active()) {\n            trace->sceneSource", """        if (stalker2_active() || remote::active) {
            trace->sceneSource""")
edit("hud_capture.cpp","        const uint64_t span=stalker2::enabled() ? 8 : kTraceFrames;",
     """        const auto requested=remote::frames.load();
        const uint64_t span=requested ? requested : (stalker2::enabled() ? 8 : kTraceFrames);""")
edit("hud_capture.cpp","    if (s.target < 0 && !screen_sized(d)) return;", """    const bool extra=trace && remote::broad() && d.type==resource_type::texture_2d;
    if (s.target < 0 && !screen_sized(d) && !extra) return;""")
edit("hud_capture.cpp","    if (trace) {\n        s.run_res = res;", """    if (trace && (!remote::format.load() || remote::format.load()==unsigned(d.texture.format))) {
        s.run_res = res;""")
edit("hud_capture.cpp","    if (s.target < 0 && patterns && d.texture.samples", """    if (extra && !screen_sized(d)) return;
    if (s.target < 0 && patterns && d.texture.samples""")
edit("hud_capture.cpp","    return dev && screen_sized(dev->get_resource_desc(resource{res}));",
     """    if (!dev) return false;
    const auto d=dev->get_resource_desc(resource{res});
    if (remote::format.load() && unsigned(d.texture.format)!=remote::format.load()) return false;
    return screen_sized(d) || (remote::broad() && d.type==resource_type::texture_2d);""")
# Cache the existing DXBC/DXIL container digest, never shader bytecode.
edit("hud_capture.cpp","std::unordered_map<uint64_t, uint8_t> g_pipes;", """struct PipeMeta { uint8_t flags=0; uint64_t ps=0; };
std::unordered_map<uint64_t, PipeMeta> g_pipes;""")
edit("hud_capture.cpp","    g_pipes[pipe.handle] = info;", """    PipeMeta meta{info,0};
    for (uint32_t i=0;i<count;++i) {
        if (subobjects[i].type!=pipeline_subobject_type::pixel_shader || !subobjects[i].count || !subobjects[i].data) continue;
        const auto& shader=*static_cast<const shader_desc*>(subobjects[i].data);
        if (shader.code && shader.code_size>=20 && !std::memcmp(shader.code,"DXBC",4))
            std::memcpy(&meta.ps,static_cast<const uint8_t*>(shader.code)+4,8);
    }
    g_pipes[pipe.handle] = meta;""")
edit("hud_capture.cpp","    s.info = it != g_pipes.end() ? it->second : 0;", """    s.info = it != g_pipes.end() ? it->second.flags : 0;
    s.ps = it != g_pipes.end() ? it->second.ps : 0;""")
edit("hud_capture.cpp","    uint64_t run_res = 0, run_frame = 0, run_pipeline = 0;", """    uint64_t ps=0,run_ps=0;
    uint64_t run_res = 0, run_frame = 0, run_pipeline = 0;""")
edit("hud_capture.cpp","        if (!s.run_draws) s.run_pipeline = s.pipeline;", """        if (remote::frames.load(std::memory_order_relaxed) && s.run_draws && s.run_pipeline!=s.pipeline) {
            const auto target=s.run_res;
            flush_run(s);
            s.run_res=target;
        }
        if (!s.run_draws) {s.run_pipeline=s.pipeline;s.run_ps=s.ps;}""")
edit("hud_capture.cpp","(first pipeline %llx)", "(first pipeline %llx, ps %016llx)")
edit("hud_capture.cpp","static_cast<unsigned long long>(s.run_pipeline));",
     "static_cast<unsigned long long>(s.run_pipeline),static_cast<unsigned long long>(s.run_ps));")

# STALKER 2 discovery uses its own capture window, separate from HUD tracing.
Path("src/s2_discovery.h").write_text(insert("s2_discovery.h"),encoding="utf-8")
for unit in ("main.cpp","hooks.cpp","hud_capture.cpp"):
    edit(unit,'#include "warp.h"','#include "warp.h"\n#include "s2_discovery.h"')

edit("hooks.cpp","    camera::on_constants(c);\n\n    static std::atomic<int> logged{0};",
"""    const bool predict=s2ahead::percent.load(std::memory_order_relaxed) || c.qpc<s2ahead::drain.load();
    if ((predict || (s2cam::mode.load(std::memory_order_relaxed) && c.depth_ok)) &&
        c.has_index && c.orientation_ok && std::isfinite(proj[0]) && std::abs(proj[0])>0.05f) {
        constexpr double degrees=57.29577951308232;
        const double yaw=degrees*std::atan2(double(c.fwd[1]),double(c.fwd[0]));
        const double pitch=degrees*std::atan2(double(c.fwd[2]),std::hypot(double(c.fwd[0]),double(c.fwd[1])));
        const double hfov=2*degrees*std::atan(1.0/std::abs(double(proj[0])));
        if (predict) {
            std::lock_guard<std::mutex> guard(s2ahead::guard);
            if (auto* h=s2ahead::tracker.match(c.index,c.qpc,qpc_freq(),yaw,pitch,hfov)) {
                c.cp_handed_qpc=h->stamp;
                c.cp_lead_yaw=float(h->lead.yaw);
                c.cp_lead_pitch=float(h->lead.pitch);
                c.cp_has_lead=h->turned();
                c.s2_prediction=true;
                c.s2_held=h->held;
                c.s2_zoom_x=h->zoom_x;
                c.s2_zoom_y=h->zoom_y;
            }
        }
        if (s2cam::mode.load()) {
            std::lock_guard<std::mutex> guard(s2cam::test_mutex);
            if (s2cam::mode.load() && s2cam::trial.observe_sl(c.index,qpc_ms(c.qpc),yaw,pitch,hfov))
                ++s2cam::confirmed;
        }
    }
    if (const unsigned id=s2diag::rec.epoch.load(std::memory_order_relaxed)) {
        int64_t x=0,y=0,t=0;
        const bool ref=c.has_index && frame_ref(c.index,x,y,t);
        s2diag::Sample a{};
        a.frame=c.present; a.time=c.qpc; a.marker=ref?t:0; a.token=c.index;
        a.flags=unsigned(c.has_index)|(unsigned(c.orientation_ok)<<1)|(unsigned(c.position_ok)<<2)|
            (unsigned(c.depth_ok)<<3)|(unsigned(c.clip_ok)<<4);
        a.fov=c.vfov; a.near_z=c.near_dist;
        std::memcpy(a.forward,c.fwd,sizeof(a.forward));
        std::memcpy(a.pos,c.pos,sizeof(a.pos));
        std::memcpy(a.proj,proj,sizeof(a.proj));
        s2diag::rec.camera(id,a);
    }
    camera::on_constants(c);

    static std::atomic<int> logged{0};""")

def s2hud(a,b): edit("hud_capture.cpp",a,b)
s2hud("struct PipeMeta { uint8_t flags=0; uint64_t ps=0; };",
      "struct PipeMeta { uint8_t flags=0; uint64_t ps=0, vs=0; };")
s2hud("        if (subobjects[i].type!=pipeline_subobject_type::pixel_shader ||",
      """        const auto stage=subobjects[i].type;
        if ((stage!=pipeline_subobject_type::pixel_shader && stage!=pipeline_subobject_type::vertex_shader) ||""")
s2hud("std::memcpy(&meta.ps,", "std::memcpy(stage==pipeline_subobject_type::vertex_shader?&meta.vs:&meta.ps,")
s2hud("    uint64_t ps=0,run_ps=0;", """    uint64_t ps=0,run_ps=0,vs=0;
    unsigned discovery=0;
    s2diag::Target rt{};""")
s2hud("    s.ps = it != g_pipes.end() ? it->second.ps : 0;", """    s.ps = it != g_pipes.end() ? it->second.ps : 0;
    s.vs = it != g_pipes.end() ? it->second.vs : 0;""")
s2hud("void on_bind_render_targets(command_list* cmd,", """void discovery_target(command_list* cmd,ListState& s,uint32_t count,uint64_t res,resource_view depth_view) {
    s.discovery=s2diag::rec.epoch.load(std::memory_order_relaxed);
    if (!s.discovery) return;
    s.rt={0,0,0,count};
    if (!res && depth_view.handle) res=cmd->get_device()->get_resource_from_view(depth_view).handle;
    if (!res) return;
    const auto d=cmd->get_device()->get_resource_desc(resource{res});
    if (d.type==resource_type::texture_2d)
        s.rt={d.texture.width,d.texture.height,unsigned(d.texture.format),count};
}

void on_bind_render_targets(command_list* cmd,""")
for end,depth in [("}", "dsv"),("    return false;", "ds?ds->view:resource_view{}")]:
    anchor="    bind_target(cmd, s, res);\n"+end
    s2hud(anchor,"    discovery_target(cmd,s,count,res,"+depth+");\n"+anchor)
s2hud("uint32_t indices, uint32_t instances, uint32_t, int32_t, uint32_t) {",
"""uint32_t indices, uint32_t instances, uint32_t first_index, int32_t, uint32_t) {
    if (const unsigned id=s2diag::rec.epoch.load(std::memory_order_relaxed)) {
        if (watching() && indices>6 && instances && t_list.cmd==cmd && t_list.discovery==id) {
            const auto& s=t_list;
            const unsigned flags=unsigned(s.dsv)|(unsigned((s.info&kDepthTest)!=0)<<1)|
                (unsigned((s.info&kKnown)!=0)<<2)|(unsigned(s.info&kBlendMask)<<3);
            s2diag::rec.draw(id,g_warp.present_count(),qpc_now(),
                {s.vs,s.ps,indices,instances,first_index,flags,s.rt});
        }
    }""")

# These visual selectors are controlled locally, independently of bridge jobs.
for unit in ("s2_visual.h","s2_visual.inc"):
    Path("src",unit).write_text(insert(unit),encoding="utf-8")
edit("settings.h","#pragma once",'#pragma once\n#include "s2_visual.h"')
edit("settings.h","    int stalker2_preview = 0;", """    int stalker2_preview = 0;
    int s2_draw[s2visual::Count]{};""")
edit("settings.cpp",'    f("Stalker2HUDPreview", s.stalker2_preview);','''    f("Stalker2HUDPreview", s.stalker2_preview);
    for (unsigned i=0;i<s2visual::Count;++i) {
        f(s2visual::keys[i],s.s2_draw[i]);
        if (s.s2_draw[i]<0 || s.s2_draw[i]>2) s.s2_draw[i]=0;
    }''')
edit("main.cpp","    f8_down = down;", """    f8_down = down;
    const unsigned visual=g_settings.enabled && stalker2::enabled()?s2visual::pack(g_settings.s2_draw):0;
    if (visual!=s2visual::modes.load(std::memory_order_relaxed))
        s2visual::modes.store(visual,std::memory_order_relaxed);""")
anchor='            changed(ImGui::Checkbox("Protect weapon during fresh rotation (experimental)", &s.s2_weapon));'
edit("main.cpp",anchor,'''            if (ImGui::TreeNode("Geometry identification")) {
                ImGui::TextWrapped("Candidate groups. Highlight draws magenta. Hide stays active until changed, including after a restart.");
                const char* const modes[]={"Normal","Highlight","Hide"};
                bool edited=false;
                for (unsigned i=0;i<s2visual::Count;++i) {
                    ImGui::SetNextItemWidth(116.f);
                    edited |= ImGui::Combo(s2visual::labels[i], &s.s2_draw[i], modes, 3, -1);
                    if (s.s2_draw[i]) {
                        ImGui::TextDisabled("Matches this session: %u",s2visual::hits[i].load());
                        if (s.s2_draw[i]==1 && s2visual::failures[i].load())
                            ImGui::TextWrapped("Some highlights unavailable. Original draws kept.");
                    }
                }
                if (ImGui::Button("Restore all candidate draws")) {
                    for (int& mode:s.s2_draw) mode=0;
                    edited=true;
                }
                if (edited) { save_settings(); g_settings_dirty=false; }
                ImGui::TreePop();
            }
'''+anchor)
s2hud("#include <d3d12.h>","#include <d3d12.h>\n#include <d3dcompiler.h>\n#include <vector>")
s2hud("struct PipeMeta { uint8_t flags=0; uint64_t ps=0, vs=0; };",
      """struct PipeMeta { uint8_t flags=0; uint64_t ps=0, vs=0; ID3D12PipelineState* tint=nullptr; };""")
s2hud("    unsigned discovery=0;", """    unsigned discovery=0,colors=0;
    ID3D12PipelineState* tint=nullptr;""")
s2hud("void on_init_pipeline(device* dev, pipeline_layout,",
      '#include "s2_visual.inc"\nvoid on_init_pipeline(device* dev, pipeline_layout layout,')
s2hud("    std::unique_lock<std::shared_mutex> lock(g_pipe_mutex);\n    PipeMeta meta{info,0};",
      "    PipeMeta meta{info,0};")
s2hud("    g_pipes[pipe.handle] = meta;", """    if (stalker2::detected() && s2visual::color_pair(meta.vs,meta.ps))
        meta.tint=make_s2_tint(dev,layout,pipe,count,subobjects);
    std::unique_lock<std::shared_mutex> lock(g_pipe_mutex);
    g_pipes[pipe.handle] = meta;""")
s2hud("    s.vs = it != g_pipes.end() ? it->second.vs : 0;", """    s.vs = it != g_pipes.end() ? it->second.vs : 0;
    s.tint = it != g_pipes.end() ? it->second.tint : nullptr;""")
s2hud("    s.discovery=s2diag::rec.epoch.load(std::memory_order_relaxed);",
      "    s.colors=count;\n    s.discovery=s2diag::rec.epoch.load(std::memory_order_relaxed);")
s2hud("uint32_t first_index, int32_t, uint32_t) {",
      "uint32_t first_index, int32_t base_vertex, uint32_t first_instance) {")
s2hud("    on_draw_any(cmd, (indices == 3 || indices == 6) && instances == 1);",
"""    const unsigned modes=s2visual::modes.load(std::memory_order_relaxed);
    if (modes && watching() && t_list.cmd==cmd && t_list.dsv && t_list.pipeline) {
        const auto& s=t_list;
        const auto group=s2visual::match(s.vs,s.ps,indices,first_index,instances,s.colors);
        if (group!=s2visual::Count) {
            const unsigned mode=(modes>>(2*group))&3u;
            if (mode && s.colors) ++s2visual::hits[group];
            if (mode==s2visual::Hide) return true;
            if (mode==s2visual::Highlight && s.colors) {
                if (s.tint) {
                    auto* list=reinterpret_cast<ID3D12GraphicsCommandList*>(cmd->get_native());
                    auto* original=reinterpret_cast<ID3D12PipelineState*>(s.pipeline);
                    list->DrawIndexedInstanced(indices,instances,first_index,base_vertex,first_instance);
                    list->SetPipelineState(s.tint);
                    list->DrawIndexedInstanced(indices,instances,first_index,base_vertex,first_instance);
                    list->SetPipelineState(original);
                    return true;
                }
                ++s2visual::failures[group];
            }
        }
    }
    on_draw_any(cmd, (indices == 3 || indices == 6) && instances == 1);""")

# STALKER 2 camera discovery, controlled by the local selector only.
Path("src/s2_camera.h").write_text(insert("s2_camera.h"),encoding="utf-8")
edit("hooks.cpp","void poll() {",insert("s2_camera.inc")+"\nvoid poll() {\n    camera_probe::poll_camera();")
edit("settings.h","    bool s2_weapon = false;","    bool s2_draw_ahead = false;\n    int s2_ahead_percent = 100;\n    bool s2_camera_probe = false;\n    int s2_camera_test = 0;\n    bool s2_weapon = false;")
anchor='    f("Stalker2Enhancements", s.stalker2_enhancements);'
edit("settings.cpp",anchor,anchor+'''
    f("Stalker2CameraProbe", s.s2_camera_probe);
    f("Stalker2CameraYawTest", s.s2_camera_test);
    f("Stalker2DrawAhead", s.s2_draw_ahead);
    f("Stalker2DrawAheadPercent", s.s2_ahead_percent);
    if (s.s2_ahead_percent<1 || s.s2_ahead_percent>150) s.s2_ahead_percent=100;
    if (s.s2_draw_ahead || s.s2_camera_test<0 || s.s2_camera_test>2) s.s2_camera_test=0;''')
anchor="    f8_down = down;"
edit("main.cpp",anchor,anchor+"""
    const bool s2_on=g_settings.enabled && stalker2::enabled();
    const bool view_active=s2_on && (g_settings.s2_draw_ahead || g_settings.s2_camera_probe) &&
        !g_settings.present_mode && game_in_foreground();
    const bool ahead=view_active && g_settings.s2_draw_ahead && g_settings.use_markers &&
        g_settings.follow_game_camera && !g_settings.test_yaw && !g_settings.debug_view && !g_settings.stalker2_preview;
    const bool probe=(s2_on && g_settings.s2_camera_probe) || ahead;
    s2cam::select_mode(view_active && !g_settings.s2_draw_ahead?g_settings.s2_camera_test:0);
    s2ahead::configure(ahead?g_settings.s2_ahead_percent:0,qpc_now(),qpc_freq());
    if (probe!=s2cam::armed.load(std::memory_order_relaxed)) s2cam::armed.store(probe);""")
anchor='            if (ImGui::TreeNode("Geometry identification")) {'
edit("main.cpp",anchor,'''            if (ImGui::Checkbox("Draw Ahead##Stalker2",&s.s2_draw_ahead)) {
                if (s.s2_draw_ahead) s.s2_camera_test=0;
                save_settings(); g_settings_dirty=false;
            }
            ImGui::SetItemTooltip("Predict mouse rotation before UE renders. Moves the weapon too, including ADS. Aim may differ. Requires Reflex markers and Follow game camera.");
            if (s.s2_draw_ahead) {
                if (ImGui::SliderInt("Camera prediction##S2",&s.s2_ahead_percent,1,150,"%d%%",ImGuiSliderFlags_AlwaysClamp))
                    g_settings_dirty=true;
                if (ImGui::IsItemDeactivatedAfterEdit()) { save_settings(); g_settings_dirty=false; }
                double reach;
                unsigned turns,misses;
                {
                    std::lock_guard<std::mutex> guard(s2ahead::guard);
                    reach=s2ahead::tracker.reach;
                    turns=s2ahead::tracker.turns;
                    misses=s2ahead::tracker.misses;
                }
                ImGui::TextWrapped("Camera: %s | delay %.1f ms | predicted matches %u | mismatches %u",
                    s2cam::status[s2cam::state.load()],reach*1000,turns,misses);
                if (!s.use_markers || !s.follow_game_camera)
                    ImGui::TextWrapped("Enable Reflex markers and Follow game camera for Draw Ahead.");
            }
            if (ImGui::Checkbox("Camera discovery", &s.s2_camera_probe)) {
                save_settings(); g_settings_dirty=false;
            }
            ImGui::SetItemTooltip("Observe the UE camera during bridge s2view captures. Read only while the yaw test is off. Saves until manually changed. Restart after disabling to unload the hook.");
            if (s.s2_camera_probe && !s.s2_draw_ahead) {
                const char* const shifts[]={"Off","Right (+1 degree)","Left (-1 degree)"};
                if (ImGui::Combo("Camera yaw test",&s.s2_camera_test,shifts,3)) {
                    save_settings(); g_settings_dirty=false;
                }
                ImGui::SetItemTooltip("Stationary test only. Changes the UE view before rendering. Aim may differ. Saved until manually switched off.");
                if (s.s2_camera_test) {
                    ImGui::TextWrapped("Stand still and do not fire. %s | UE writes %u | Streamline matches %u",
                        s2cam::locked.load()?"Locked":"Waiting for a stable view",s2cam::applied.load(),s2cam::confirmed.load());
                }
                ImGui::TextWrapped("Camera probe: %s. Calls %u, valid capture samples %u.",
                    s2cam::status[s2cam::state.load()],s2cam::calls.load(),s2cam::valid.load());
            }
'''+anchor)

# Reuse the pre-render lead fields and FMS compensation from cp_engine.py.
Path("src/s2_ahead.h").write_text(insert("s2_ahead.h"),encoding="utf-8")
for unit in ("main.cpp","warp.cpp","hooks.cpp"):
    cp_after(unit,'#include "warp.h"','#include "s2_ahead.h"')
cp_after("hooks.cpp","        r.frame.store(frame, std::memory_order_release);",
         "        s2ahead::marker.store(frame,std::memory_order_release);")
cp_after("camera.h","    int64_t cp_handed_qpc = 0;", """    bool s2_prediction = false, s2_held = false;
    double s2_zoom_x = 0, s2_zoom_y = 0;""")
warp("        if (g_settings.fg_fresh_mouse && target.follow && !cam.direct && cam.extra_yaw == 0 &&",
     "        if (g_settings.fg_fresh_mouse && !p.cam.s2_held && target.follow && !cam.direct && cam.extra_yaw == 0 &&")
cp_after("warp.cpp","        stalker2::optic.apply(p.cam.vfov,yaw,pitch,g_settings.sens_auto);",
"""        if (p.cam.s2_prediction) {
            yaw=s2ahead::corrected(yaw,p.cam.s2_zoom_x);
            pitch=s2ahead::corrected(pitch,p.cam.s2_zoom_y);
        }""")
cp_after("warp.cpp","    if (warped) cp_engine::note_warp_active(qpc_now(), (p.cam_match == 2 && (!g_fg.on || g_fg.cadence.original())) ? p.cam.cp_handed_qpc : 0);",
"""    if (s2ahead::percent.load(std::memory_order_relaxed) && warped && p.cam_match==2 &&
        p.cam.s2_prediction && !p.cam.ngx && (!g_fg.on || g_fg.cadence.original()) &&
        cam.orbit==0 && (!g_settings.sens_auto || camera::measured().yaw_ok)) {
        const auto when=qpc_now();
        std::lock_guard<std::mutex> lock(s2ahead::guard);
        s2ahead::tracker.presented(when,qpc_ms(when-p.cam.cp_handed_qpc)*.001,
                                   cam.yaw_per_count,cam.pitch_per_count);
    }""")

# Ordinary camera following targets an unpredicted pose. FMS does its own
# subtraction at the marker and must still see the rendered rotation.
cp_after("camera.h","    bool smooth_picture = false;", "    bool unlead_s2 = false;")
cp_after("camera.cpp","struct Sample {", "    float s2_yaw=0,s2_pitch=0;")
cp_after("camera.cpp","            e.pitch = f.pitch;",
"""            if (options.unlead_s2 && f.s2_prediction) {
                e.s2_yaw=f.cp_lead_yaw;
                e.s2_pitch=f.cp_lead_pitch;
            }""")
cp_after("camera.cpp","    r.pitch = s.pitch - base.pitch;",
         "    r.yaw -= s.s2_yaw; r.pitch -= s.s2_pitch;")
cp_after("warp.cpp","    options.smooth_picture = phase && c.character_mask;",
         "    options.unlead_s2 = true;")

# Resolve the present token before rotating camera state. Reuse the
# existing batch query, including on an early marker.
warp("        const uint32_t batch = first && g_settings.fg_support ? camera::batch_size(g_fg.index, qpc_now()) : 0;", "")
warp("        const bool first = !cadence.have_index || g_fg.index != cadence.index;",
"""        bool first = !cadence.have_index || g_fg.index != cadence.index;
        const uint32_t batch = first && g_settings.fg_support ? camera::batch_size(g_fg.index, qpc_now()) : 0;
        if (first && cadence.have_index && g_fg.current_ok && g_settings.fg_support &&
            s2ahead::percent.load(std::memory_order_relaxed) &&
            s2ahead::finish_four(cadence.index,g_fg.index,cadence.size,cadence.place,cadence.reported,batch)) {
            g_fg.index=cadence.index;
            first=false;
        }""")
