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

# The in-game path owns one snapshot per picture, including the final real one.
Path("src/fresh_mouse.h").write_text(insert("fresh_mouse.h"), encoding="utf-8")
edit("settings.h", "int fg_advance_percent = 100;", """bool fg_fresh_mouse = false;
    int fg_advance_percent = 100;""")
edit("settings.cpp", 'f("FGMaxLeadMs", s.fg_max_ms);', '''f("FGMaxLeadMs", s.fg_max_ms);
    f("FGFreshMouse", s.fg_fresh_mouse);''')
edit("warp.h", "double fg_budget_ms", """bool fresh_mouse_used = false;
    double fg_budget_ms""")
edit("main.cpp", '            if (ImGui::Button("Reset FG timing")) {', '''            changed(ImGui::Checkbox("Fresh mouse sampling (FG)", &s.fg_fresh_mouse));
            if (s.fg_fresh_mouse) {
                if (!s.follow_game_camera || !s.use_markers)
                    ImGui::TextWrapped("Enable camera following and Reflex markers for fresh mouse input.");
                else if (st.fresh_mouse_used)
                    ImGui::TextDisabled("Fresh mouse active on the last picture");
                else
                    ImGui::TextWrapped("Standard timing in use. Fresh input needs mouse motion, calibrated sensitivity and a matched Reflex camera.");
            }
            if (ImGui::Button("Reset FG timing")) {
                s.fg_fresh_mouse = false;''')
warp('#include "fg_lead.h"', '#include "fg_lead.h"\n#include "fresh_mouse.h"')
warp("    float reach = 1.0f;   // ... then this share of the rest of the way to the newest input (the latency setting)", """    float reach = 1.0f;   // ... then this share of the rest of the way to the newest input (the latency setting)
    FreshMouse fresh;""")
warp("        st.fg_target_ms = qpc_ms(target.lead);", """        st.fg_target_ms = qpc_ms(target.lead);
        if (g_settings.fg_fresh_mouse && target.follow && !cam.direct && cam.extra_yaw == 0 &&
            g_settings.use_markers && p.cam_match == 2 && p.cam.has_index && p.cam.index == p.present_index &&
            (!observe || bench.mode == 1) &&
            (mouse_in_use(qpc_now()) || (g_settings.fg_steady_pan && g_settings.fg_fine_aim &&
             recent_fine_motion(g_input.last_event_qpc(),qpc_now(),qpc_freq()))) &&
            camera::follows_mouse() == 1 &&
            (!g_settings.sens_auto || camera::measured().yaw_ok)) {
            FreshMouse ref;
            const auto& end = g_fg.current.base;
            camera::Motion motion;
            camera::MotionOptions options;
            options.in_game = true;
            options.orbit = cam.orbit;
            if (hooks::frame_ref(p.present_index,ref.x,ref.y,ref.marker) &&
                fresh_marker_valid(ref.marker,end.t,qpc_now(),qpc_freq()) &&
                end.ok && !end.ngx && cam.base.t <= end.t &&
                camera::motion_at(end.t,cam.base,false,motion,options) &&
                motion.sampled && motion.known == end.t) {
                ref.to_marker_yaw = motion.yaw;
                ref.to_marker_pitch = motion.pitch;
                target.fresh = ref;
            }
        }""")
warp("        v.sampled = v.sampled && fg && aim == c.base.t + target.lead;", """        v.sampled = v.sampled && fg && aim == c.base.t + target.lead;
        if (fg && target.fresh.marker) {
            float yaw, pitch;
            if (fresh_rotation(target.fresh,now,qpc_freq(),x,y,c.yaw_per_count,c.pitch_per_count,yaw,pitch)) {
                // Replace the predicted turn, preserving the existing translation and orbit.
                add_orbit(c,v.yaw,v.pitch,yaw,pitch,v.eye);
                v.yaw = yaw;
                v.pitch = pitch;
                v.sampled = false;
                v.fresh = true;
                g_turn_source.store(3,std::memory_order_relaxed);
            }
        }""")
warp("bool sampled = false;  // the requested time was covered by input history",
     "bool sampled = false;  // the requested time was covered by input history\n    bool fresh = false;")
