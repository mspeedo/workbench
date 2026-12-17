"""Apply once to a clean JeanueOW/reflex2warp checkout at 0108301dee0c2bd22b558ed5398cdd1512f062fd."""
from pathlib import Path

def edit(name, old, new):
    path = Path("src", name)
    code = path.read_text(encoding="utf-8")
    assert code.count(old) == 1, (name, old)
    path.write_text(code.replace(old, new), encoding="utf-8")

Path("src/fg_lead.h").write_text(r'''#pragma once
#include <algorithm>
#include <cstdint>

namespace r2w {
// The caller already validated camera continuity and limited the horizon to
// one picture interval or 1/60 s. Never advance further, even with bad INI values.
inline int64_t fg_lead_ticks(int64_t budget, int64_t frequency, int percent, int cap_ms) {
    if (budget <= 0 || frequency <= 0) return 0;
    percent = std::clamp(percent, 10, 100);
    cap_ms = std::clamp(cap_ms, 0, 17);
    const auto scaled = budget / 100 * percent + budget % 100 * percent / 100;
    const auto cap = cap_ms ? frequency / 1000 * cap_ms + frequency % 1000 * cap_ms / 1000 : budget;
    // Zero means "no FG" in game_view. Preserve the FG path at low tick resolutions.
    return std::max<int64_t>(1, std::min(scaled, cap));
}
}
''', encoding="utf-8")
edit("settings.h", "int present_mode = 1;", """int fg_advance_percent = 100;
    int fg_max_ms = 0;
    int present_mode = 0;""")
edit("settings.cpp", 'f("PresentMode", s.present_mode);', '''f("PresentMode", s.present_mode);
    f("FGAdvancePercent", s.fg_advance_percent);
    f("FGMaxLeadMs", s.fg_max_ms);''')
edit("settings.cpp", "void load_settings() {", "static void read_settings_file() {")
edit("settings.cpp", "void save_settings() {", """void load_settings() {
    read_settings_file();
    auto& s = g_settings;
    s.fg_advance_percent = std::clamp(s.fg_advance_percent, 10, 100);
    s.fg_max_ms = std::clamp(s.fg_max_ms, 0, 17);
}

void save_settings() {""")
edit("settings.cpp", '#include <cstdio>', '#include <algorithm>\n#include <cstdio>')
edit("warp.h", "bool movement_warped = false;", """double fg_budget_ms = 0, fg_target_ms = 0;
    bool movement_warped = false;""")
edit("warp.cpp", '#include "warp.h"', '#include "warp.h"\n#include "fg_lead.h"')
edit("warp.cpp", "const bool timed = game_target(p, cam, target);", """const bool timed = game_target(p, cam, target);
    st.fg_budget_ms = st.fg_target_ms = 0;
    if (timed && g_fg.on) {
        st.fg_budget_ms = qpc_ms(target.lead);
        target.lead = fg_lead_ticks(target.lead, qpc_freq(),
            g_settings.fg_advance_percent, g_settings.fg_max_ms);
        st.fg_target_ms = qpc_ms(target.lead);
    }""")
edit("main.cpp", 'NAME = "Reflex2Warp";', 'NAME = "Universal FrameWarp (preview)";')
edit("main.cpp", "if (s.present_mode || !st.fg_on) {", """if (!s.present_mode && s.fg_support) {
            changed(ImGui::SliderInt("FG draw ahead", &s.fg_advance_percent, 10, 100, "%d%%", 0));
            changed(ImGui::SliderInt("FG maximum lead", &s.fg_max_ms, 0, 17,
                                    s.fg_max_ms ? "%d ms" : "Auto", 0));
            if (ImGui::Button("Reset FG timing")) {
                s.fg_advance_percent = 100;
                s.fg_max_ms = 0;
                changed(true);
            }
            if (st.fg_on && !st.overlay_mode && st.fg_budget_ms > 0)
                ImGui::Text("FG target %.2f ms of %.2f ms available (prediction only)",
                            st.fg_target_ms, st.fg_budget_ms);
            else ImGui::TextDisabled("Waiting for a timed FG picture");
        }
        if (s.present_mode || !st.fg_on) {""")

edit("settings.cpp","    read_settings_file();", """    read_settings_file();
    char flags[64]{};
    const DWORD n=GetEnvironmentVariableA("X36_FW_SETTINGS",flags,sizeof(flags));
    int on=0,pct=0,cap=0;
    if(n && n<sizeof(flags) && GetProcAddress(GetModuleHandleW(nullptr),"FrameWarpBenchV1") &&
       std::sscanf(flags,"%d,%d,%d",&on,&pct,&cap)==3) {
        g_settings.enabled=on!=0;
        g_settings.present_mode=0;
        g_settings.follow_game_camera=true;
        g_settings.pivot_mode=1;
        g_settings.weapon_mask=false;
        g_settings.auto_fov=true;
        g_settings.use_depth=true;
        g_settings.warp_movement=true;
        g_settings.fg_support=true;
        g_settings.fg_advance_percent=pct;
        g_settings.fg_max_ms=cap;
        g_settings.test_yaw=0;
        g_settings.debug_view=0;
        g_settings.skip_when_cursor=false;
        g_settings.skip_when_camera_still=false;
        g_settings.hud_enable=false;
        g_settings.latency_reduction=0;
    }""")
