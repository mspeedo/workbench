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
"""    if (const unsigned id=s2diag::rec.epoch.load(std::memory_order_relaxed)) {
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