warp("s.active = warped && !clean && !(observe && bench.mode>=6);",
     "s.active = warped && !clean && !submitted.fresh && !(observe && bench.mode>=6);")
warp("    st.warping = warped;\n    st.hud_source", """    st.fresh_mouse_used = warped && submitted.fresh;
    st.warping = warped;
    st.hud_source""")

edit("settings.h","bool fg_fresh_mouse = false;", """bool fg_fresh_mouse = false;
    bool fg_steady_pan = true;
    bool fg_fine_aim = true, fg_pan_pacing = true;
    int fg_mouse_stability = 65;""")
edit("settings.cpp",'f("FGFreshMouse", s.fg_fresh_mouse);','''f("FGFreshMouse", s.fg_fresh_mouse);
    f("FGSteadyPan", s.fg_steady_pan);
    f("FGFineAim", s.fg_fine_aim);
    f("FGPanPacing", s.fg_pan_pacing);
    f("FGMouseStability", s.fg_mouse_stability);''')
edit("settings.cpp","    s.fg_max_ms = std::clamp(s.fg_max_ms, 0, 17);", """    s.fg_max_ms = std::clamp(s.fg_max_ms, 0, 17);
    s.fg_mouse_stability = std::clamp(s.fg_mouse_stability, 0, 90);""")
edit("main.cpp","            if (s.fg_fresh_mouse) {",'''            if (s.fg_fresh_mouse) {
                changed(ImGui::Checkbox("Steady pan correction", &s.fg_steady_pan));
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Compensate for uneven FG submission timing during continuous turns. Replaces mouse smoothing.");
                if (s.fg_steady_pan) {
                    changed(ImGui::Checkbox("Fine aim correction", &s.fg_fine_aim));
                    if (ImGui::IsItemHovered())
                        ImGui::SetTooltip("Keep small mouse movements responsive and reduce jumps when reversing direction.");
                    if (s.fg_fine_aim) {
                        changed(ImGui::Checkbox("Continuous pan pacing", &s.fg_pan_pacing));
                        if (ImGui::IsItemHovered())
                            ImGui::SetTooltip("Spread slow turns across closely submitted FG pictures. May reduce the initial lead. Also limits jumps during faster pans.");
                    }
                }
                if (!s.fg_steady_pan) {
                changed(ImGui::SliderInt("Mouse stability", &s.fg_mouse_stability, 0, 90, "%d%%", 0));
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Smooth uneven FG camera steps. Set to 0 for the original fresh input.");
                }''')
edit("main.cpp","                s.fg_fresh_mouse = false;", """                s.fg_fresh_mouse = false;
                s.fg_steady_pan = true;
                s.fg_fine_aim = true;
                s.fg_pan_pacing = true;
                s.fg_mouse_stability = 65;""")
warp("    FreshMouse fresh;", """    FreshMouse fresh;
    FreshHistory previous;
    unsigned fresh_place = 0;
    int64_t interval = 0;
    bool steady_pan = false, fine_aim = false, pan_pacing = false;
    unsigned fresh_size = 0;
    uint64_t fresh_frame = 0;
    int stability = 0;""")
warp("    const bool timed = game_target(p, cam, target);", """    static thread_local FreshHistory last_fresh;
    const bool timed = game_target(p, cam, target);""")
warp("                target.fresh = ref;", """                target.fresh = ref;
                target.previous = last_fresh;
                target.fresh_frame = frame;
                target.fresh_size = g_fg.cadence.size;
                target.steady_pan = g_settings.fg_steady_pan;
                target.fine_aim = g_settings.fg_fine_aim;
                target.pan_pacing = g_settings.fg_pan_pacing;
                target.stability = target.steady_pan ? 0 : g_settings.fg_mouse_stability;
                target.fresh_place = g_fg.cadence.place;
                target.interval = (end.t-g_fg.prev.base.t)/target.fresh_size;""")
