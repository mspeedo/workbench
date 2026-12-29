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
    s.fg_smoothing_ms = std::clamp(s.fg_smoothing_ms, 1, 40);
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
edit("main.cpp", 'NAME = "Reflex2Warp";', 'NAME = "Universal FrameWarp";')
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
    const bool gpuTrace=trace && present_trace.gpuTiming && !observe &&
        trace_gpu_begin(s.traceGpu,reinterpret_cast<ID3D12CommandQueue*>(queue->get_native()),L);
    Frame& f = g_frame;
    record_common(p, f.ui.Get()''')
warp("    fg_camera(p, cam);\n    GameTarget target;",'''    fg_camera(p, cam);
    if(observe && bench.mode>=6) {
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
warp("        s.active = warped && !clean;","        s.active = warped && !clean && !(observe && bench.mode>=6);")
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
     'submitted = observe && bench.mode>=6 ? View{0,0,{},true,true} : game_view(now, cam, target, x, y);')
warp('submitted = game_view(qpc_now(), cam, target, x, y);',
     'submitted = observe && bench.mode>=6 ? View{0,0,{},true,true} : game_view(qpc_now(), cam, target, x, y);')

# ------------------------------------------------------------------------------
# Fresh mouse sampling (FG), Causal Virtual Aim Clock, Burst Present Pacing,
# HUD-compatible 5-tap Catmull-Rom Subpixel Rotation, and 8-slot command ring.
# ------------------------------------------------------------------------------
Path("src/fresh_mouse.h").write_text(insert("fresh_mouse.h"), encoding="utf-8")

edit("settings.h", "int fg_advance_percent = 100;", """bool fg_fresh_mouse = true;
    bool fg_aim_clock = true;
    int fg_smoothing_ms = 20;
    bool fg_burst_pace = true;
    bool fg_subpixel = true;
    int fg_advance_percent = 100;""")
edit("settings.cpp", 'f("FGMaxLeadMs", s.fg_max_ms);', '''f("FGMaxLeadMs", s.fg_max_ms);
    f("FGFreshMouse", s.fg_fresh_mouse);
    f("FGAimClock", s.fg_aim_clock);
    f("FGMouseSmoothingMaxMs", s.fg_smoothing_ms);
    f("FGBurstPace", s.fg_burst_pace);
    f("FGSubpixel", s.fg_subpixel);''')
edit("warp.h", "double fg_budget_ms", """bool fresh_mouse_used = false;
    double fg_budget_ms""")
edit("warp.h", "    // ReShade events.", """    // ReShade events.
    void trace_finish(reshade::api::swapchain* sc);
    int capture_state() const;""")

edit("main.cpp", "void on_reshade_present(", """void finish_trace(reshade::api::command_queue*,reshade::api::swapchain* sc) {
    if(g_warp.capture_state()==1 && sc && sc->get_device()->get_api()==reshade::api::device_api::d3d12)
        g_warp.trace_finish(sc);
}

void on_reshade_present(""")
for fn in ("register_event", "unregister_event"):
    line = f"            reshade::{fn}<reshade::addon_event::present>(on_present);"
    edit("main.cpp", line, line + f"\n            reshade::{fn}<reshade::addon_event::finish_present>(finish_trace);")

edit("main.cpp",
'''        ImGui::TextWrapped("The trace lists what the game does with screen-sized textures (draws, compute, copies), to find where its HUD "
                           "is drawn when the HUD is not kept in place.");''',
'''        ImGui::TextWrapped("The trace lists what the game does with screen-sized textures (draws, compute, copies), to find where its HUD "
                           "is drawn when the HUD is not kept in place.");
        if (!s.present_mode) {
            ImGui::Separator();
            const int traceStatus=g_warp.capture_state();
            ImGui::BeginDisabled(traceStatus==1 || traceStatus>=4);
            if(ImGui::Button("Record frame timing in 4s"))g_warp.request_capture(0);
            if(ImGui::Button("Record timing + pixel strips in 4s"))g_warp.request_capture(1);
            if(ImGui::Button("Record 60s diagnostic session in 4s"))g_warp.request_capture(2);
            if(ImGui::Button("Record 60s diagnostic + GPU timings in 4s"))g_warp.request_capture(3);
            ImGui::TextDisabled("GPU timing adds timestamp queries during capture only.");
            ImGui::EndDisabled();
            if(traceStatus==1) {
                if(ImGui::Button("Stop & save recording"))g_warp.stop_capture();
            }
            ImGui::TextWrapped("Timing/pixel captures record 5s; diagnostic session records up to 60s (24576 frames) to FrameWarp-*.csv.");
            switch(g_warp.capture_state()) {
            case 4: case 5: case 6: case 8: ImGui::TextDisabled("Close the overlay. Capture starts shortly.");break;
            case 1: ImGui::TextDisabled("Recording frame timing...");break;
            case 7: ImGui::TextDisabled("Saving capture...");break;
            case 2: ImGui::TextDisabled("Capture saved. See ReShade.log for the filename.");break;
            case 3: ImGui::TextWrapped("Could not save capture. Check folder permissions and ReShade.log.");break;
            }
        }''')

edit("main.cpp", '            if (ImGui::Button("Reset FG timing")) {', '''            changed(ImGui::Checkbox("Fresh mouse sampling (FG)", &s.fg_fresh_mouse));
            if (s.fg_fresh_mouse) {
                changed(ImGui::Checkbox("Mouse smoothing", &s.fg_aim_clock));
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Smooth small turns by interpolating mouse input between packets. Disable to use live mouse counts.");
                if (s.fg_aim_clock) {
                    changed(ImGui::SliderInt("Max smoothing delay", &s.fg_smoothing_ms, 1, 40, "%d ms", ImGuiSliderFlags_AlwaysClamp));
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Limits how far back smoothing samples mouse history, including on restart. Lower values can make bursts less smooth. Rendering and display delay are separate.");
                }
                changed(ImGui::Checkbox("Burst present pacing (FG)", &s.fg_burst_pace));
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Space burst-submitted FG pictures evenly across the frame interval (slot 0 submits immediately) to sample fresh 1000 Hz input right before each flip.");
                changed(ImGui::Checkbox("Subpixel rotation", &s.fg_subpixel));
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Anti-ringed 5-tap Catmull-Rom subpixel filter for first-person turns, including with separated HUD. Eliminates pixel-grid crawl and bilinear sharpness pulsing.");
                if (!s.follow_game_camera || !s.use_markers)
                    ImGui::TextWrapped("Enable camera following and Reflex markers for fresh mouse input.");
                else if (st.fresh_mouse_used)
                    ImGui::TextDisabled("Fresh mouse active on the last picture");
                else
                    ImGui::TextWrapped("Standard timing in use. Fresh input needs mouse motion, calibrated sensitivity and a matched Reflex camera.");
            }
            if (ImGui::Button("Reset FG timing")) {
                s.fg_fresh_mouse = true;
                s.fg_aim_clock = true;
                s.fg_smoothing_ms = 20;
                s.fg_burst_pace = true;
                s.fg_subpixel = true;''')

# Surface Mouse input source + live Hz right inside the top-level Status section as well as Details.
edit("main.cpp",
     '        } else {\n            ImGui::Text("Game %.0f fps", st.game_fps);\n        }',
     '''        } else {
            ImGui::Text("Game %.0f fps", st.game_fps);
        }
        {
            const bool input_ok = g_input.alive();
            yes_no("Mouse input:", input_ok, g_input.status(), g_input.status());
        }''')

# 8-slot in-game command ring so 4x-6x MFG bursts never stall on GPU fences.
warp("constexpr int kSlots = 4;                 // game-queue frames the add-on can have in flight",
     "constexpr int kSlots = 8;                 // game-queue frames the add-on can have in flight")
warp("if (!consumed && e.has_index && int32_t(t.index - e.index) < 3 && ms_since(e.qpc) < kDifferenceLifetimeMs) continue;",
     "if (!consumed && e.has_index && int32_t(t.index - e.index) < kSlots - 1 && ms_since(e.qpc) < kDifferenceLifetimeMs) continue;")

# Packet-edge interpolated mouse history (mouse_at_f) for sub-millisecond timing across 125 Hz-8000 Hz mice.
edit("camera.h", "bool mouse_at(int64_t qpc, int64_t& x, int64_t& y, bool* sampled = nullptr);",
     """bool mouse_at(int64_t qpc, int64_t& x, int64_t& y, bool* sampled = nullptr);
void reset_mouse_history();
void record_mouse_event(int64_t event_qpc, int64_t x, int64_t y);
bool mouse_at_f(int64_t qpc, double& x, double& y, bool* sampled = nullptr);
double mouse_packet_period_qpc();""")

edit("camera.cpp", "MouseSample g_mouse[kMouse];\nint g_mouse_next = 0, g_mouse_n = 0;",
     """MouseSample g_mouse[kMouse];
int g_mouse_next = 0, g_mouse_n = 0;
MouseSample g_edges[kMouse];
int g_edge_next = 0, g_edge_n = 0;
double g_pkt_period_qpc = 0.0;""")

edit("camera.cpp", """    y = a.y + std::llround(double(b.y - a.y) * t);
    return true;
}""", """    y = a.y + std::llround(double(b.y - a.y) * t);
    return true;
}

void reset_mouse_history() {
    // Movement while F8 was off must never be interpolated into the first
    // frame after resume. Refill both rings from current samples.
    std::lock_guard<std::mutex> lock(g_mouse_mutex);
    g_mouse_next = g_mouse_n = g_edge_next = g_edge_n = 0;
    g_pkt_period_qpc = 0.0;
}

void record_mouse_event(int64_t event_qpc, int64_t x, int64_t y) {
    if (event_qpc <= 0) return;
    std::lock_guard<std::mutex> lock(g_mouse_mutex);
    if (g_edge_n > 0) {
        const MouseSample& last = g_edges[(g_edge_next + kMouse - 1) % kMouse];
        // The GameInput callback and render threads can arrive out of order.
        if (event_qpc <= last.qpc || (x == last.x && y == last.y)) return;
        const double dt = double(event_qpc - last.qpc);
        const double max_dt = double(qpc_freq()) * 0.025;
        if (dt > 0.0 && dt <= max_dt) {
            g_pkt_period_qpc = g_pkt_period_qpc > 0.0
                ? g_pkt_period_qpc + 0.12 * (dt - g_pkt_period_qpc)
                : dt;
        }
    }
    g_edges[g_edge_next] = MouseSample{event_qpc, x, y};
    g_edge_next = (g_edge_next + 1) % kMouse;
    g_edge_n = std::min(g_edge_n + 1, kMouse);
}

double mouse_packet_period_qpc() {
    std::lock_guard<std::mutex> lock(g_mouse_mutex);
    return g_edge_n >= 2 ? g_pkt_period_qpc : 0.0;
}

bool mouse_at_f(int64_t qpc, double& x, double& y, bool* sampled) {
    std::lock_guard<std::mutex> lock(g_mouse_mutex);
    if (sampled) *sampled = false;
    // Prefer packet-edge interpolation so every polling rate (125 Hz-8000 Hz)
    // reconstructs as a smooth ramp instead of a zero-order-hold staircase.
    if (g_edge_n >= 2) {
        const int e_old = (g_edge_next + kMouse - g_edge_n) % kMouse;
        const MouseSample& e_first = g_edges[e_old];
        const MouseSample& e_last = g_edges[(g_edge_next + kMouse - 1) % kMouse];
        if (qpc >= e_last.qpc) {
            x = double(e_last.x);
            y = double(e_last.y);
            if (sampled) *sampled = true;
            return true;
        }
        if (qpc >= e_first.qpc) {
            int lo = 0, hi = g_edge_n - 1;
            while (hi - lo > 1) {
                const int mid = (lo + hi) / 2;
                if (g_edges[(e_old + mid) % kMouse].qpc <= qpc)
                    lo = mid;
                else
                    hi = mid;
            }
            const MouseSample& a = g_edges[(e_old + lo) % kMouse];
            const MouseSample& b = g_edges[(e_old + hi) % kMouse];
            const double span = double(b.qpc - a.qpc);
            const double freq = double(qpc_freq());
            const double active_gap = std::max(freq * 0.025, 3.0 * g_pkt_period_qpc);
            double t = 0.0;
            if (span > 0.0) {
                if (span <= active_gap) {
                    t = double(qpc - a.qpc) / span;
                } else {
                    const double pkt = std::clamp(g_pkt_period_qpc, freq * 0.000125, freq * 0.012);
                    const double start = double(b.qpc) - pkt;
                    t = double(qpc) <= start ? 0.0 : std::clamp((double(qpc) - start) / pkt, 0.0, 1.0);
                }
            }
            x = double(a.x) + double(b.x - a.x) * t;
            y = double(a.y) + double(b.y - a.y) * t;
            if (sampled) *sampled = true;
            return true;
        }
    }
    if (!g_mouse_n) return false;
    const int oldest = (g_mouse_next + kMouse - g_mouse_n) % kMouse;
    const MouseSample& last = g_mouse[(g_mouse_next + kMouse - 1) % kMouse];
    const MouseSample& first = g_mouse[oldest];
    if (sampled) *sampled = qpc >= first.qpc && qpc <= last.qpc;
    if (qpc >= last.qpc) {
        x = double(last.x);
        y = double(last.y);
        return true;
    }
    if (qpc < first.qpc) {
        x = double(first.x);
        y = double(first.y);
        return false;
    }
    int lo = 0, hi = g_mouse_n - 1;
    while (hi - lo > 1) {
        const int mid = (lo + hi) / 2;
        if (g_mouse[(oldest + mid) % kMouse].qpc <= qpc)
            lo = mid;
        else
            hi = mid;
    }
    const MouseSample& a = g_mouse[(oldest + lo) % kMouse];
    const MouseSample& b = g_mouse[(oldest + hi) % kMouse];
    const double t = b.qpc > a.qpc ? double(qpc - a.qpc) / double(b.qpc - a.qpc) : 0.0;
    x = double(a.x) + double(b.x - a.x) * t;
    y = double(a.y) + double(b.y - a.y) * t;
    return true;
}""")

# Wire Fresh Mouse, AimClock, Soft-Knee Limit, BurstPacer, Catmull-Rom Subpixel, and PresentTrace into warp.cpp.
warp('#include "fg_lead.h"', '#include "fg_lead.h"\n#include "fresh_mouse.h"')
warp("struct Slot {\n    BenchSlot bench;", """struct TraceGpu {
    ComPtr<ID3D12QueryHeap> heap;
    ComPtr<ID3D12Resource> times;
    UINT64 frequency=0;
    unsigned id=0;
    int64_t start=0;
};
struct Slot {
    TraceGpu traceGpu;
    BenchSlot bench;
    ComPtr<ID3D12Resource> strip;
    DXGI_FORMAT strip_format=DXGI_FORMAT_UNKNOWN;
    unsigned strip_id=0;
    int64_t strip_start=0;""")
warp("        s.bench = BenchSlot{};", """        s.bench = BenchSlot{};
        s.traceGpu=TraceGpu{};
        s.strip.Reset();
        s.strip_id=0;""")
row_code,trace_code=insert("present_trace.inc").split("struct PresentTrace {")
warp("struct View {",row_code+"struct View {")
warp("struct Prep {","struct Prep {\n    PresentRow* trace=nullptr;")
anchor="    if (!begin_frame(p, st)) return;\n    Slot& s = *p.slot;\n    ID3D12GraphicsCommandList* L = p.L;"
warp(anchor,"    p.trace=present_trace.row;\n"+anchor)
warp("    if (done < s.fence_value) {", """    if (done < s.fence_value) {
        if(p.trace)p.trace->fenceStart=qpc_now();""")
warp("        done = g_dev.fence->GetCompletedValue();\n    }\n    g_dev.next_slot", """        if(p.trace)p.trace->fenceEnd=qpc_now();
        done = g_dev.fence->GetCompletedValue();
    }
    g_dev.next_slot""")
warp("// Warp in the game's frames: the frame",
     "static std::atomic<int> trace_state{0};\nstruct PresentTrace {" + trace_code + "\n// Warp in the game's frames: the frame")
warp("void Warp::on_present(reshade::api::command_queue* queue, reshade::api::swapchain* swapchain) {", """void Warp::trace_finish(reshade::api::swapchain* sc) { present_trace.finish(sc); }
int Warp::capture_state() const { return trace_state.load(); }
void Warp::request_capture(int mode){trace_state.store(mode==3?8:mode==2?6:(mode==1?5:4));}
void Warp::stop_capture(){if(trace_state.load()==1)trace_state.store(7);}

void Warp::on_present(reshade::api::command_queue* queue, reshade::api::swapchain* swapchain) {
    const auto trace_entry=qpc_now();""")
warp("    if (foreground) handle_keys();", """    present_trace.begin(swapchain,frame,trace_entry,foreground,mx,my);""")

# GameInput owns movement detection even while the matrix worker is parked.
remove_anchor = Path("src/warp.cpp").read_text(encoding="utf-8")
a = remove_anchor.index("    // Moved, not just nudged:", remove_anchor.index("bool latch_once()"))
b = remove_anchor.index("    bool any = false;", a)
warp(remove_anchor[a:b], "")
warp("std::atomic<int64_t> g_mouse_moved{0};  // when the mouse last moved (QPC, latch thread)", "")
warp("bool latch_once() {", """// The predicate survives a submission racing the final idle scan.
SRWLOCK latch_lock = SRWLOCK_INIT;
CONDITION_VARIABLE latch_cv = CONDITION_VARIABLE_INIT;
bool latch_pending = false;

void wake_latch() {
    AcquireSRWLockExclusive(&latch_lock);
    latch_pending = true;
    ReleaseSRWLockExclusive(&latch_lock);
    WakeConditionVariable(&latch_cv);
}

bool latch_once() {""")
warp("        const bool busy = latch_once();", """        if (!latch_once()) {
            AcquireSRWLockExclusive(&latch_lock);
            while (!latch_pending && !g_latch_stop.load())
                SleepConditionVariableSRW(&latch_cv, &latch_lock, INFINITE, 0);
            latch_pending = false;
            ReleaseSRWLockExclusive(&latch_lock);
            continue;
        }""")
warp("        due.QuadPart = busy ? -5000 : -10000;  // 0.5 ms while a frame waits for the GPU, else 1 ms",
     "        due.QuadPart = -5000;  // 0.5 ms only while a matrix needs late updates")
warp("    g_latch_stop = true;", "    g_latch_stop = true;\n    wake_latch();")
warp("        ps.held[0] = shown.color;", """        if (!fixed_refresh && in.route != WarpRoute::clean) wake_latch();
        ps.held[0] = shown.color;""")
# Keep the raw history ring for mode changes, but avoid the extra camera
# history lock while F8 is off. Packet edges come directly from GameInput.
warp("    g_input.read(mx, my);", """    const bool need_history = g_settings.enabled || g_calibrating || trace_state.load() == 1;
    g_input.enable_history(need_history);
    g_input.read(mx, my);""")
warp("    g_hist_qpc[frame % 32] = qpc_now();",
     """    g_hist_qpc[frame % 32] = qpc_now();
    if (need_history) camera::record_mouse(g_hist_qpc[frame % 32], mx, my);""")

warp("    float reach = 1.0f;   // ... then this share of the rest of the way to the newest input (the latency setting)", """    float reach = 1.0f;   // ... then this share of the rest of the way to the newest input (the latency setting)
    FreshMouse fresh;
    FreshHistory previous;
    unsigned fresh_place = 0;
    int64_t interval = 0;
    bool aim_clock = false;
    int smoothing_ms = 20;
    bool rotation_only = false;
    unsigned fresh_size = 0;
    uint64_t fresh_frame = 0;""")
# Only the final present-thread evaluation gets a row. Never retain it in a latch target.
for suffix,extra in [(" = 1.0f);"," = 1.0f, PresentRow* diag=nullptr);"), (") {",", PresentRow* diag) {")]:
    signature="View game_view(int64_t now, CamParams c, const GameTarget& target, int64_t x, int64_t y, float phase"
    warp(signature+suffix,signature+extra)

warp("bool sampled = false;  // the requested time was covered by input history",
     "bool sampled = false;  // the requested time was covered by input history\n    bool fresh = false;\n    PanSample pan;")

warp("    auto& bench=s.bench;", """    auto* trace=p.trace;
    if (s.strip_id) trace_read_strip(s);
    auto& bench=s.bench;""")
warp("    const bool timed = game_target(p, cam, target);", """    if(gpuTrace)L->EndQuery(s.traceGpu.heap.Get(),D3D12_QUERY_TYPE_TIMESTAMP,1);
    static thread_local FreshHistory last_fresh;
    const bool timed = game_target(p, cam, target);
    if(trace) {
        trace->matched=p.cam_match;trace->timed=timed;
        trace->sx=cam.yaw_per_count;trace->sy=cam.pitch_per_count;
        trace->pose=cam.base;trace->fov=cam.vfov;
    }""")

warp("        st.fg_target_ms = qpc_ms(target.lead);", """        st.fg_target_ms = qpc_ms(target.lead);
        if (g_settings.fg_fresh_mouse && target.follow && !cam.direct && cam.extra_yaw == 0 &&
            g_settings.use_markers && p.cam_match == 2 && p.cam.has_index && p.cam.index == p.present_index &&
            (!observe || bench.mode == 1) &&
            (mouse_in_use(qpc_now()) || recent_fine_motion(g_input.last_event_qpc(), qpc_now(), qpc_freq())) &&
            camera::follows_mouse() == 1 &&
            (!g_settings.sens_auto || camera::measured().yaw_ok)) {
            FreshMouse ref;
            const auto& end = g_fg.current.base;
            camera::Motion motion;
            camera::MotionOptions options;
            options.in_game = true;
            options.orbit = cam.orbit;
            if (hooks::frame_ref(p.present_index, ref.x, ref.y, ref.marker) &&
                fresh_marker_valid(ref.marker, end.t, qpc_now(), qpc_freq()) &&
                end.ok && !end.ngx && cam.base.t <= end.t &&
                camera::motion_at(end.t, cam.base, false, motion, options) &&
                motion.sampled && motion.known == end.t) {
                ref.to_marker_yaw = motion.yaw;
                ref.to_marker_pitch = motion.pitch;
                camera::Motion group_motion;
                if (g_fg.cadence.place == 0 && g_fg.prev_ok && g_fg.prev.base.ok &&
                    g_fg.prev.base.t < end.t &&
                    camera::motion_at(end.t, g_fg.prev.base, false, group_motion, options) &&
                    group_motion.sampled && group_motion.known == end.t) {
                    ref.group_yaw = group_motion.yaw;
                    ref.group_pitch = group_motion.pitch;
                    ref.has_group_delta = true;
                }
                target.fresh = ref;
                target.previous = last_fresh;
                target.fresh_frame = frame;
                target.fresh_size = g_fg.cadence.size;
                target.aim_clock = g_settings.fg_aim_clock;
                target.smoothing_ms = g_settings.fg_smoothing_ms;
                target.fresh_place = g_fg.cadence.place;
                target.interval = (end.t - g_fg.prev.base.t) / target.fresh_size;
            }
        }""")

warp("    View submitted;", """    target.rotation_only = target.fresh.marker && g_settings.fg_subpixel &&
        !cam.direct && cam.orbit == 0 && g_settings.debug_view == 0;
    View submitted;""")
warp("        in.route = select_route(cam, h, frame, now, game_aim_elapsed(cam, target, now), [&] {",
     "        in.route = target.fresh.marker ? WarpRoute::live : select_route(cam, h, frame, now, game_aim_elapsed(cam, target, now), [&] {")

warp("        v.sampled = v.sampled && fg && aim == c.base.t + target.lead;", """        v.sampled = v.sampled && fg && aim == c.base.t + target.lead;
        if (fg && target.fresh.marker) {
            float yaw, pitch;
            if (fresh_rotation(target.fresh, now, qpc_freq(), x, y, c.yaw_per_count, c.pitch_per_count, yaw, pitch)) {
                v.pan = {now, x, y, target.fresh.marker, target.fresh_place,
                         target.fresh.to_marker_yaw, target.fresh.to_marker_pitch};
                if(diag)diag->aimSource="current";
                v.pan.raw_x = yaw;
                v.pan.raw_y = pitch;
                if (target.aim_clock && target.interval > 0) {
                    const auto& prev = target.previous.pan;
                    const bool same_stream = target.previous.stamp &&
                        target.previous.frame + 1 == target.fresh_frame &&
                        target.previous.size == target.fresh_size &&
                        now >= target.previous.stamp && now - target.previous.stamp <= qpc_freq() / 20 &&
                        std::fabs(c.vfov - target.previous.fov) < .02f;
                    const bool first = same_stream && target.fresh_place == 0 &&
                        prev.place + 1 == target.fresh_size && prev.marker < target.fresh.marker;
                    const bool next = same_stream && target.fresh_place == prev.place + 1 &&
                        prev.marker == target.fresh.marker;
                    const bool cont = first || next;
                    if (aim_clock_step(v.pan, prev, cont, now, target.interval, qpc_freq(),
                                       target.fresh_place, target.fresh_size, camera::mouse_packet_period_qpc(),
                                       target.smoothing_ms)) {
                        if (cont) {
                            v.pan.step_x = first ? v.pan.remaining_yaw / (target.fresh_size - 1)
                                                 : prev.remaining_yaw - v.pan.remaining_yaw;
                            v.pan.step_y = first ? v.pan.remaining_pitch / (target.fresh_size - 1)
                                                 : prev.remaining_pitch - v.pan.remaining_pitch;
                        } else if (target.fresh_place == 0 && target.fresh_size >= 2) {
                            v.pan.step_x = v.pan.remaining_yaw / (target.fresh_size - 1);
                            v.pan.step_y = v.pan.remaining_pitch / (target.fresh_size - 1);
                        }
                        reconcile_marker_bias(v.pan, prev, cont, first, target.fresh.x, target.fresh.y,
                                              target.fresh.group_yaw, target.fresh.group_pitch,
                                              target.fresh.has_group_delta, c.yaw_per_count, c.pitch_per_count,
                                              target.fresh_size);
                        double mx = double(x), my = double(y);
                        bool covered = false;
                        if (v.pan.aim_time < now) {
                            if (!camera::mouse_at_f(v.pan.aim_time, mx, my, &covered) || !covered) {
                                mx = double(x);
                                my = double(y);
                                if(diag)diag->aimSource="fallback";
                            } else if(diag)diag->aimSource="history";
                        }
                        float ay = yaw, ap = pitch;
                        if (fresh_rotation_f(target.fresh, now, qpc_freq(), mx, my,
                                             c.yaw_per_count, c.pitch_per_count, ay, ap)) {
                            v.pan.raw_x = ay;
                            v.pan.raw_y = ap;
                            yaw = ay + v.pan.bias_x;
                            pitch = ap + v.pan.bias_y;
                        } else {
                            if(diag)diag->aimSource="rotation_rejected";
                            v.pan.clock_valid = false;
                        }
                    }
                }
                // Replace the predicted turn, preserving the existing translation and orbit.
                if (target.rotation_only) {
                    for (float& axis : v.eye) axis = 0.f;
                } else {
                    add_orbit(c, v.yaw, v.pitch, yaw, pitch, v.eye);
                }
                v.yaw = yaw;
                v.pitch = pitch;
                v.sampled = false;
                v.fresh = true;
                g_turn_source.store(3, std::memory_order_relaxed);
            }
        }""")

warp("        return limit_game_view(c, lead ? v : limit_frame_turn(c, v, target.reach), fg, phase);",
     """        if (v.fresh) {
            if (!std::isfinite(v.yaw) || !std::isfinite(v.pitch) || !finite_matrix(v.eye)) return {};
            if (c.missing_subject_depth || phase <= 0) return View{0, 0, {}, v.valid, v.sampled};
            const float tan_y = std::tan(c.vfov * 0.5f), tan_x = tan_y * c.aspect;
            const float budget = (target.rotation_only && g_settings.edge_blur > 0.01f) ? 0.045f : 0.025f;
            const auto edge_lim = [&](float tangent) {
                const float edge = budget * 2.0f * tangent / (1.0f + tangent * tangent);
                return std::min(c.max_angle, edge) * phase;
            };
            const float yaw_lim = edge_lim(tan_x), pitch_lim = edge_lim(tan_y);
            if (!(yaw_lim > 0 && pitch_lim > 0)) return {};
            if (!target.rotation_only) add_orbit(c, v.yaw, v.pitch, 0, 0, v.eye);
            soft_limit_2d(v.yaw, v.pitch, yaw_lim, pitch_lim, 0.80f);
            if (!target.rotation_only) {
                const float dist = std::max(c.orbit, 10.0f * c.near_o);
                const float max_shift = 0.03f * dist * std::min(tan_x, tan_y) * phase;
                const float len = std::sqrt(v.eye[0] * v.eye[0] + v.eye[1] * v.eye[1] + v.eye[2] * v.eye[2]);
                if (len > max_shift && len > 0.f) {
                    const float s = max_shift / len;
                    for (float& d : v.eye) d *= s;
                }
                add_orbit(c, 0, 0, v.yaw, v.pitch, v.eye);
            }
            return v;
        }
        return limit_game_view(c, lead ? v : limit_frame_turn(c, v, target.reach), fg, phase);""")

warp("""        int64_t x, y;
        g_input.read(x, y);
        submitted = observe && bench.mode>=6 ? View{0,0,{},true,true} : game_view(qpc_now(), cam, target, x, y);""",
     """        static thread_local BurstPacer burst_pacer;
        static thread_local WakeMargin wake_margin;
        if (g_fg.on && g_fg.by_index && g_settings.fg_burst_pace && !observe && timed && g_fg.cadence.size >= 2) {
            const int64_t pace_period = target.interval > 0 ? target.interval :
                (g_fg.current_ok && g_fg.prev_ok && g_fg.current.base.t > g_fg.prev.base.t
                    ? (g_fg.current.base.t - g_fg.prev.base.t) / g_fg.cadence.size : 0);
            const int64_t deadline = burst_pace_deadline(burst_pacer, p.present_index,
                g_fg.cadence.place, g_fg.cadence.size, qpc_now(), pace_period, qpc_freq());
            if (deadline > 0) {
                if(trace){trace->paceStart=qpc_now();trace->deadline=deadline;}
                const int64_t hz = qpc_freq();
                static thread_local HANDLE pace_timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
                const int64_t spin_margin = wake_margin.ticks(hz);
                for (int64_t rem = deadline - qpc_now(); rem > spin_margin; rem = deadline - qpc_now()) {
                    const int64_t sleep_100ns = int64_t(double(rem - spin_margin) * 10000000.0 / double(hz));
                    if (pace_timer && sleep_100ns > 1000) {
                        LARGE_INTEGER due;
                        due.QuadPart = -sleep_100ns;
                        if (SetWaitableTimer(pace_timer, &due, 0, nullptr, nullptr, FALSE)) {
                            const DWORD result = WaitForSingleObject(pace_timer, 20);
                            if (result != WAIT_OBJECT_0) break;
                            wake_margin.observe(qpc_now() - (deadline - spin_margin), hz);
                            continue;
                        }
                    }
                    break;
                }
                while (qpc_now() < deadline) _mm_pause();
            }
        } else {
            burst_pacer.active = false;
        }
    }
    // Keep pacing and the single ReShade flush ahead of the final packet.
    // The slot matrix remains writable until our list is submitted below.
    if(trace)trace->flushStart=qpc_now();
    queue->flush_immediate_command_list();
    if(trace)trace->flushEnd=qpc_now();
    if (warped && !clean) {
        int64_t x, y;
        const int64_t packet_qpc = g_input.read(x, y);
        const int64_t submit_now = qpc_now();
        camera::record_mouse(submit_now, x, y);
        camera::record_mouse_event(packet_qpc, x, y);
        submitted = observe && bench.mode>=6 ? View{0,0,{},true,true} : game_view(submit_now, cam, target, x, y, 1.f, trace);
        if(trace)trace->packet=packet_qpc;""")

warp("s.active = warped && !clean && !(observe && bench.mode>=6);",
     "s.active = warped && !clean && !submitted.fresh && !(observe && bench.mode>=6);")
warp("        s.active = warped && !clean && !submitted.fresh && !(observe && bench.mode>=6);\n    }",
     """        s.active = warped && !clean && !submitted.fresh && !(observe && bench.mode>=6);
    }
    if (s.active.load(std::memory_order_relaxed)) wake_latch();""")
warp("    st.warping = warped;\n    st.hud_source", """    st.fresh_mouse_used = warped && submitted.fresh;
    // Publish once, only after submission. Route trials must not advance history.
    last_fresh = st.fresh_mouse_used && target.aim_clock
        ? FreshHistory{frame, submitted.pan.time ? submitted.pan.time : qpc_now(),
                       target.fresh_size, submitted.yaw, submitted.pitch, cam.vfov, submitted.pan}
        : FreshHistory{};
    st.warping = warped;
    st.hud_source""")

# HUD-compatible anti-ringed 5-tap Catmull-Rom FGSubpixel & trace strip recording.
warp("    // The warped picture into the back buffer.", """    // Only the in-game blit has the original picture in this table.
    const bool filter_candidate = warped && target.rotation_only;
    write_srv(p.base+kBlitSrv+4,filter_candidate?in.hudless:nullptr,filter_candidate?typed_format(in.hudless->GetDesc().Format):typed_format(f.format));
    // The warped picture into the back buffer.""")
warp("        set_blit_params(L, view, 0, w, h, s.matrix.Get(), gpu_at(p.base + kBlitSrv));", """        if (filter_candidate) barrier(L,in.hudless,kNpsr,kAllSrv);
        set_blit_params(L, view, filter_candidate?3u:0u, w, h, s.matrix.Get(), gpu_at(p.base + kBlitSrv));""")
warp("""        L->DrawInstanced(3, 1, 0, 0);
        barrier(L, f.out.Get(),""", """        L->DrawInstanced(3, 1, 0, 0);
        if (filter_candidate) barrier(L,in.hudless,kAllSrv,kNpsr);
        barrier(L, f.out.Get(),""")
warp("    if (g_fg.on && !composed) p.hud_used = false;", """    if(gpuTrace)L->EndQuery(s.traceGpu.heap.Get(),D3D12_QUERY_TYPE_TIMESTAMP,2);
    if (g_fg.on && !composed) p.hud_used = false;""")
warp("    if(observe) {\n        bench_copy(bench,L,bb,true);", """    const bool captured=trace && present_trace.visual && trace_record_strip(s,L,f.bb_copy.Get(),bb);
    if(gpuTrace) {
        L->EndQuery(s.traceGpu.heap.Get(),D3D12_QUERY_TYPE_TIMESTAMP,3);
        L->ResolveQueryData(s.traceGpu.heap.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0,4,s.traceGpu.times.Get(),0);
    }
    if(observe) {
        bench_copy(bench,L,bb,true);""")
warp("""        write_matrix_view(s.matrix_ptr, cam, submitted);
    }
    queue->flush_immediate_command_list();""", """        write_matrix_view(s.matrix_ptr, cam, submitted);
    }
    // Slot owns a 256 byte upload buffer. The first 128 bytes are NGX
    // matrices. Only this blit reads the extra flag after the final sample.
    const float travel=std::hypot(submitted.eye[0],submitted.eye[1],submitted.eye[2]);
    const bool filtered=filter_candidate && submitted.fresh && submitted.valid &&
        travel*focal_pixels(cam,h) <= .15f*std::max(cam.near_o,g_settings.near_exclude);
    if (filter_candidate) {
        s.matrix_ptr[32]=filtered?1.f:0.f;
        _mm_sfence();
    }""")
warp("    if (warped) g_lw.routes.submitted(in.route, frame, qpc_now());", """    if (trace) {
        trace->submit=qpc_now();
        if(gpuTrace) {
            s.traceGpu.start=present_trace.start;
            s.traceGpu.id=present_trace.n;
        }
        trace->hudSerial=p.hudSerial;
        trace->hudPrevious=f.hudHistory.serial;
        trace->hudReady=f.hudHistory.ready;
        trace->hudEpoch=p.hudEpoch;
        trace->hudMisses=f.hudHistory.misses;
        trace->held=p.holdHud;
        trace->exact=p.hudExact;
        trace->composed=composed;
        trace->hudFallback=hudFallback;
        trace->markerList=p.hasMarkerList;
        trace->retainedBoxes=f.markerValid?f.markerBoxCount:0;
        trace->wmToken=f.markerToken;
        trace->colorToken=f.color_index;
        trace->maskToken=f.mask_index;
        trace->subpixel=filtered;
        trace->translation=travel;
        trace->orbit=cam.orbit;
        if (captured) {
            s.strip_id=present_trace.n;
            s.strip_start=present_trace.start;
        }
        trace->route=int(in.route);trace->warped=warped;
        trace->fresh=warped && submitted.fresh;
        trace->hud=p.hud_used;
        trace->wmActive=cp_engine::markers_active();
        trace->wmStage=p.markerStage;
        trace->wmFlags=p.markerFlags;
        trace->wmSource=p.markerSource;
        trace->wmRegions=p.markerCandidates;
        trace->wmBoxes=p.markerBoxes;
        trace->wmAvailable=p.markerAvailable;
        trace->cp_warp_scale=cp_engine::warp_scale();
        trace->cp_hud_suppressed=f.nativeHudSuppressed?1:0;
        trace->cp_hud_only=hudOnly?1:0;
        trace->yaw=submitted.yaw;trace->pitch=submitted.pitch;
        trace->late=warped && !clean && !submitted.fresh && !(observe && bench.mode>=6);
        if (submitted.fresh) {
            const auto& a=submitted.pan;
            trace->sample=a.time;trace->x=a.x;trace->y=a.y;trace->marker=a.marker;
            trace->step_x=a.step_x;trace->step_y=a.step_y;
            trace->left_x=a.remaining_yaw;trace->left_y=a.remaining_pitch;
            trace->raw_x=a.raw_x;trace->raw_y=a.raw_y;
            trace->adjust_x=a.bias_x;trace->adjust_y=a.bias_y;
            trace->aim_time=a.aim_time;
        }
    }
    if (warped) g_lw.routes.submitted(in.route, frame, qpc_now());""")

# Shader update for HUD-compatible anti-ringed 5-tap Catmull-Rom FGSubpixel.
edit("shaders.h",
     '#define RS "RootConstants(num32BitConstants=8, b0), CBV(b1, flags = DATA_VOLATILE), DescriptorTable(SRV(t0, numDescriptors=5), visibility=SHADER_VISIBILITY_PIXEL)"',
     '#define RS "RootConstants(num32BitConstants=8, b0), CBV(b1, flags = DATA_VOLATILE), DescriptorTable(SRV(t0, numDescriptors=5), visibility=SHADER_VISIBILITY_PIXEL), StaticSampler(s0, filter = FILTER_MIN_MAG_MIP_LINEAR, addressU = TEXTURE_ADDRESS_CLAMP, addressV = TEXTURE_ADDRESS_CLAMP, addressW = TEXTURE_ADDRESS_CLAMP, visibility = SHADER_VISIBILITY_PIXEL)"')
edit("shaders.h", "Texture2D<float> previous_mask : register(t4);", "Texture2D<float4> prior_or_scene : register(t4);\nSamplerState linear_clamp : register(s0);")
edit("shaders.h", "a = previous_mask.Load(p);", "a = prior_or_scene.Load(p).r;")
edit("shaders.h", "row_major float4x4 from_drawn; };", "row_major float4x4 from_drawn; float filter_rotation; };")
edit("shaders.h", "    c.rgb = edge_smear(p.xy, c.rgb);", """    c.rgb = edge_smear(p.xy, c.rgb);
    // Reuse the exact submitted target-to-rendered matrix. Filter from
    // the source once with anti-ringed 5-tap Catmull-Rom, preserving separated HUD.
    [branch] if (convert == 3 && filter_rotation > 0.5)
    {
        float4 hud = ui.Load(p);
        [branch] if (hud.a >= 0.999)
        {
            c.rgb = hud.rgb;
        }
        else
        {
            float2 clip_xy = i.pos.xy / size * float2(2,-2) + float2(-1,1);
            float4 src = mul(float4(clip_xy,0.99999,1),to_drawn);
            float2 xy = (src.xy / max(src.w,1e-6) * float2(0.5,-0.5) + 0.5) * size - 0.5;
            [branch] if (src.w>1e-6 && all(xy>=0) && all(xy<size-1) && mask.Load(p)<0.001)
            {
                int3 a0=int3(floor(xy),0), a1=a0+int3(1,0,0);
                int3 b0=a0+int3(0,1,0), b1=b0+int3(1,0,0);
                float protected_area=max(max(mask.Load(a0),mask.Load(a1)),max(mask.Load(b0),mask.Load(b1)));
                [branch] if (protected_area<0.001)
                {
                    float2 f=frac(xy);
                    float3 c00=prior_or_scene.Load(a0).rgb;
                    float3 c10=prior_or_scene.Load(a1).rgb;
                    float3 c01=prior_or_scene.Load(b0).rgb;
                    float3 c11=prior_or_scene.Load(b1).rgb;
                    bool use_cr = all(xy>=1.0) && all(xy<size-2.0);
                    if (use_cr)
                    {
                        float outer = max(
                            max(max(mask.Load(a0+int3(-1,0,0)),mask.Load(a0+int3(2,0,0))),
                                max(mask.Load(a0+int3(-1,1,0)),mask.Load(a0+int3(2,1,0)))),
                            max(max(mask.Load(a0+int3(0,-1,0)),mask.Load(a0+int3(1,-1,0))),
                                max(mask.Load(a0+int3(0,2,0)),mask.Load(a0+int3(1,2,0)))));
                        use_cr = outer < 0.001;
                    }
                    float3 sampled;
                    [branch] if (use_cr)
                    {
                        float2 f2=f*f;
                        float2 w0=f*(-0.5+f*(1.0-0.5*f));
                        float2 w1=1.0+f2*(-2.5+1.5*f);
                        float2 w2=f*(0.5+f*(2.0-1.5*f));
                        float2 w3=f2*(-0.5+0.5*f);
                        float2 w12=w1+w2;
                        float2 inv_size=1.0/size;
                        float2 base_pos=floor(xy)+0.5;
                        float2 tc0=(base_pos-1.0)*inv_size;
                        float2 tc3=(base_pos+2.0)*inv_size;
                        float2 tc12=(base_pos+w2/w12)*inv_size;
                        float wt=w12.x*w0.y, wl=w0.x*w12.y, wc=w12.x*w12.y, wr=w3.x*w12.y, wb=w12.x*w3.y;
                        float3 sum=
                            prior_or_scene.SampleLevel(linear_clamp,float2(tc12.x,tc0.y),0).rgb*wt +
                            prior_or_scene.SampleLevel(linear_clamp,float2(tc0.x,tc12.y),0).rgb*wl +
                            prior_or_scene.SampleLevel(linear_clamp,tc12,0).rgb*wc +
                            prior_or_scene.SampleLevel(linear_clamp,float2(tc3.x,tc12.y),0).rgb*wr +
                            prior_or_scene.SampleLevel(linear_clamp,float2(tc12.x,tc3.y),0).rgb*wb;
                        sampled = sum / (wt+wl+wc+wr+wb);
                        float3 lo_b=min(min(c00,c10),min(c01,c11));
                        float3 hi_b=max(max(c00,c10),max(c01,c11));
                        sampled = clamp(sampled,lo_b,hi_b);
                    }
                    else
                    {
                        sampled = lerp(lerp(c00,c10,f.x),lerp(c01,c11,f.x),f.y);
                    }
                    c.rgb = hud.rgb + sampled * (1.0 - hud.a);
                }
            }
        }
    }""")

# In-process foreground 1000+ Hz mouse capture via Windows GameInput v0 (no helper exe needed).
Path("src/gameinput_v0.h").write_text(insert("gameinput_v0.h"), encoding="utf-8")
Path("src/input_fusion.h").write_text(insert("input_fusion.h"), encoding="utf-8")

Path("src/input_client.h").write_text(r'''#pragma once
// In-process foreground mouse input via Windows GameInput (native 1000+ Hz, bypasses
// Windows 11 125 Hz background RIDEV_INPUTSINK throttling with no external helper exe).
#include "common.h"
#include "gameinput_v0.h"
#include "input_fusion.h"
#include <atomic>

namespace r2w {

// Shared with the warp camera and the upstream composite tests.
inline std::atomic<int64_t> g_mouse_moved{0};

class InputClient {
public:
    InputClient();
    bool start();
    void stop();
    bool alive() const { return gi_active_.load(std::memory_order_acquire); }
    // Returns the packet timestamp for these exact cumulative X/Y counts.
    int64_t read(int64_t& x, int64_t& y) const { return snapshot_.read(x, y); }
    int64_t events() const { return snapshot_.events(); }
    void enable_history(bool enabled);
    int64_t last_event_qpc() const { return snapshot_.last_event_qpc(); }
    const char* status() const;
    double measured_hz() const;

private:
    bool start_gameinput();
    void publish_locked() const;
    void on_gi_reading(gi_v0::IReading* reading);
    static void CALLBACK gi_callback_thunk(uint64_t token, void* context, gi_v0::IReading* reading, bool has_overrun);

    bool started_ = false;
    HMODULE gi_mod_ = nullptr;
    gi_v0::IGameInput* gi_ = nullptr;
    uint64_t gi_token_ = 0;
    std::atomic<bool> gi_active_{false};
    std::atomic<bool> gi_stopping_{false};

    mutable SRWLOCK lock_ = SRWLOCK_INIT;
    MouseDeviceTracker devices_{};
    MouseRateTracker rate_{};
    std::atomic<bool> history_{true};
    int64_t anchor_x_ = 0, anchor_y_ = 0;
    int64_t acc_x_ = 0;
    int64_t acc_y_ = 0;
    int64_t last_qpc_ = 0;
    int64_t events_ = 0;

    mutable MouseSnapshot snapshot_;

    char err_buf_[128]{};
};

extern InputClient g_input;

}  // namespace r2w
''', encoding="utf-8")

Path("src/input_client.cpp").write_text(r'''#include "input_client.h"
#include "camera.h"
#include <cstdlib>
#include <cstdio>

namespace r2w {

InputClient g_input;

InputClient::InputClient() {
    std::snprintf(err_buf_, sizeof(err_buf_), "%s", "not started");
}

void InputClient::enable_history(bool enabled) {
    if (history_.load(std::memory_order_relaxed) == enabled) return;
    if (enabled) camera::reset_mouse_history();
    history_.store(enabled, std::memory_order_release);
}

void InputClient::publish_locked() const {
    snapshot_.publish(acc_x_, acc_y_, last_qpc_, events_);
}

void CALLBACK InputClient::gi_callback_thunk(uint64_t, void* context, gi_v0::IReading* reading, bool) {
    if (auto* self = static_cast<InputClient*>(context)) self->on_gi_reading(reading);
}

void InputClient::on_gi_reading(gi_v0::IReading* reading) {
    if (!reading || gi_stopping_.load(std::memory_order_acquire)) return;
    gi_v0::MouseState ms{};
    if (!reading->GetMouseState(&ms)) return;

    IUnknown* dev = nullptr;
    reading->GetDevice(&dev);
    const uint64_t dev_key = reinterpret_cast<uintptr_t>(dev);
    if (dev) dev->Release();

    const int64_t now_qpc = qpc_now();
    const int64_t freq = qpc_freq();
    const uint64_t gi_now = gi_ ? gi_->GetCurrentTimestamp() : 0;
    const uint64_t gi_ts = reading->GetTimestamp();

    int64_t out_x = 0, out_y = 0, out_qpc = 0;
    bool moved = false;
    AcquireSRWLockExclusive(&lock_);
    int64_t dx = 0, dy = 0;
    if (devices_.update(dev_key, ms.positionX, ms.positionY, dx, dy)) {
        const int64_t pkt_qpc = map_gameinput_timestamp_to_qpc(now_qpc, freq, gi_now, gi_ts, last_qpc_);
        acc_x_ += dx;
        acc_y_ += dy;
        last_qpc_ = pkt_qpc;
        // Preserve the three-count noise threshold under the existing writer lock.
        if (std::abs(acc_x_ - anchor_x_) + std::abs(acc_y_ - anchor_y_) >= 3) {
            anchor_x_ = acc_x_;
            anchor_y_ = acc_y_;
            g_mouse_moved.store(pkt_qpc, std::memory_order_relaxed);
        }
        ++events_;
        rate_.record(pkt_qpc, freq);
        out_x = acc_x_;
        out_y = acc_y_;
        out_qpc = last_qpc_;
        publish_locked();
        moved = true;
    }
    ReleaseSRWLockExclusive(&lock_);

    if (moved && history_.load(std::memory_order_relaxed) && !gi_stopping_.load(std::memory_order_acquire)) {
        camera::record_mouse(out_qpc, out_x, out_y);
        camera::record_mouse_event(out_qpc, out_x, out_y);
    }
}

bool InputClient::start_gameinput() {
    struct Candidate { const wchar_t* wide; const char* ascii; };
    const Candidate dlls[] = {
        {L"GameInput.dll", "GameInput.dll"},
        {L"GameInputRedist.dll", "GameInputRedist.dll"},
    };
    HRESULT last_hr = HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND);
    for (const Candidate& dll : dlls) {
        HMODULE mod = LoadLibraryW(dll.wide);
        if (!mod) continue;
        gi_v0::IGameInput* gi = nullptr;
        HRESULT hr = E_FAIL;
        if (auto init_fn = reinterpret_cast<gi_v0::InitializeFn>(GetProcAddress(mod, "GameInputInitialize"))) {
            hr = init_fn(gi_v0::kIID_IGameInput, reinterpret_cast<void**>(&gi));
        }
        if (FAILED(hr) || !gi) {
            if (auto create_fn = reinterpret_cast<gi_v0::CreateFn>(GetProcAddress(mod, "GameInputCreate"))) {
                hr = create_fn(&gi);
            }
        }
        if (FAILED(hr) || !gi) {
            last_hr = hr;
            continue;
        }

        // Seed existing mouse cumulative baseline before registering the callback.
        gi_v0::IReading* seed = nullptr;
        if (SUCCEEDED(gi->GetCurrentReading(gi_v0::kKindMouse, nullptr, &seed)) && seed) {
            gi_v0::MouseState ms{};
            if (seed->GetMouseState(&ms)) {
                IUnknown* dev = nullptr;
                seed->GetDevice(&dev);
                const uint64_t dev_key = reinterpret_cast<uintptr_t>(dev);
                if (dev) dev->Release();
                int64_t dx = 0, dy = 0;
                AcquireSRWLockExclusive(&lock_);
                devices_.update(dev_key, ms.positionX, ms.positionY, dx, dy, true);
                ReleaseSRWLockExclusive(&lock_);
            }
            seed->Release();
        }

        uint64_t token = 0;
        hr = gi->RegisterReadingCallback(
            nullptr, gi_v0::kKindMouse, 0.0f, this, &InputClient::gi_callback_thunk, &token);
        if (SUCCEEDED(hr) && token != 0) {
            gi_mod_ = mod;
            gi_ = gi;
            gi_token_ = token;
            gi_active_.store(true, std::memory_order_release);
            logf(Log::info, "mouse input: in-process foreground GameInput active (%s)", dll.ascii);
            return true;
        }
        last_hr = hr;
        gi->Release();
        logf(Log::warning, "mouse input: GameInput RegisterReadingCallback failed (0x%08lx)",
             static_cast<unsigned long>(hr));
    }
    AcquireSRWLockExclusive(&lock_);
    std::snprintf(err_buf_, sizeof(err_buf_), "GameInput unavailable (0x%08lx)", static_cast<unsigned long>(last_hr));
    ReleaseSRWLockExclusive(&lock_);
    logf(Log::error, "mouse input: %s", err_buf_);
    return false;
}

bool InputClient::start() {
    if (started_) return alive();
    started_ = true;
    gi_stopping_.store(false, std::memory_order_release);

    AcquireSRWLockExclusive(&lock_);
    devices_.reset();
    rate_.reset();
    anchor_x_ = anchor_y_ = 0;
    g_mouse_moved.store(0, std::memory_order_relaxed);
    acc_x_ = acc_y_ = last_qpc_ = events_ = 0;
    publish_locked();
    ReleaseSRWLockExclusive(&lock_);

    return start_gameinput();
}

void InputClient::stop() {
    gi_active_.store(false, std::memory_order_release);
    gi_stopping_.store(true, std::memory_order_release);
    if (gi_ && gi_token_) {
        gi_->StopCallback(gi_token_);
        gi_->UnregisterCallback(gi_token_, 100000);
        gi_token_ = 0;
    }
    if (gi_) {
        gi_->Release();
        gi_ = nullptr;
    }
    // Intentionally leave gi_mod_ loaded since stop() can run under DllMain(DLL_PROCESS_DETACH).
    gi_mod_ = nullptr;
    started_ = false;
    AcquireSRWLockExclusive(&lock_);
    std::snprintf(err_buf_, sizeof(err_buf_), "%s", "stopped");
    ReleaseSRWLockExclusive(&lock_);
}

double InputClient::measured_hz() const {
    AcquireSRWLockShared(&lock_);
    const double hz = rate_.hz(qpc_freq());
    ReleaseSRWLockShared(&lock_);
    return hz;
}

const char* InputClient::status() const {
    thread_local char buf[128];
    if (alive()) {
        const double hz = measured_hz();
        if (hz >= 10.0)
            std::snprintf(buf, sizeof(buf), "GameInput foreground (~%.0f Hz)", hz);
        else
            std::snprintf(buf, sizeof(buf), "GameInput foreground (active)");
    } else {
        AcquireSRWLockShared(&lock_);
        std::snprintf(buf, sizeof(buf), "%s", err_buf_);
        ReleaseSRWLockShared(&lock_);
    }
    return buf;
}

}  // namespace r2w
''', encoding="utf-8")

edit("main.cpp",
     '    if (!g_input.start()) logf(Log::warning, "mouse helper: %s", g_input.status());',
     '    if (!g_input.start()) logf(Log::warning, "mouse input: %s", g_input.status());')
edit("main.cpp",
     '        yes_no("Mouse helper:", g_input.alive(), g_input.status(), g_input.status());',
     '        const bool input_ok = g_input.alive();\n        yes_no("Mouse input:", input_ok, g_input.status(), g_input.status());')
warp('if (!testing && !g_input.alive()) return "paused: mouse helper (reflex2warp_input.exe) is not running";',
     'if (!testing && !g_input.alive()) return "paused: foreground mouse input (GameInput) is not active";')

# Stop building reflex2warp_input.exe: mouse input is now captured purely in-process via GameInput.
cmake = Path("CMakeLists.txt")
cmake_text = cmake.read_text(encoding="utf-8")
helper_block = """add_executable(reflex2warp_input WIN32 input_helper/main.cpp)
target_compile_definitions(reflex2warp_input PRIVATE UNICODE _UNICODE)
target_compile_options(reflex2warp_input PRIVATE /W3 /permissive- /utf-8)
"""
assert cmake_text.count(helper_block) == 1
cmake.write_text(cmake_text.replace(helper_block, ""), encoding="utf-8")

bat = Path("build.bat")
bat_text = bat.read_text(encoding="utf-8")
assert "and %OUT%\\reflex2warp_input.exe" in bat_text
bat.write_text(bat_text.replace(" and %OUT%\\reflex2warp_input.exe", ""), encoding="utf-8")



exec(compile(insert("cyberpunk.py"), "cyberpunk.py", "exec"))
exec(compile(insert("side_bars.py"), "side_bars.py", "exec"))
exec(compile(insert("cp_engine.py"), "cp_engine.py", "exec"))

# Install only the production reticle path.
cp_after("main.cpp", "#include <cstdio>", '#include "cp_holo.inc"')
cp_after("main.cpp", "            hud::register_events();", "            cp_sight::events(true);")
cp_after("main.cpp", "            hud::unregister_events();", "            cp_sight::events(false);")
cp_after("main.cpp", "    hud::on_present(g_warp.present_count());", "    cp_sight::tick();")
cp_after("main.cpp", "            if (cs.is_cyberpunk) {", """
                const bool hudChanged=ImGui::Checkbox("HUD fix", &s.cp_hud_fix);
                if(hudChanged && s.cp_hud_fix) cp_engine::request_marker_reset();
                changed(hudChanged);
                if(ImGui::IsItemHovered()) ImGui::SetTooltip("%s","Separates Cyberpunk's native RGBA8 HUD before DLSS Frame Generation so DLSS-G runs on a 100%% HUD-free scene, then composites static HUD and 6-DoF world markers cleanly after Frame Warp.");
                if(s.cp_hud_fix){
                    changed(ImGui::SliderInt("HUD brightness", &s.cp_hud_nits, 80, 600, "%d nits", ImGuiSliderFlags_AlwaysClamp));
                    if(ImGui::IsItemHovered()) ImGui::SetTooltip("HDR10 UI brightness (Paper White) for the separated native HUD.");
                }
                changed(ImGui::Checkbox("Reticle fix", &s.cp_reticle));
                if(ImGui::IsItemHovered()) ImGui::SetTooltip("Stabilizes supported reticles and glass and protects full-screen scopes at high zoom. Shared scenery may also be affected.");
                if(s.cp_reticle){
                    changed(ImGui::SliderInt("Reticle brightness", &s.cp_reticle_nits, 0, 2000, "%d nits", ImGuiSliderFlags_AlwaysClamp));
                    if(ImGui::IsItemHovered()) ImGui::SetTooltip("Adjusts reticle and sight-glass brightness while preserving original opacity.");
                }
                if(s.cp_reticle && !cp_sight::installed)
                    ImGui::TextWrapped("Restart the game to enable Reticle fix.");
                if(!s.cp_reticle && cp_sight::installed)
                    ImGui::TextWrapped("Reticle fix is off. Restart to unload its draw callbacks.");""")
cp_after("settings.h","void load_settings();","bool reticle_at_startup();")
edit("settings.cpp","static void read_settings_file() {", """bool reticle_at_startup() {
    // Read just the saved switch before ReShade starts dispatching events.
    std::wstring path=ini_path();
    if(!exists(path)){
        const auto listed=listed_module_folder(self_module());
        if(!listed.empty())path=listed+L"Reflex2Warp.ini";
    }
    return GetPrivateProfileIntW(L"Reflex2Warp",L"CyberpunkReticleFix",1,path.c_str())!=0;
}

static void read_settings_file() {""")
exec(compile(insert("cp_holo.py"), "cp_holo.py", "exec"))

# Fixed F8 toggle. Ignore legacy key bindings, including custom INI values.
def remove_section(file,begin,end):
    code=Path("src",file).read_text(encoding="utf-8")
    start=code.index(begin)
    edit(file,code[start:code.index(end,start)],"")
edit("warp.h","    int capture_state() const;","    int capture_state() const;\n    void request_capture(int mode);\n    void stop_capture();")
remove_section("warp.cpp","bool key_pressed(","// The mouse moves but")
warp("off (press the toggle key, F8 by default)","off")
remove_section("main.cpp","    static bool trace_down", "    hud::on_present(")
remove_section("main.cpp","const char* key_name(", "void yes_no(")
for name in ("toggle","calibrate","trace"):
    edit("settings.cpp",f'    f("{name.capitalize()}Key", s.{name}_key);\n',"")
    line=next(l for l in Path("src/settings.h").read_text().splitlines() if f"int {name}_key " in l)
    edit("settings.h",line+"\n","")
    code=Path("src/main.cpp").read_text().splitlines()
    pos=next(i for i,l in enumerate(code) if f"key_name(s.{name}_key)" in l)
    assert code[pos-1].strip()==("else" if name=="trace" else "ImGui::SameLine();")
    hint='    ImGui::SameLine();\n    ImGui::TextDisabled("(F8 toggles)");\n' if name=="toggle" else ""
    edit("main.cpp","\n".join(code[pos-1:pos+1])+"\n",hint)
for file in ("main.cpp","warp.cpp","present_trace.inc"):
    path=Path("src",file)
    if path.exists():assert "GetAsyncKeyState" not in path.read_text(encoding="utf-8")
# Poll once before the reticle and warp paths observe the enabled state.
edit("main.cpp","    hud::on_present(g_warp.present_count());", """    static bool f8_down = false;
    const bool down = (GetAsyncKeyState(VK_F8) & 0x8000) != 0;
    if (down && !f8_down && game_in_foreground()) {
        g_settings.enabled = !g_settings.enabled;
        save_settings();
        logf(Log::info, "Frame Warp %s", g_settings.enabled ? "on" : "off");
    }
    f8_down = down;
    hud::on_present(g_warp.present_count());""")
warp("turn exactly 360 degrees in the game, then press the key again",
     "Turn exactly 360 degrees in the game, then click Finish calibration in the overlay.")
edit("warp.h","// F9 calibration:", "// Overlay calibration:")

exec(compile(insert("cp_marker.py"), "cp_marker.py", "exec"))

exec(compile(insert("stream_tags.py"), "stream_tags.py", "exec"))

# Standalone source pacing is independent of the FrameWarp enabled state.
Path("src/source_pacing.h").write_text(insert("source_pacing.h"),encoding="utf-8")
for unit in ("main.cpp","warp.cpp","hooks.cpp"):
    cp_after(unit,'#include "warp.h"','#include "source_pacing.h"\n#include <cwchar>')
cp_after("settings.h","    bool enabled = true;","    bool s2_limit = false;\n    int s2_rate = 60;")
cp_after("settings.cpp",'    f("Enabled", s.enabled);','''    f("Stalker2SourceLimit", s.s2_limit);
    f("Stalker2SourceFPS", s.s2_rate);
    if (s.s2_rate<30 || s.s2_rate>120) s.s2_rate=60;''')
cp_after("main.cpp","    f8_down = down;","""    if (sourcepace::detected()) {
        const int rate=g_settings.s2_limit && game_in_foreground() ? g_settings.s2_rate : 0;
        if (sourcepace::target.load(std::memory_order_relaxed)!=rate) {
            sourcepace::path.store(0);
            sourcepace::target.store(rate);
        }
    }""")
cp_after("main.cpp",'    changed(ImGui::Checkbox("Frame Warp on", &s.enabled));',r'''    if (sourcepace::detected()) {
        ImGui::SeparatorText("STALKER 2 - MFG pacing");
        if (ImGui::Checkbox("Source FPS limit",&s.s2_limit)) {
            save_settings(); g_settings_dirty=false;
        }
        ImGui::SetItemTooltip("Limits real frames on the Reflex path. Independent of Frame Warp. Disable the output cap for comparison.");
        if (s.s2_limit) {
            if (ImGui::SliderInt("Source FPS",&s.s2_rate,30,120,"%d",ImGuiSliderFlags_AlwaysClamp))
                changed(true);
            if (ImGui::IsItemDeactivatedAfterEdit()) { save_settings(); g_settings_dirty=false; }
            ImGui::Text("4x target %d FPS | %.3f ms per source frame",s.s2_rate*4,1000./s.s2_rate);
            const int path=sourcepace::path.load();
            if (path && ms_since(sourcepace::last_tick.load())<500.)
                ImGui::Text("%s | last interval %.2f ms | added wait %.2f ms",
                    path==1?"Reflex sleep":"Simulation marker",sourcepace::period_us.load()*.001,
                    sourcepace::wait_us.load()*.001);
            else ImGui::TextDisabled("Waiting for foreground Reflex frames");
        }
        const int state=sourcepace::state.load();
        if (state>=1 && state<=3)
            ImGui::TextDisabled("%s",state==3?"Recording MFG pacing...":"Close the overlay. Capture starts in 4 seconds.");
        else {
            if (ImGui::Button("Record 20s MFG pacing in 4s")) sourcepace::state.store(1);
            if (state==4) ImGui::TextDisabled("Saved MFG-Pacing CSV beside the addon.");
            if (state==5) ImGui::TextDisabled("Could not save MFG-Pacing CSV. Check the ReShade log.");
        }
        ImGui::Separator();
    }''')
edit("hooks.cpp","    ++g_info.marker_calls;",'''    if (type==kSimulationStart) sourcepace::source(uint32_t(frame),false);
    if (sourcepace::recording.load(std::memory_order_relaxed) &&
        (type==kSimulationStart || type==kInputSample || type==kPresentStart))
        sourcepace::event(type==kSimulationStart?"simulation":type==kInputSample?"input":"present_start",
                          uint32_t(frame),qpc_now());
    ++g_info.marker_calls;''')
anchor="    camera::on_constants(c);\n\n    static std::atomic<int> logged{0};"
edit("hooks.cpp",anchor,'''    if (sourcepace::recording.load(std::memory_order_relaxed) && c.has_index && c.orientation_ok)
        sourcepace::event("camera",c.index,c.qpc,0,c.fwd);
'''+anchor)
anchor="uint64_t Warp::present_count() const { return g_presents.load(std::memory_order_relaxed); }"
warp(anchor,insert("source_pacing.inc")+"\n"+anchor)
cp_after("warp.cpp","    track_fg();","    sourcepace::tick(swapchain);")

# STALKER 2 only. Override the presentation route without modifying saved preferences.
Path("src/repeat_warp.h").write_text(insert("repeat_warp.h"),encoding="utf-8")
for unit in ("main.cpp","warp.cpp"):
    cp_after(unit,'#include "warp.h"','#include "repeat_warp.h"')
cp_after("settings.h","    bool s2_limit = false;","    bool s2_smooth = false;")
cp_after("settings.cpp",'    f("Stalker2SourceLimit", s.s2_limit);','    f("Stalker2SmoothRepeats", s.s2_smooth);')
cp_after("main.cpp",'        ImGui::SeparatorText("STALKER 2 - MFG pacing");','''        if (ImGui::Checkbox("Fresh mouse stall correction",&s.s2_smooth)) {
            save_settings(); g_settings_dirty=false;
        }
        ImGui::SetItemTooltip("Uses fresh input after 125% of normal source frame time. Overrides presentation, queue and overlay cap while active.");
        if (s.s2_smooth) {
            ImGui::TextWrapped("Requires Frame Warp, Warp with DLSS FG, camera following and first-person pivot. Uses its own fresh samples.");
            ImGui::TextDisabled("%s",repeatwarp::enabled.load()?"Own presentation requested":"Waiting for Frame Warp and FG");
            ImGui::Text("Missed source deadlines: %u",repeatwarp::deadlines.missed.load());
            ImGui::SetItemTooltip("One per overdue source frame, including stalls without mouse movement.");
            ImGui::Text("Warped frames presented: %u",repeatwarp::filled.load());
            ImGui::SetItemTooltip("Successful Present calls with a fresh rotation on a repeated picture. Display scanout may differ.");
            ImGui::Text("Recovery frames: %u",repeatwarp::recovered.load());
            if (ImGui::Button("Reset stall counters")) {
                repeatwarp::deadlines.missed.store(0);
                repeatwarp::filled.store(0);
                repeatwarp::recovered.store(0);
            }
            const unsigned us=repeatwarp::threshold_us.load();
            if (us) ImGui::Text("Source stall threshold %.2f ms (125%% of %.2f ms)",us*.001,us*.0008);
        }''')
anchor='''    {
        const char* modes[] = {"In the game's frames (game frame rate)"'''
edit("main.cpp",anchor,anchor.replace("    {","    if (!repeatwarp::enabled.load()) {"))
warp("    const bool overlay_mode = g_settings.present_mode != 0;",'''    const bool smooth_repeats = g_settings.s2_smooth && sourcepace::detected() &&
        g_settings.enabled && g_settings.fg_support && g_fg.on;
    if (repeatwarp::enabled.load(std::memory_order_relaxed)!=smooth_repeats)
        repeatwarp::enabled.store(smooth_repeats);
    const bool overlay_mode = smooth_repeats || g_settings.present_mode != 0;''')
warp("struct Shown {",insert("repeat_warp.inc")+"\nstruct Shown {")
cp_after("warp.cpp","    GroupRefresh group_refresh;","    RepeatHistory history{};")
cp_after("warp.cpp","        first_shown = 0;", "        history={};")
cp_after("warp.cpp","                current_gen = g_pub.generation;","                history={};")
warp("        cfg.latency = UINT(std::clamp(g_settings.present_queued_frames, 1, 3));",'''        const bool smooth_mode=repeatwarp::enabled.load();
        cfg.latency = smooth_mode ? 1u : UINT(std::clamp(g_settings.present_queued_frames, 1, 3));''')
warp("        const int cap = g_settings.present_fps_cap;", "        const int cap = smooth_mode ? 0 : g_settings.present_fps_cap;")
warp("        if (fixed_refresh) fixed_view = presenter_view(due, shown.cam, &group_refresh);",'''        const bool smoothing=smooth_mode && shown.cam.grouped && !g_settings.debug_view && !g_settings.test_yaw;
        if (fixed_refresh && !smoothing) fixed_view = presenter_view(due, shown.cam, &group_refresh);''')
warp("        in.route = select_route(shown.cam, h, sequence, aim_now,",
     "        in.route = smoothing ? WarpRoute::live : select_route(shown.cam, h, sequence, aim_now,")
anchor="""        if (in.route == WarpRoute::clean)
            store_matrix(ps.matrix_ptr, g_lw.fixed.matrix);"""
warp(anchor,'''        if (smoothing) {
            fixed_view=history.sample(shown.cam,stay_now!=0);
            ps.matrix_ptr[32]=(fixed_view.yaw!=0 || fixed_view.pitch!=0)?1.f:0.f;
        } else history={};
'''+anchor)
cp_after("warp.cpp","        last_present = qpc_now();",'''        if (smoothing) {
            if (hr==S_OK && (fixed_view.yaw!=0 || fixed_view.pitch!=0)) {
                if (stay_now) ++repeatwarp::filled;
                else ++repeatwarp::recovered;
            }
            if (sourcepace::recording.load(std::memory_order_relaxed))
                sourcepace::event(stay_now?"overlay_repeat":"overlay_new",uint32_t(shown_seq),last_present,
                    0,shown.cam.base.fwd,fixed_view.yaw,fixed_view.pitch);
        }''')
# Reuse the fractional filter and retain the overlay's HDR conversion.
both("if (convert == 3 && filter_rotation > 0.5)",
     "if ((convert == 3 || (mask_flags & 0x40000000u)!=0u) && filter_rotation > 0.5)")
warp("""        set_blit_params(L, view, uint32_t(overlay.conversion()), w, h, ps.matrix.Get(), gpu_at(base));
        L->DrawInstanced(3, 1, 0, 0);""","""        write_srv(base+4,smoothing?shown.color.Get():nullptr,typed_format(shown.color->GetDesc().Format));
        if (smoothing) barrier(L,shown.color.Get(),kNpsr,kAllSrv);
        set_blit_params(L,view,uint32_t(overlay.conversion()),w,h,ps.matrix.Get(),gpu_at(base),
                        true,0,false,false,smoothing?0x40000000u:0u);
        L->DrawInstanced(3, 1, 0, 0);
        if (smoothing) barrier(L,shown.color.Get(),kAllSrv,kNpsr);""")

# Event-driven stall mode. Publish cadence under the same lock as the picture.
cp_after("warp.cpp","struct Set {","    repeatwarp::Plan plan{};")
cp_after("warp.cpp","struct Shown {","    repeatwarp::Plan plan{};")
cp_after("warp.cpp","        W.seq = ++g_pub.seq;",'''        if (repeatwarp::enabled.load(std::memory_order_relaxed)) {
            static repeatwarp::SourceClock clock{};
            static uint64_t generation=0, seq=0;
            if (generation!=g_pub.generation || seq+1!=W.seq) clock={};
            const auto stamp=qpc_now();
            if (p.by_index && g_fg.cadence.original() && p.present_index==clock.last+1u)
                repeatwarp::deadlines.check(clock.plan,qpc_ms(stamp-clock.plan.original));
            W.plan=clock.observe(stamp,qpc_freq(),p.present_index,
                p.by_index ? g_fg.cadence.size : 0u,g_fg.cadence.original());
            generation=g_pub.generation;
            seq=W.seq;
            repeatwarp::threshold_us.store(unsigned(W.plan.threshold()*1000+.5));
        } else W.plan={};''')
cp_after("warp.cpp","                shown.cam = s.cam;","                shown.plan=s.plan;")
# A publication can precede GPU completion. Wake at completion, not before.
warp("    if (g_pres_wake) SetEvent(g_pres_wake);\n\n    st.record_ms",'''    if (g_pres_wake && (!repeatwarp::enabled.load() ||
        FAILED(g_dev.fence->SetEventOnCompletion(value,g_pres_wake)))) SetEvent(g_pres_wake);

    st.record_ms''')
cp_after("warp.cpp","    RepeatHistory history{};",'''    bool have_credit=false;
    double next_attempt_ms=0;''')
warp("        if (!overlay.matches(cfg)) wait_pres_idle();","        if (!overlay.matches(cfg)) { have_credit=false; wait_pres_idle(); }")
warp("        wait_pumping(overlay, overlay.waitable(), 100);",'''        if (!have_credit) wait_pumping(overlay, overlay.waitable(), 100);
        have_credit=false;''')
cp_after("warp.cpp","                first_shown = due;","                next_attempt_ms=s.plan.first(qpc_ms(due-s.plan.original));")
anchor="        if (!shown.color || !shown.depth) continue;"
warp(anchor,'''        if (smooth_mode && (!shown.color || !shown.depth || stay_now)) {
            // Keep the swapchain credit until we actually submit. Re-check
            // finished pictures before any correction, even on a timer wake.
            const double age=first_shown?qpc_ms(qpc_now()-first_shown):0.;
            if (stay_now && shown.plan.source_ms>0)
                repeatwarp::deadlines.check(shown.plan,qpc_ms(qpc_now()-shown.plan.original));
            const bool armed=shown.color && shown.depth && shown.cam.grouped && history.stamp &&
                !g_settings.debug_view && !g_settings.test_yaw && shown.plan.spacing_ms>0;
            bool submit=false;
            if (armed && age>=next_attempt_ms) {
                // A late wake consumes just one slot. Never burst to catch up.
                next_attempt_ms=age+shown.plan.spacing_ms;
                int64_t x=0,y=0;
                g_input.read(x,y);
                submit=(x!=history.x || y!=history.y);
            }
            if (!submit) {
                have_credit=true;
                const double delay=armed ? std::clamp(next_attempt_ms-age,.001,16.) : 16.;
                LARGE_INTEGER relative{};
                relative.QuadPart=-int64_t(delay*10000.);
                if (timer && g_pres_wake && SetWaitableTimer(timer,&relative,0,nullptr,nullptr,FALSE)) {
                    HANDLE events[]={g_pres_wake,timer};
                    MsgWaitForMultipleObjectsEx(2,events,20,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
                } else wait_pumping(overlay,g_pres_wake,DWORD(delay)+1);
                continue;
            }
        }
'''+anchor)
