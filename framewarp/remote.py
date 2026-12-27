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