warp("                // Replace the predicted turn, preserving the existing translation and orbit.", """                v.pan = {now,x,y,target.fresh.marker,target.fresh_place,
                         target.fresh.to_marker_yaw,target.fresh.to_marker_pitch,0.f};
                if (target.steady_pan && target.interval>0 && target.previous.stamp &&
                    target.previous.frame+1==target.fresh_frame && target.previous.size==target.fresh_size &&
                    now>=target.previous.stamp && now-target.previous.stamp<=qpc_freq()/20 &&
                    std::fabs(c.vfov-target.previous.fov)<.02f) {
                    const auto& prev=target.previous.pan;
                    const bool first=target.fresh_place==0 && prev.place+1==target.fresh_size &&
                        prev.marker<target.fresh.marker;
                    const bool next=target.fresh_place==prev.place+1 && prev.marker==target.fresh.marker;
                    int64_t ox=0, oy=0;
                    bool covered=false;
                    if ((first || next) && camera::mouse_at(now-qpc_freq()*8/1000,ox,oy,&covered) && covered) {
                        v.pan.advance=pan_advance(prev,v.pan,target.interval);
                        v.pan.share=burst_share(prev,v.pan,target.interval,target.fresh_size);
                        const float ms=float(qpc_ms(target.interval));
                        const float sy=first?v.pan.remaining_yaw/(target.fresh_size-1):
                            prev.remaining_yaw-v.pan.remaining_yaw;
                        const float sp=first?v.pan.remaining_pitch/(target.fresh_size-1):
                            prev.remaining_pitch-v.pan.remaining_pitch;
                        // Count matching strides only across real frame boundaries.
                        v.pan.step_x=sy;
                        v.pan.step_y=sp;
                        const auto run=[&](float step,float prior,unsigned n) {
                            if (!first) return n;
                            return matching_pan(step,prior) ? std::min(n+1u,2u) : 0u;
                        };
                        v.pan.runs_x=run(sy,prev.step_x,prev.runs_x);
                        v.pan.runs_y=run(sp,prev.step_y,prev.runs_y);
                        const auto axis=[&](float raw,float last,float step,int64_t recent,int64_t delta,float scale,unsigned runs) {
                            if(target.fine_aim) {
                                const float result=fine_aim_axis(raw,last,step,v.pan.advance,float(recent)*scale,float(delta)*scale,ms,scale,target.pan_pacing && runs>=2);
                                if (!target.pan_pacing) return result;
                                return slow_turn(result,raw,last,step,target.fresh_size-target.fresh_place,
                                    float(recent)*scale,float(delta)*scale,ms,scale,v.pan.share);
                            }
                            return pan_axis(raw,last,step,v.pan.advance,float(recent)*scale,float(delta)*scale,ms);
                        };
                        yaw=axis(yaw,target.previous.yaw,sy,x-ox,x-prev.x,c.yaw_per_count,v.pan.runs_x);
                        pitch=axis(pitch,target.previous.pitch,sp,y-oy,y-prev.y,c.pitch_per_count,v.pan.runs_y);
                    }
                }
                if (target.stability>0) {
                    int64_t old_x=0, old_y=0;
                    bool covered=false;
                    if (camera::mouse_at(now-qpc_freq()*8/1000,old_x,old_y,&covered) && covered)
                        stabilize_fresh(target.previous,target.fresh_frame,target.fresh_size,now,qpc_freq(),
                            c.vfov,target.stability,float(x-old_x)*c.yaw_per_count,
                            float(y-old_y)*c.pitch_per_count,yaw,pitch);
                }
                // Replace the predicted turn, preserving the existing translation and orbit.""")
warp("    st.fresh_mouse_used = warped && submitted.fresh;", """    st.fresh_mouse_used = warped && submitted.fresh;
    // Publish once, only after submission. Route trials must not advance history.
    last_fresh = st.fresh_mouse_used && (target.stability>0 || target.steady_pan)
        ? FreshHistory{frame,qpc_now(),target.fresh_size,submitted.yaw,submitted.pitch,cam.vfov,submitted.pan}
        : FreshHistory{};""")

warp("    bool fresh = false;", """    bool fresh = false;
    PanSample pan;""")

edit("settings.h","    bool fg_fine_aim = true, fg_pan_pacing = true;", """    bool fg_fine_aim = true, fg_pan_pacing = true;
    bool fg_anchor = false;""")
edit("settings.cpp",'    f("FGPanPacing", s.fg_pan_pacing);','''    f("FGPanPacing", s.fg_pan_pacing);
    f("FGMarkerCorrection", s.fg_anchor);''')
