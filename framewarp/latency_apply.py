for name in ('latency.h','latency.inc','latency_ui.inc'):
    Path('src',name).write_text(insert(name),encoding='utf-8')
edit("camera.h",'#pragma once','#pragma once\n#include "latency.h"')
cp_after("camera.h",'bool mouse_at_f(int64_t qpc, double& x, double& y, bool* sampled = nullptr);',
         'void movement_reports(int64_t start,int64_t end,latency::Reports& reports);')
edit("camera.cpp",'double mouse_packet_period_qpc() {','''void movement_reports(int64_t start,int64_t end,latency::Reports& reports){
    std::lock_guard<std::mutex> lock(g_mouse_mutex);
    for(int i=0;i<g_edge_n;++i){
        const auto t=g_edges[(g_edge_next+kMouse-1-i)%kMouse].qpc;
        if(t<=start)break;
        if(t<=end)reports.add(t);
    }
}
double mouse_packet_period_qpc() {''')
warp('    PanSample pan;','    PanSample pan;\n    int64_t historyThrough=0;')
cp_after("warp.cpp","                            v.pan.raw_x = ay;","                            if(covered)v.historyThrough=v.pan.aim_time;")
cp_after("warp.cpp","static PresentTrace present_trace;",'#include "latency.inc"')
cp_after("warp.cpp","    present_trace.begin(swapchain,frame,trace_entry,foreground,mx,my);",
         "    turnMeter.begin(swapchain,foreground);")
cp_after("warp.cpp","        if(trace)trace->packet=packet_qpc;",'''        if(turnMeter.pending && submitted.fresh && submitted.valid && packet_qpc>0)
            turnMeter.end=submitted.historyThrough?std::min(packet_qpc,submitted.historyThrough):packet_qpc;''')
warp("    native_queue->ExecuteCommandLists(1, lists);\n    if (trace) {",'''    native_queue->ExecuteCommandLists(1, lists);
    if(turnMeter.end)turnMeter.submitted=qpc_now();
    if (trace) {''')
warp("void Warp::trace_finish(reshade::api::swapchain* sc) { present_trace.finish(sc); }",'''void Warp::trace_finish(reshade::api::swapchain* sc) {
    auto* row=sc==present_trace.chain?present_trace.row:nullptr;
    const auto now=qpc_now();
    present_trace.finish(sc);
    turnMeter.finish(sc,row,now);
}''')
edit("main.cpp",'    if(g_warp.capture_state()==1 && sc &&','    if((latency::show.load() || g_warp.capture_state()==1) && sc &&')
edit("main.cpp","void draw_overlay(reshade::api::effect_runtime*) {",'''#include "latency_ui.inc"
void draw_overlay(reshade::api::effect_runtime*) {''')
cp_after("main.cpp",'    if (ImGui::CollapsingHeader("Status", ImGuiTreeNodeFlags_DefaultOpen)) {','''        bool showLatency=latency::show.load();
        if(ImGui::Checkbox("Show mouse latency (FG)",&showLatency)){
            latency::lastUpdate=0;latency::show=showLatency;
        }
        if(ImGui::IsItemHovered())ImGui::SetTooltip("%s","Move the mouse continuously. Measures reports included in fresh warps until Present returns and, where available, a matching DXGI refresh. Excludes mouse hardware and panel response.");''')
for action in ("register","unregister"):
    cp_after("main.cpp","            reshade::"+action+"_overlay(nullptr, &draw_overlay);",
             "            reshade::"+action+"_event<reshade::addon_event::reshade_overlay>(draw_turn_latency);")
