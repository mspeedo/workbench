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

# ------------------------------------------------------------------------------
# Smoothness & low-latency MFG upgrades:
#   1. Raise kSlots from 4 to 8 so 4x-6x MFG bursts do not stall on GPU fences.
#   2. Sub-count floating-point mouse history (mouse_at_f) + 0.5 ms polling.
#   3. Causal Virtual Aim Clock + speed-independent marker bias + C1 radial soft knee.
#   4. HUD-compatible, anti-ringed 5-tap Catmull-Rom FGSubpixel filtering.
# ------------------------------------------------------------------------------
warp("constexpr int kSlots = 4;                 // game-queue frames the add-on can have in flight",
     "constexpr int kSlots = 8;                 // game-queue frames the add-on can have in flight")
warp("if (!consumed && e.has_index && int32_t(t.index - e.index) < 3 && ms_since(e.qpc) < kDifferenceLifetimeMs) continue;",
     "if (!consumed && e.has_index && int32_t(t.index - e.index) < kSlots - 1 && ms_since(e.qpc) < kDifferenceLifetimeMs) continue;")

edit("camera.h", "bool mouse_at(int64_t qpc, int64_t& x, int64_t& y, bool* sampled = nullptr);",
     """bool mouse_at(int64_t qpc, int64_t& x, int64_t& y, bool* sampled = nullptr);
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

void record_mouse_event(int64_t event_qpc, int64_t x, int64_t y) {
    if (event_qpc <= 0) return;
    std::lock_guard<std::mutex> lock(g_mouse_mutex);
    if (g_edge_n > 0) {
        MouseSample& last = g_edges[(g_edge_next + kMouse - 1) % kMouse];
        if (x == last.x && y == last.y) return;
        if (event_qpc <= last.qpc) {
            last.x = x;
            last.y = y;
            return;
        }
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
    // Prefer packet-edge interpolation so low-polling-rate mice (e.g. 125 Hz = 8 ms)
    // reconstruct as a smooth ramp instead of a zero-order-hold staircase.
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

edit("settings.h", "    bool fg_trajectory = true;", "    bool fg_trajectory = true;\n    bool fg_aim_clock = true;\n    bool fg_burst_pace = true;\n    bool fg_foreground_mouse = true;")
edit("settings.cpp", '    f("FGTrajectory", s.fg_trajectory);', '    f("FGTrajectory", s.fg_trajectory);\n    f("FGAimClock", s.fg_aim_clock);\n    f("FGBurstPace", s.fg_burst_pace);\n    f("FGForegroundMouse", s.fg_foreground_mouse);')
edit("main.cpp", "                s.fg_trajectory = true;", "                s.fg_trajectory = true;\n                s.fg_aim_clock = true;\n                s.fg_burst_pace = true;\n                s.fg_foreground_mouse = true;\n                g_input.set_prefer_foreground(true);")
edit("main.cpp",
     'ImGui::SetTooltip("Filter fractional turns from the original picture. May soften fine details. Skips extra first-person translation warp. Falls back for separated HUD.");',
     'ImGui::SetTooltip("Anti-ringed Catmull-Rom subpixel filter for first-person turns, including with separated HUD. Eliminates pixel-grid crawl and bilinear sharpness pulsing.");')
edit("main.cpp",
     'ImGui::SetTooltip("Carry camera velocity across generated and real pictures. May soften the first movement or reversal. Disable for the previous joint pacing.");',
     '''ImGui::SetTooltip("Carry camera velocity across generated and real pictures. May soften the first movement or reversal. Disable for the previous joint pacing.");
                                changed(ImGui::Checkbox("Causal virtual aim clock", &s.fg_aim_clock));
                                if (ImGui::IsItemHovered())
                                    ImGui::SetTooltip("Sample packet-edge interpolated mouse history at uniform display cadence across bursts and Hardware Flip Metering, with continuous marker-bias reconciliation and soft-knee rotation limits.");
                                changed(ImGui::Checkbox("Burst present pacing (FG)", &s.fg_burst_pace));
                                if (ImGui::IsItemHovered())
                                    ImGui::SetTooltip("Space burst-submitted FG pictures evenly across the frame interval (slot 0 submits immediately) to prevent DXGI FLIP_DISCARD frame drops and burst-and-hold microjudder on GPUs without Hardware Flip Metering.");
                                if (ImGui::Checkbox("Foreground 1000 Hz mouse (GameInput)", &s.fg_foreground_mouse)) {
                                    g_input.set_prefer_foreground(s.fg_foreground_mouse);
                                    changed(true);
                                }
                                if (ImGui::IsItemHovered())
                                    ImGui::SetTooltip("Capture mouse deltas in-process via Windows GameInput at native 1000+ Hz polling rate (bypassing Windows 11 125 Hz background raw-input throttling), with automatic zero-jump fallback to reflex2warp_input.exe.");''')

warp("bool latch_once() {", "std::atomic<bool> g_fresh_poll{false};\n\nbool latch_once() {")
warp("    camera::record_mouse(now, x, y);",
     "    camera::record_mouse(now, x, y);\n    camera::record_mouse_event(g_input.last_event_qpc(), x, y);")
warp("        due.QuadPart = busy ? -5000 : -10000;  // 0.5 ms while a frame waits for the GPU, else 1 ms",
     "        due.QuadPart = (busy || g_fresh_poll.load(std::memory_order_relaxed)) ? -5000 : -10000;  // 0.5 ms while active or Fresh FG")
warp("    g_hist_qpc[frame % 32] = qpc_now();",
     """    g_hist_qpc[frame % 32] = qpc_now();
    camera::record_mouse(g_hist_qpc[frame % 32], mx, my);
    camera::record_mouse_event(g_input.last_event_qpc(), mx, my);
    g_fresh_poll.store(g_fg.on && g_settings.fg_fresh_mouse, std::memory_order_relaxed);""")

warp("    bool trajectory = false;", "    bool trajectory = false;\n    bool aim_clock = false;")
warp("                ref.to_marker_pitch = motion.pitch;", """                ref.to_marker_pitch = motion.pitch;
                camera::Motion group_motion;
                if (g_fg.cadence.place == 0 && g_fg.prev_ok && g_fg.prev.base.ok &&
                    g_fg.prev.base.t < end.t &&
                    camera::motion_at(end.t, g_fg.prev.base, false, group_motion, options) &&
                    group_motion.sampled && group_motion.known == end.t) {
                    ref.group_yaw = group_motion.yaw;
                    ref.group_pitch = group_motion.pitch;
                    ref.has_group_delta = true;
                }""")
warp("                target.trajectory = g_settings.fg_trajectory;",
     "                target.trajectory = g_settings.fg_trajectory;\n                target.aim_clock = g_settings.fg_aim_clock;")

warp("""                v.pan.anchor_x.raw=yaw;
                v.pan.anchor_y.raw=pitch;
                if (target.steady_pan && target.interval>0 && target.previous.stamp &&""",
     """                v.pan.anchor_x.raw=yaw;
                v.pan.anchor_y.raw=pitch;
                bool clock_used=false;
                if (target.aim_clock && target.steady_pan && target.fine_aim && target.pan_pacing && target.interval>0) {
                    const auto& prev=target.previous.pan;
                    const bool same_stream=target.previous.stamp &&
                        target.previous.frame+1==target.fresh_frame &&
                        target.previous.size==target.fresh_size &&
                        now>=target.previous.stamp && now-target.previous.stamp<=qpc_freq()/20 &&
                        std::fabs(c.vfov-target.previous.fov)<.02f;
                    const bool first=same_stream && target.fresh_place==0 &&
                        prev.place+1==target.fresh_size && prev.marker<target.fresh.marker;
                    const bool next=same_stream && target.fresh_place==prev.place+1 &&
                        prev.marker==target.fresh.marker;
                    const bool cont=first || next;
                    if (aim_clock_step(v.pan,prev,cont,now,target.interval,qpc_freq(),target.fresh_place,target.fresh_size,camera::mouse_packet_period_qpc())) {
                        if (cont) {
                            v.pan.step_x=first?v.pan.remaining_yaw/(target.fresh_size-1):
                                prev.remaining_yaw-v.pan.remaining_yaw;
                            v.pan.step_y=first?v.pan.remaining_pitch/(target.fresh_size-1):
                                prev.remaining_pitch-v.pan.remaining_pitch;
                        } else if (target.fresh_place==0 && target.fresh_size>=2) {
                            v.pan.step_x=v.pan.remaining_yaw/(target.fresh_size-1);
                            v.pan.step_y=v.pan.remaining_pitch/(target.fresh_size-1);
                        }
                        reconcile_marker_bias(v.pan,prev,cont,first,target.fresh.x,target.fresh.y,
                            target.fresh.group_yaw,target.fresh.group_pitch,target.fresh.has_group_delta,
                            c.yaw_per_count,c.pitch_per_count,target.fresh_size);
                        double mx=double(x), my=double(y);
                        bool covered=false;
                        if (v.pan.aim_time<now) {
                            if (!camera::mouse_at_f(v.pan.aim_time,mx,my,&covered) || !covered) {
                                mx=double(x); my=double(y);
                            }
                        }
                        float ay=yaw, ap=pitch;
                        if (fresh_rotation_f(target.fresh,now,qpc_freq(),mx,my,c.yaw_per_count,c.pitch_per_count,ay,ap)) {
                            v.pan.anchor_x.raw=ay;
                            v.pan.anchor_y.raw=ap;
                            v.pan.anchor_x.offset=v.pan.bias_x;
                            v.pan.anchor_y.offset=v.pan.bias_y;
                            yaw=ay+v.pan.bias_x;
                            pitch=ap+v.pan.bias_y;
                            clock_used=true;
                        } else {
                            v.pan.clock_valid=false;
                        }
                    }
                }
                if (!clock_used && target.steady_pan && target.interval>0 && target.previous.stamp &&""")

warp("        return limit_game_view(c, lead ? v : limit_frame_turn(c, v, target.reach), fg, phase);",
     """        if (v.fresh && v.pan.clock_valid) {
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

warp("        submitted = observe && bench.mode>=6 ? View{0,0,{},true,true} : game_view(qpc_now(), cam, target, x, y);",
     """        static thread_local BurstPacer burst_pacer;
        static thread_local HANDLE pace_timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        if (g_fg.on && g_fg.by_index && g_settings.fg_burst_pace && !observe && timed && g_fg.cadence.size >= 2) {
            const int64_t pace_period = target.interval > 0 ? target.interval :
                (g_fg.current_ok && g_fg.prev_ok && g_fg.current.base.t > g_fg.prev.base.t
                    ? (g_fg.current.base.t - g_fg.prev.base.t) / g_fg.cadence.size : 0);
            const int64_t deadline = burst_pace_deadline(burst_pacer, p.present_index,
                g_fg.cadence.place, g_fg.cadence.size, qpc_now(), pace_period, qpc_freq());
            if (deadline > 0) {
                const int64_t hz = qpc_freq();
                const int64_t spin_margin = hz / 1600;
                for (int64_t rem = deadline - qpc_now(); rem > spin_margin; rem = deadline - qpc_now()) {
                    const int64_t sleep_100ns = int64_t(double(rem - spin_margin) * 10000000.0 / double(hz));
                    if (pace_timer && sleep_100ns > 1000) {
                        LARGE_INTEGER due;
                        due.QuadPart = -sleep_100ns;
                        if (SetWaitableTimer(pace_timer, &due, 0, nullptr, nullptr, FALSE)) {
                            WaitForSingleObject(pace_timer, 15);
                            continue;
                        }
                    }
                    break;
                }
                while (qpc_now() < deadline) _mm_pause();
                g_input.read(x, y);
            }
        } else {
            burst_pacer.active = false;
        }
        const int64_t submit_now = qpc_now();
        camera::record_mouse(submit_now, x, y);
        camera::record_mouse_event(g_input.last_event_qpc(), x, y);
        submitted = observe && bench.mode>=6 ? View{0,0,{},true,true} : game_view(submit_now, cam, target, x, y);""")

warp("            trace->adjust_x=a.anchor_x.offset;trace->adjust_y=a.anchor_y.offset;",
     "            trace->adjust_x=a.anchor_x.offset;trace->adjust_y=a.anchor_y.offset;\n            trace->aim_time=a.aim_time;")

warp("        ? FreshHistory{frame,qpc_now(),target.fresh_size,submitted.yaw,submitted.pitch,cam.vfov,submitted.pan}",
     "        ? FreshHistory{frame,submitted.pan.time?submitted.pan.time:qpc_now(),target.fresh_size,submitted.yaw,submitted.pitch,cam.vfov,submitted.pan}")

# HUD-compatible anti-ringed 5-tap Catmull-Rom FGSubpixel.
warp("""    target.rotation_only = target.fresh.marker && g_settings.fg_subpixel &&
        !p.hud_used && !cam.direct && cam.orbit==0 && g_settings.debug_view==0;""",
     """    target.rotation_only = target.fresh.marker && g_settings.fg_subpixel &&
        !cam.direct && cam.orbit==0 && g_settings.debug_view==0;""")
warp("    write_srv(p.base+kBlitSrv+4,filter_candidate?f.bb_copy.Get():nullptr,typed_format(f.format));",
     "    write_srv(p.base+kBlitSrv+4,filter_candidate?in.hudless:nullptr,filter_candidate?typed_format(in.hudless->GetDesc().Format):typed_format(f.format));")
warp("        if (filter_candidate) barrier(L,f.bb_copy.Get(),kNpsr,kAllSrv);",
     "        if (filter_candidate) barrier(L,in.hudless,kNpsr,kAllSrv);")
warp("        if (filter_candidate) barrier(L,f.bb_copy.Get(),kAllSrv,kNpsr);",
     "        if (filter_candidate) barrier(L,in.hudless,kAllSrv,kNpsr);")

edit("shaders.h",
     '#define RS "RootConstants(num32BitConstants=8, b0), CBV(b1, flags = DATA_VOLATILE), DescriptorTable(SRV(t0, numDescriptors=5), visibility=SHADER_VISIBILITY_PIXEL)"',
     '#define RS "RootConstants(num32BitConstants=8, b0), CBV(b1, flags = DATA_VOLATILE), DescriptorTable(SRV(t0, numDescriptors=5), visibility=SHADER_VISIBILITY_PIXEL), StaticSampler(s0, filter = FILTER_MIN_MAG_MIP_LINEAR, addressU = TEXTURE_ADDRESS_CLAMP, addressV = TEXTURE_ADDRESS_CLAMP, addressW = TEXTURE_ADDRESS_CLAMP, visibility = SHADER_VISIBILITY_PIXEL)"')
edit("shaders.h",
     "Texture2D<float4> prior_or_scene : register(t4);",
     "Texture2D<float4> prior_or_scene : register(t4);\nSamplerState linear_clamp : register(s0);")
edit("shaders.h", """    // Reuse the exact submitted target-to-rendered matrix. Filter from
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
    }""", """    // Reuse the exact submitted target-to-rendered matrix. Filter from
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

# In-process foreground 1000+ Hz mouse capture via Windows GameInput v0 with automatic
# zero-jump fallback to reflex2warp_input.exe (bypasses Windows 11 125 Hz background raw-input throttle).
Path("src/gameinput_v0.h").write_text(insert("gameinput_v0.h"), encoding="utf-8")
Path("src/input_fusion.h").write_text(insert("input_fusion.h"), encoding="utf-8")

Path("src/input_client.h").write_text(r'''#pragma once
// Mouse input client: in-process foreground GameInput (native 1000+ Hz, bypasses Windows 11
// 125 Hz background RIDEV_INPUTSINK throttling) with automatic zero-jump fallback to the
// reflex2warp_input.exe helper process.
#include "common.h"
#include "gameinput_v0.h"
#include "input_fusion.h"
#include "input_shared.h"
#include <atomic>

namespace r2w {

class InputClient {
public:
    InputClient();
    // Starts in-process GameInput (if available) and reflex2warp_input.exe as fallback.
    bool start();
    void stop();
    // True when foreground GameInput is registered or the helper heartbeat is alive.
    bool alive();
    // Running sums of raw mouse counts (right/down positive), tear-free across X/Y.
    void read(int64_t& x, int64_t& y) const;
    int64_t events() const;
    int64_t last_event_qpc() const;
    const char* status() const { return status_buf_; }

    void set_prefer_foreground(bool prefer);
    int active_source() const { return active_src_.load(std::memory_order_relaxed); }
    double measured_hz() const;

private:
    bool start_gameinput();
    void maybe_sync_helper() const;
    void sync_helper() const;
    void publish_locked() const;
    void on_gi_reading(gi_v0::IReading* reading);
    static void CALLBACK gi_callback_thunk(uint64_t token, void* context, gi_v0::IReading* reading, bool has_overrun);

    bool started_ = false;
    HANDLE mapping_ = nullptr;
    InputShared* shared_ = nullptr;
    HANDLE process_ = nullptr;
    int64_t last_beat_ = -1, last_beat_qpc_ = 0;

    HMODULE gi_mod_ = nullptr;
    gi_v0::IGameInput* gi_ = nullptr;
    uint64_t gi_token_ = 0;
    std::atomic<bool> gi_stopping_{false};
    std::atomic<bool> prefer_fg_{true};
    mutable std::atomic<int> active_src_{0};
    mutable std::atomic<int64_t> last_helper_sync_qpc_{0};

    mutable SRWLOCK lock_ = SRWLOCK_INIT;
    mutable MouseDeviceTracker devices_{};
    mutable DualMouseState dual_{};

    mutable std::atomic<uint64_t> snap_seq_{0};
    mutable std::atomic<int64_t> snap_x_{0};
    mutable std::atomic<int64_t> snap_y_{0};
    mutable std::atomic<int64_t> snap_qpc_{0};
    mutable std::atomic<int64_t> snap_events_{0};

    const char* helper_err_ = "not started";
    char status_buf_[128]{};
};

extern InputClient g_input;

}  // namespace r2w
''', encoding="utf-8")

Path("src/input_client.cpp").write_text(r'''#include "input_client.h"
#include "camera.h"
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>

namespace r2w {

InputClient g_input;

namespace {

bool process_in_foreground() {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

}  // namespace

InputClient::InputClient() {
    std::snprintf(status_buf_, sizeof(status_buf_), "%s", "not started");
}

void InputClient::publish_locked() const {
    const uint64_t s = snap_seq_.load(std::memory_order_relaxed);
    snap_seq_.store(s + 1, std::memory_order_release);
    snap_x_.store(dual_.acc_x, std::memory_order_relaxed);
    snap_y_.store(dual_.acc_y, std::memory_order_relaxed);
    snap_qpc_.store(dual_.last_qpc, std::memory_order_relaxed);
    snap_events_.store(dual_.events, std::memory_order_relaxed);
    active_src_.store(static_cast<int>(dual_.active), std::memory_order_relaxed);
    snap_seq_.store(s + 2, std::memory_order_release);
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
    bool applied = false;
    AcquireSRWLockExclusive(&lock_);
    int64_t dx = 0, dy = 0;
    if (devices_.update(dev_key, ms.positionX, ms.positionY, dx, dy)) {
        const int64_t pkt_qpc = map_gameinput_timestamp_to_qpc(
            now_qpc, freq, gi_now, gi_ts, dual_.gi_last_qpc);
        const bool pref = prefer_fg_.load(std::memory_order_relaxed);
        applied = dual_.on_foreground_delta(dx, dy, pkt_qpc, freq, pref);
        if (applied) {
            out_x = dual_.acc_x;
            out_y = dual_.acc_y;
            out_qpc = dual_.last_qpc;
            publish_locked();
        } else {
            active_src_.store(static_cast<int>(dual_.active), std::memory_order_relaxed);
        }
    }
    ReleaseSRWLockExclusive(&lock_);

    if (applied && !gi_stopping_.load(std::memory_order_acquire)) {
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
        if (FAILED(hr) || !gi) continue;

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
            logf(Log::info, "mouse input: in-process foreground GameInput active (%s)", dll.ascii);
            return true;
        }
        gi->Release();
        logf(Log::warning, "mouse input: GameInput RegisterReadingCallback failed (0x%08lx)",
             static_cast<unsigned long>(hr));
    }
    logf(Log::info, "mouse input: GameInput unavailable, using reflex2warp_input.exe");
    return false;
}

bool InputClient::start() {
    if (started_) return (gi_ && gi_token_) || shared_ != nullptr;
    started_ = true;
    gi_stopping_.store(false, std::memory_order_release);

    const bool gi_ok = start_gameinput();
    AcquireSRWLockExclusive(&lock_);
    dual_.reset(gi_ok, prefer_fg_.load(std::memory_order_relaxed));
    publish_locked();
    ReleaseSRWLockExclusive(&lock_);

    bool helper_started = false;
    wchar_t name[64];
    swprintf(name, 64, kInputMappingFormat, static_cast<unsigned long>(GetCurrentProcessId()));
    mapping_ = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(InputShared), name);
    if (!mapping_) {
        helper_err_ = "could not create the shared memory block";
    } else {
        const bool existed = GetLastError() == ERROR_ALREADY_EXISTS;
        shared_ = static_cast<InputShared*>(MapViewOfFile(mapping_, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(InputShared)));
        if (!shared_) {
            helper_err_ = "could not map the shared memory block";
            CloseHandle(mapping_);
            mapping_ = nullptr;
        } else {
            if (!existed || shared_->magic != kInputMagic || shared_->version != kInputVersion) {
                ZeroMemory(shared_, sizeof(InputShared));
                shared_->version = kInputVersion;
                shared_->magic = kInputMagic;
            }
            shared_->quit = 0;

            if (existed && shared_->helper_pid) {
                HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(shared_->helper_pid));
                if (p && WaitForSingleObject(p, 0) == WAIT_TIMEOUT) {
                    process_ = p;
                    helper_err_ = "running";
                    helper_started = true;
                    logf(Log::info, "mouse helper already running (pid %d)", shared_->helper_pid);
                } else if (p) {
                    CloseHandle(p);
                }
            }

            if (!helper_started) {
                const HMODULE self = self_module();
                const std::wstring folders[] = {module_folder(self), listed_module_folder(self), module_folder(nullptr)};
                std::wstring exe, searched;
                for (const std::wstring& folder : folders) {
                    if (folder.empty()) continue;
                    const std::wstring candidate = folder + L"reflex2warp_input.exe";
                    if (GetFileAttributesW(candidate.c_str()) != INVALID_FILE_ATTRIBUTES) {
                        exe = candidate;
                        break;
                    }
                    if (searched.find(folder) == std::wstring::npos)
                        searched += (searched.empty() ? L"" : L", ") + folder;
                }
                if (exe.empty()) {
                    helper_err_ = "reflex2warp_input.exe is missing (put it next to reflex2warp.addon64)";
                    if (gi_ok)
                        logf(Log::info, "mouse helper not found; using in-process GameInput foreground only");
                    else
                        logf(Log::error, "%s; looked in %s", helper_err_, utf8(searched).c_str());
                } else {
                    std::wstring cmd = L"\"" + exe + L"\" " + std::to_wstring(GetCurrentProcessId());
                    STARTUPINFOW si{};
                    si.cb = sizeof(si);
                    PROCESS_INFORMATION pi{};
                    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
                        const DWORD error = GetLastError();
                        helper_err_ = "could not start reflex2warp_input.exe";
                        logf(gi_ok ? Log::warning : Log::error, "CreateProcess(%s) failed: %lu", utf8(exe).c_str(), error);
                    } else {
                        CloseHandle(pi.hThread);
                        process_ = pi.hProcess;
                        helper_err_ = "starting";
                        helper_started = true;
                        logf(Log::info, "mouse helper started (pid %lu): %s", pi.dwProcessId, utf8(exe).c_str());
                    }
                }
            }
        }
    }

    if (shared_) sync_helper();
    alive();
    return gi_ok || helper_started;
}

void InputClient::stop() {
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

    if (shared_) shared_->quit = 1;
    if (process_) {
        CloseHandle(process_);
        process_ = nullptr;
    }
    if (shared_) {
        UnmapViewOfFile(shared_);
        shared_ = nullptr;
    }
    if (mapping_) {
        CloseHandle(mapping_);
        mapping_ = nullptr;
    }
    started_ = false;
    helper_err_ = "stopped";
    std::snprintf(status_buf_, sizeof(status_buf_), "%s", "stopped");
}

void InputClient::set_prefer_foreground(bool prefer) {
    prefer_fg_.store(prefer, std::memory_order_relaxed);
    if (started_) sync_helper();
}

void InputClient::maybe_sync_helper() const {
    if (!shared_) return;
    const bool using_gi = active_src_.load(std::memory_order_relaxed) == static_cast<int>(InputSource::GameInput);
    const bool pref_fg = prefer_fg_.load(std::memory_order_relaxed);
    if (!using_gi || !pref_fg) {
        sync_helper();
        return;
    }
    const int64_t now = qpc_now();
    const int64_t prev = last_helper_sync_qpc_.load(std::memory_order_relaxed);
    if (now - prev >= qpc_freq() / 50) sync_helper();
}

void InputClient::sync_helper() const {
    if (!shared_) return;
    const int64_t hx = shared_->acc_x;
    const int64_t hy = shared_->acc_y;
    const int64_t hq = shared_->last_qpc;
    const int64_t now = qpc_now();
    const int64_t freq = qpc_freq();
    const bool pref = prefer_fg_.load(std::memory_order_relaxed);
    const bool fg = process_in_foreground();
    last_helper_sync_qpc_.store(now, std::memory_order_relaxed);

    AcquireSRWLockExclusive(&lock_);
    const InputSource prev_src = dual_.active;
    const bool advanced = dual_.on_helper_snapshot(hx, hy, hq, now, freq, pref, fg);
    if (advanced || dual_.active != prev_src) publish_locked();
    ReleaseSRWLockExclusive(&lock_);
}

void InputClient::read(int64_t& x, int64_t& y) const {
    maybe_sync_helper();
    for (;;) {
        const uint64_t s0 = snap_seq_.load(std::memory_order_acquire);
        if (s0 & 1ULL) continue;
        const int64_t rx = snap_x_.load(std::memory_order_relaxed);
        const int64_t ry = snap_y_.load(std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_acquire);
        if (snap_seq_.load(std::memory_order_relaxed) == s0) {
            x = rx;
            y = ry;
            return;
        }
    }
}

int64_t InputClient::events() const {
    maybe_sync_helper();
    return snap_events_.load(std::memory_order_acquire);
}

int64_t InputClient::last_event_qpc() const {
    maybe_sync_helper();
    return snap_qpc_.load(std::memory_order_acquire);
}

double InputClient::measured_hz() const {
    AcquireSRWLockShared(&lock_);
    const double hz = dual_.active_hz(qpc_freq());
    ReleaseSRWLockShared(&lock_);
    return hz;
}

bool InputClient::alive() {
    if (shared_) sync_helper();

    bool helper_ok = false;
    if (shared_) {
        const int64_t beat = shared_->heartbeat, now = qpc_now();
        if (beat != last_beat_) {
            last_beat_ = beat;
            last_beat_qpc_ = now;
        }
        helper_ok = beat > 0 && qpc_ms(now - last_beat_qpc_) < 1000.0;
        if (helper_ok) helper_err_ = "running";
        else if (process_ && WaitForSingleObject(process_, 0) == WAIT_OBJECT_0)
            helper_err_ = "the helper exited (blocked by security software?)";
        else if (process_)
            helper_err_ = "waiting for the helper";
    }

    const bool gi_ok = gi_ != nullptr && gi_token_ != 0;
    const bool pref = prefer_fg_.load(std::memory_order_relaxed);
    const InputSource src = static_cast<InputSource>(active_src_.load(std::memory_order_relaxed));
    const double hz = measured_hz();

    if (src == InputSource::GameInput && gi_ok) {
        if (hz >= 10.0)
            std::snprintf(status_buf_, sizeof(status_buf_), "GameInput foreground (~%.0f Hz)", hz);
        else
            std::snprintf(status_buf_, sizeof(status_buf_), "GameInput foreground (active)");
    } else if (helper_ok) {
        if (hz >= 10.0) {
            if (gi_ok && !pref)
                std::snprintf(status_buf_, sizeof(status_buf_), "helper (foreground off, ~%.0f Hz)", hz);
            else if (gi_ok)
                std::snprintf(status_buf_, sizeof(status_buf_), "helper fallback (~%.0f Hz)", hz);
            else
                std::snprintf(status_buf_, sizeof(status_buf_), "helper (~%.0f Hz)", hz);
        } else {
            std::snprintf(status_buf_, sizeof(status_buf_), "%s", gi_ok && !pref ? "helper (foreground off)" : "helper running");
        }
    } else {
        std::snprintf(status_buf_, sizeof(status_buf_), "%s", helper_err_);
    }

    return gi_ok || helper_ok;
}

}  // namespace r2w
''', encoding="utf-8")

edit("main.cpp",
     '    if (!g_input.start()) logf(Log::warning, "mouse helper: %s", g_input.status());',
     '    g_input.set_prefer_foreground(g_settings.fg_foreground_mouse);\n    if (!g_input.start()) logf(Log::warning, "mouse input: %s", g_input.status());')
edit("main.cpp",
     '        yes_no("Mouse helper:", g_input.alive(), g_input.status(), g_input.status());',
     '        const bool input_ok = g_input.alive();\n        yes_no("Mouse input:", input_ok, g_input.status(), g_input.status());')