edit("main.cpp",'                    if (s.fg_fine_aim) {','''                    if (s.fg_fine_aim) {
                        changed(ImGui::Checkbox("Marker correction (experimental)", &s.fg_anchor));
                        if (ImGui::IsItemHovered())
                            ImGui::SetTooltip("Reconcile small discrepancies when the game consumes a new mouse sample. Off uses the previous timing.");''')
edit("main.cpp","                s.fg_fine_aim = true;", "                s.fg_fine_aim = true;\n                s.fg_anchor = false;")
warp("    bool steady_pan = false, fine_aim = false, pan_pacing = false;", "    bool steady_pan = false, fine_aim = false, pan_pacing = false, anchor = false;")
warp("                target.fine_aim = g_settings.fg_fine_aim;","""                target.fine_aim = g_settings.fg_fine_aim;
                target.anchor = g_settings.fg_anchor;""")
warp("                if (target.steady_pan && target.interval>0 && target.previous.stamp &&","""                v.pan.anchor_x.raw=yaw;
                v.pan.anchor_y.raw=pitch;
                if (target.steady_pan && target.interval>0 && target.previous.stamp &&""")
warp("                        v.pan.step_y=sp;","""                        v.pan.step_y=sp;
                        if(target.fine_aim && target.anchor && prev.time>0) {
                            yaw=anchor_turn(v.pan.anchor_x,prev.anchor_x,now,qpc_freq(),sy,
                                float(x-prev.x)*c.yaw_per_count,ms,c.yaw_per_count,first);
                            pitch=anchor_turn(v.pan.anchor_y,prev.anchor_y,now,qpc_freq(),sp,
                                float(y-prev.y)*c.pitch_per_count,ms,c.pitch_per_count,first);
                        }""")
edit("warp.h","    // ReShade events.","""    // ReShade events.
    void trace_finish(reshade::api::swapchain* sc);
    int capture_state() const;""")
warp("// Warp in the game's frames: the frame", "static std::atomic<int> trace_state{0};\n"+insert("present_trace.inc")+"\n// Warp in the game's frames: the frame")
warp("void Warp::on_present(reshade::api::command_queue* queue, reshade::api::swapchain* swapchain) {","""void Warp::trace_finish(reshade::api::swapchain* sc) { present_trace.finish(sc); }
int Warp::capture_state() const { return trace_state.load(); }

void Warp::on_present(reshade::api::command_queue* queue, reshade::api::swapchain* swapchain) {
    const auto trace_entry=qpc_now();""")
warp("    if (foreground) handle_keys();","""    if (foreground) handle_keys();
    present_trace.begin(swapchain,frame,trace_entry,foreground,mx,my);""")
warp("    const bool timed = game_target(p, cam, target);","""    const bool timed = game_target(p, cam, target);
    auto* trace=present_trace.row;
    if(trace) {
        trace->matched=p.cam_match;trace->timed=timed;
        trace->sx=cam.yaw_per_count;trace->sy=cam.pitch_per_count;
        trace->pose=cam.base;trace->fov=cam.vfov;
    }""")
warp("    if (warped) g_lw.routes.submitted(in.route, frame, qpc_now());","""    if (trace) {
        trace->submit=qpc_now();
        trace->route=int(in.route);trace->warped=warped;
        trace->fresh=warped && submitted.fresh;
        trace->hud=p.hud_used;
        trace->yaw=submitted.yaw;trace->pitch=submitted.pitch;
        trace->late=warped && !clean && !submitted.fresh && !(observe && bench.mode>=6);
        if (submitted.fresh) {
            const auto& a=submitted.pan;
            trace->sample=a.time;trace->x=a.x;trace->y=a.y;trace->marker=a.marker;
            trace->step_x=a.step_x;trace->step_y=a.step_y;
            trace->left_x=a.remaining_yaw;trace->left_y=a.remaining_pitch;
            trace->raw_x=a.anchor_x.raw;trace->raw_y=a.anchor_y.raw;
            trace->adjust_x=a.anchor_x.offset;trace->adjust_y=a.anchor_y.offset;
        }
    }
    if (warped) g_lw.routes.submitted(in.route, frame, qpc_now());""")