edit("settings.cpp","void save_settings() {",'''void save_settings() {
    if(GetProcAddress(GetModuleHandleW(nullptr),"FrameWarpBenchV1") && GetEnvironmentVariableA("X36_FW_SETTINGS",nullptr,0))return;''')
def insert(name):
    return Path(__file__).with_name(name).read_text(encoding="utf-8")
def warp(a,b): edit("warp.cpp",a,b)
warp('#include <vector>','#include <vector>\n#include <string>')
warp("struct Slot {",insert("bench.inc")+'\nstruct Slot {\n    BenchSlot bench;')
warp("        s.matrix.Reset();\n        s.stats.Reset();","        s.bench = BenchSlot{};\n        s.matrix.Reset();\n        s.stats.Reset();")
warp("// Warp in the game's frames: the frame",insert("bench_impl.inc")+"\n// Warp in the game's frames: the frame")
warp("    Frame& f = g_frame;\n    record_common(p, f.ui.Get()",'''    auto& bench=s.bench;
    bench_collect(bench);
    const bool observe=bench_start(bench,reinterpret_cast<ID3D12CommandQueue*>(queue->get_native()),L,bb,frame,p.generated);
    Frame& f = g_frame;
    record_common(p, f.ui.Get()''')
warp("    fg_camera(p, cam);\n    GameTarget target;",'''    fg_camera(p, cam);
    if(observe && (bench.mode>=6 || bench.probe)) {
        // Fixed yaw about the camera at the exact projection used by the host.
        cam.orbit=0;
        cam.pitch0=std::atan2(-.5f,std::hypot(5.5f,44.f));
        cam.vfov=1.f;
        cam.extra_yaw=bench.mode==6 ? 0.01745329252f : 0.f;
        if(bench.grab)bench_copy(bench,L,bb,false);
    }
    GameTarget target;''')
warp("    barrier(L, bb, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);\n    if (FAILED(L->Close())) {",'''    if(observe) {
        bench_copy(bench,L,bb,true);
        L->EndQuery(bench.heap.Get(),D3D12_QUERY_TYPE_TIMESTAMP,1);
        L->ResolveQueryData(bench.heap.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0,2,bench.times.Get(),0);
    }
    barrier(L, bb, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PRESENT);
    if (FAILED(L->Close())) {''')
warp("        s.active = warped && !clean;","        s.active = warped && !clean && !(observe && (bench.mode>=6 || bench.probe));")
warp("    st.warping = warped;\n    st.hud_source",'''    if(observe) {
        bench.pending=true;bench.ok=warped;
        bench.cpu=st.record_ms;
        bench.yaw=submitted.yaw*57.295779513+cam.extra_yaw*57.295779513;
        bench.lead=st.fg_target_ms;
        if(!g_fg.on && timed && cam.base.ok) {
            const auto now=qpc_now();
            auto aim=cam.direct?std::min(now,cam.base.t+qpc_freq()*16/1000):horizon_aim(target,cam.base.t,now);
            bench.lead=std::max(0.,qpc_ms(aim-cam.base.t));
        }
        // Submission estimate only. A late matrix update can change the final pose.
        bench.comparable=warped && timed && !p.generated && submitted.valid &&
            bench.mode>=2 && bench.mode<=4 && bench.lead>0;
        bench.error=0;
        if(bench.comparable) {
            UINT64 unused;double t,y0,y1;
            bench_host()(&unused,&t,bench.t,&y0);
            bench_host()(&unused,&t,bench.t+bench.lead*.001,&y1);
            bench.error=std::remainder(bench.yaw-(y1-y0),360.);
        }
    }
    st.warping = warped;
    st.hud_source''')

# Freeze only the paired check. Live mouse movement must never shift its target.
warp('submitted = game_view(now, cam, target, x, y);',
     'submitted = observe && bench.probe ? ab_view(bench,cam) : observe && bench.mode>=6 ? View{0,0,{},true,true} : game_view(now, cam, target, x, y);')
warp('submitted = game_view(qpc_now(), cam, target, x, y);',
     'submitted = observe && bench.probe ? ab_view(bench,cam) : observe && bench.mode>=6 ? View{0,0,{},true,true} : game_view(qpc_now(), cam, target, x, y);')

warp('    native_queue->ExecuteCommandLists(1, lists);\n    if (warped) g_lw.routes.submitted', '''    if(observe && bench.probe) {
        const double stamp=trace_ms();
        bench.age=stamp-bench.sample;
        bench.span=stamp-bench.first;
        bench.latest=trace_counts(int64_t(stamp));
    }
    native_queue->ExecuteCommandLists(1, lists);
    if (warped) g_lw.routes.submitted''')