edit("main.cpp","void on_reshade_present(","""void finish_trace(reshade::api::command_queue*,reshade::api::swapchain* sc) {
    if(g_warp.capture_state()==1 && sc && sc->get_device()->get_api()==reshade::api::device_api::d3d12)
        g_warp.trace_finish(sc);
}

void on_reshade_present(""")
for fn in ("register_event","unregister_event"):
    line=f"            reshade::{fn}<reshade::addon_event::present>(on_present);"
    edit("main.cpp",line,line+f"\n            reshade::{fn}<reshade::addon_event::finish_present>(finish_trace);")
edit("main.cpp","        if (!s.present_mode && s.fg_support) {","""        if (!s.present_mode) {
            ImGui::TextWrapped("Ctrl+F7 in game records 5 seconds of frame order, relative mouse counts and warp timing to FrameWarp-*.csv next to the add-on.");
            switch(g_warp.capture_state()) {
            case 1: ImGui::TextDisabled("Recording frame timing...");break;
            case 2: ImGui::TextDisabled("Capture saved. See ReShade.log for the filename.");break;
            case 3: ImGui::TextWrapped("Could not save capture. Check folder permissions and ReShade.log.");break;
            }
        }
        if (!s.present_mode && s.fg_support) {""")
warp("struct Slot {\n    BenchSlot bench;", """struct Slot {
    BenchSlot bench;
    ComPtr<ID3D12Resource> strip;
    DXGI_FORMAT strip_format=DXGI_FORMAT_UNKNOWN;
    unsigned strip_id=0;
    int64_t strip_start=0;""")
warp("        s.bench = BenchSlot{};", """        s.bench = BenchSlot{};
        s.strip.Reset();
        s.strip_id=0;""")
warp("    auto& bench=s.bench;", """    if (s.strip_id) trace_read_strip(s);
    auto& bench=s.bench;""")
warp("    if(observe) {\n        bench_copy(bench,L,bb,true);","""    const bool captured=trace && present_trace.visual && trace_record_strip(s,L,f.bb_copy.Get(),bb);
    if(observe) {
        bench_copy(bench,L,bb,true);""")
warp("        trace->submit=qpc_now();","""        trace->submit=qpc_now();
        if (captured) {
            s.strip_id=present_trace.n;
            s.strip_start=present_trace.start;
        }""")
edit("main.cpp",'            switch(g_warp.capture_state()) {','''            ImGui::TextWrapped("Ctrl+Shift+F7 also records 128 x 16 pixel strips just above center before and after each warp.");
            switch(g_warp.capture_state()) {''')

# Fractional sampling of the current picture for rotation-only fresh warps.
edit("settings.h","    bool fg_anchor = false;", """    bool fg_anchor = false;
    bool fg_subpixel = true;""")
edit("settings.cpp",'    f("FGMarkerCorrection", s.fg_anchor);','''    f("FGMarkerCorrection", s.fg_anchor);
    f("FGSubpixel", s.fg_subpixel);''')
edit("main.cpp",'                changed(ImGui::Checkbox("Steady pan correction", &s.fg_steady_pan));','''                changed(ImGui::Checkbox("Subpixel rotation", &s.fg_subpixel));
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Filter fractional turns from the original picture. May soften fine details. Skips extra first-person translation warp. Falls back for separated HUD.");
                changed(ImGui::Checkbox("Steady pan correction", &s.fg_steady_pan));''')
edit("main.cpp","                s.fg_anchor = false;", "                s.fg_anchor = false;\n                s.fg_subpixel = true;")
# The compose and blit tables are separate. The compose pass still uses
# the red channel of t4 for the previous mask. No root layout change.
edit("shaders.h","Texture2D<float> previous_mask : register(t4);","Texture2D<float4> prior_or_scene : register(t4);")
edit("shaders.h","a = previous_mask.Load(p);","a = prior_or_scene.Load(p).r;")
edit("shaders.h","row_major float4x4 from_drawn; };","row_major float4x4 from_drawn; float filter_rotation; };")
edit("shaders.h","    c.rgb = edge_smear(p.xy, c.rgb);","""    c.rgb = edge_smear(p.xy, c.rgb);
    // Reuse the exact submitted target-to-rendered matrix. Filter from
    // the source once, never resample the already warped output.
    [branch] if (convert == 3 && filter_rotation > 0.5)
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
                float2 t=frac(xy);
                float3 lo=lerp(prior_or_scene.Load(a0).rgb,prior_or_scene.Load(a1).rgb,t.x);
                float3 hi=lerp(prior_or_scene.Load(b0).rgb,prior_or_scene.Load(b1).rgb,t.x);
                c.rgb=lerp(lo,hi,t.y);
            }
        }
    }""")
warp("    // The warped picture into the back buffer.","""    // Only the in-game blit has the original picture in this table.
    const bool filter_candidate = warped && target.fresh.marker && g_settings.fg_subpixel &&
        !p.hud_used && !cam.direct && cam.orbit==0 && g_settings.debug_view==0;
    write_srv(p.base+kBlitSrv+4,filter_candidate?f.bb_copy.Get():nullptr,typed_format(f.format));
    // The warped picture into the back buffer.""")
warp("        set_blit_params(L, view, 0, w, h, s.matrix.Get(), gpu_at(p.base + kBlitSrv));","""        if (filter_candidate) barrier(L,f.bb_copy.Get(),kNpsr,kAllSrv);
        set_blit_params(L, view, filter_candidate?3u:0u, w, h, s.matrix.Get(), gpu_at(p.base + kBlitSrv));""")
warp("""        L->DrawInstanced(3, 1, 0, 0);
        barrier(L, f.out.Get(),""","""        L->DrawInstanced(3, 1, 0, 0);
        if (filter_candidate) barrier(L,f.bb_copy.Get(),kAllSrv,kNpsr);
        barrier(L, f.out.Get(),""")
warp("""        write_matrix_view(s.matrix_ptr, cam, submitted);
    }
    queue->flush_immediate_command_list();""","""        write_matrix_view(s.matrix_ptr, cam, submitted);
    }
    // Slot owns a 256 byte upload buffer. The first 128 bytes are NGX
    // matrices. Only this blit reads the extra flag after the final sample.
    const float travel=std::hypot(submitted.eye[0],submitted.eye[1],submitted.eye[2]);
    const bool filtered=filter_candidate && submitted.fresh && submitted.valid &&
        travel*focal_pixels(cam,h) <= .15f*std::max(cam.near_o,g_settings.near_exclude);
    if (filter_candidate) {
        s.matrix_ptr[32]=filtered?1.f:0.f;
        _mm_sfence();
    }
    queue->flush_immediate_command_list();""")
warp("        trace->submit=qpc_now();","""        trace->submit=qpc_now();
        trace->subpixel=filtered;
        trace->translation=travel;
        trace->orbit=cam.orbit;""")

# Keep route selection and the final matrix on the same rotation-only path.
warp("    int stability = 0;", "    int stability = 0;\n    bool rotation_only = false;")
warp("    View submitted;", """    target.rotation_only = target.fresh.marker && g_settings.fg_subpixel &&
        !p.hud_used && !cam.direct && cam.orbit==0 && g_settings.debug_view==0;
    View submitted;""")
warp("                add_orbit(c,v.yaw,v.pitch,yaw,pitch,v.eye);", """                if (target.rotation_only) {
                    for (float& axis : v.eye) axis=0.f;
                } else {
                    add_orbit(c,v.yaw,v.pitch,yaw,pitch,v.eye);
                }""")
warp("""    const bool filter_candidate = warped && target.fresh.marker && g_settings.fg_subpixel &&
        !p.hud_used && !cam.direct && cam.orbit==0 && g_settings.debug_view==0;""",
     "    const bool filter_candidate = warped && target.rotation_only;")

edit("settings.h","    bool fg_subpixel = true;","    bool fg_subpixel = true;\n    bool fg_vector = true;")
edit("settings.cpp",'    f("FGSubpixel", s.fg_subpixel);','    f("FGSubpixel", s.fg_subpixel);\n    f("FGVectorPacing", s.fg_vector);')
edit("main.cpp","                s.fg_subpixel = true;", "                s.fg_subpixel = true;\n                s.fg_vector = true;")
edit("main.cpp",'                        changed(ImGui::Checkbox("Marker correction (experimental)", &s.fg_anchor));','''                        if (s.fg_pan_pacing) {
                            changed(ImGui::Checkbox("Joint axis pacing", &s.fg_vector));
                            if (ImGui::IsItemHovered())
                                ImGui::SetTooltip("Pace turns in two dimensions to reduce jumps during circles and flicks. May reduce the lead after a fast reversal.");
                        }
                        changed(ImGui::Checkbox("Marker correction (experimental)", &s.fg_anchor));''')
warp("    bool rotation_only = false;", "    bool rotation_only = false;\n    bool vector_pacing = false;")
warp("                target.anchor = g_settings.fg_anchor;", "                target.anchor = g_settings.fg_anchor;\n                target.vector_pacing = g_settings.fg_vector;")
warp("""                        yaw=axis(yaw,target.previous.yaw,sy,x-ox,x-prev.x,c.yaw_per_count,v.pan.runs_x);
                        pitch=axis(pitch,target.previous.pitch,sp,y-oy,y-prev.y,c.pitch_per_count,v.pan.runs_y);""","""                        bool paced=false;
                        if (target.fine_aim && target.pan_pacing && target.vector_pacing && v.pan.share>=.60f) {
                            // Exclude the camera turn already scheduled in this group.
                            View end_view;
                            end_view.valid=true;
                            end_view.yaw=yaw-v.pan.remaining_yaw;
                            end_view.pitch=pitch-v.pan.remaining_pitch;
                            end_view=limit_game_view(c,end_view,fg,phase);
                            if (end_view.valid && pace_turn_2d(end_view.yaw,end_view.pitch,
                                target.previous.yaw,target.previous.pitch,sy,sp,
                                std::max(std::fabs(c.yaw_per_count),std::fabs(c.pitch_per_count)),
                                v.pan.share,target.fresh_size)) {
                                yaw=end_view.yaw;
                                pitch=end_view.pitch;
                                paced=true;
                            }
                        }
                        if (!paced) {
                            yaw=axis(yaw,target.previous.yaw,sy,x-ox,x-prev.x,c.yaw_per_count,v.pan.runs_x);
                            pitch=axis(pitch,target.previous.pitch,sp,y-oy,y-prev.y,c.pitch_per_count,v.pan.runs_y);
                        }""")

edit("settings.h","    bool fg_vector = true;","    bool fg_vector = true;\n    bool fg_trajectory = true;")
edit("settings.cpp",'    f("FGVectorPacing", s.fg_vector);','    f("FGVectorPacing", s.fg_vector);\n    f("FGTrajectory", s.fg_trajectory);')
edit("main.cpp","                s.fg_vector = true;", "                s.fg_vector = true;\n                s.fg_trajectory = true;")
edit("main.cpp",'                                ImGui::SetTooltip("Pace turns in two dimensions to reduce jumps during circles and flicks. May reduce the lead after a fast reversal.");','''                                ImGui::SetTooltip("Pace turns in two dimensions to reduce jumps during circles and flicks. May reduce the lead after a fast reversal.");
                            if (s.fg_vector) {
                                changed(ImGui::Checkbox("Trajectory pacing", &s.fg_trajectory));
                                if (ImGui::IsItemHovered())
                                    ImGui::SetTooltip("Carry camera velocity across generated and real pictures. May soften the first movement or reversal. Disable for the previous joint pacing.");
                            }''')
warp("    bool vector_pacing = false;", "    bool vector_pacing = false;\n    bool trajectory = false;")
warp("                target.vector_pacing = g_settings.fg_vector;", "                target.vector_pacing = g_settings.fg_vector;\n                target.trajectory = g_settings.fg_trajectory;")
warp("                            if (end_view.valid && pace_turn_2d(end_view.yaw,end_view.pitch,", """                            const bool trajectory=end_view.valid && target.trajectory &&
                                pace_trajectory(end_view.yaw,end_view.pitch,target.previous,sy,sp,v.pan,target.fresh_size);
                            if (trajectory || (end_view.valid && pace_turn_2d(end_view.yaw,end_view.pitch,""")
warp("                                v.pan.share,target.fresh_size)) {","                                v.pan.share,target.fresh_size))) {")
