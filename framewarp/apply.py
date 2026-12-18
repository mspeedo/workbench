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

# Keep each captured picture's marker and angular offset immutable. The
# presenter must never look up the capture thread's current FG group.
warp("    GameTarget refresh;","""    FreshMouse display_ref;
    bool display_generated = false;
    GameTarget refresh;""")
warp("struct PSlot {","struct PSlot {\n    BenchSlot bench;")
warp("std::atomic<uint64_t> g_pres_presented{0};","""std::atomic<uint64_t> g_pres_presented{0};
std::atomic<bool> g_pres_fresh{false};""")
warp("        st.movement_warped = cam.refresh.move;", """        st.movement_warped = cam.refresh.move;
        cam.display_generated = p.generated;
        if (cam.refresh.lead>0 && cam.refresh.follow && g_settings.fg_fresh_mouse &&
            g_settings.use_markers && !cam.direct && cam.extra_yaw==0 && p.cam_match==2 &&
            p.cam.has_index && p.cam.index==p.present_index) {
            FreshMouse ref;
            const auto& end=g_fg.current.base;
            camera::Motion motion;
            camera::MotionOptions options;
            options.in_game=true;
            options.orbit=cam.orbit;
            if (end.ok && !end.ngx && cam.base.t<=end.t &&
                hooks::frame_ref(p.present_index,ref.x,ref.y,ref.marker) &&
                fresh_marker_valid(ref.marker,end.t,qpc_now(),qpc_freq()) &&
                camera::motion_at(end.t,cam.base,false,motion,options) &&
                motion.sampled && motion.known==end.t) {
                ref.to_marker_yaw=motion.yaw;
                ref.to_marker_pitch=motion.pitch;
                cam.display_ref=ref;
            }
        }""")
warp("void presenter_loop(Overlay& overlay, HANDLE timer) {","""// The normal presenter view provides translation and a safe fallback.
// Never cache this rotation in GroupRefresh, including on repeated pictures.
static View display_mouse_view(const CamParams& c, View v, bool probe) {
    if (!v.valid || !c.display_ref.marker || !g_settings.fg_fresh_mouse ||
        !g_settings.follow_game_camera || !g_settings.use_markers) return v;
    const auto now=qpc_now();
    if (!probe && (camera::follows_mouse()!=1 ||
        (g_settings.sens_auto && !camera::measured().yaw_ok) ||
        !(mouse_in_use(now) || recent_fine_motion(g_input.last_event_qpc(),now,qpc_freq())))) return v;
    int64_t x,y;
    g_input.read(x,y);
    float yaw,pitch;
    if (!fresh_rotation(c.display_ref,qpc_now(),qpc_freq(),x,y,c.yaw_per_count,c.pitch_per_count,yaw,pitch)) return v;
    View live=v;
    add_orbit(c,v.yaw,v.pitch,yaw,pitch,live.eye);
    live.yaw=yaw;
    live.pitch=pitch;
    live.sampled=false;
    live.fresh=true;
    live=limit_game_view(c,live,true);
    return live.valid ? live : v;
}

void presenter_loop(Overlay& overlay, HANDLE timer) {""")
warp("        // The slot's last frame: when the GPU started its work, and for how long it ran.","""        bench_collect(ps.bench);
        // The slot's last frame: when the GPU started its work, and for how long it ran.""")
warp("        const UINT base = kPresBase + UINT(pi) * kPSlotDescriptors;", """        const auto record_start=qpc_now();
        const bool observed=g_settings.presenter_probe && bench_start(ps.bench,g_pres.queue.Get(),L,back,sequence,shown.cam.display_generated);
        const bool probe=observed && ps.bench.mode==1;
        const UINT base = kPresBase + UINT(pi) * kPSlotDescriptors;""")
warp("        if (fixed_refresh) fixed_view = presenter_view(due, shown.cam, &group_refresh);","""        if (fixed_refresh) fixed_view = presenter_view(due, shown.cam, &group_refresh);
        const View base_view=fixed_view;
        if (shown.cam.display_ref.marker) fixed_view=display_mouse_view(shown.cam,base_view,probe);""")
warp("        if (FAILED(L->Close())) {\n            error(\"could not close the command list\", 1000.0);", """        if (observed) {
            L->EndQuery(ps.bench.heap.Get(),D3D12_QUERY_TYPE_TIMESTAMP,1);
            L->ResolveQueryData(ps.bench.heap.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0,2,ps.bench.times.Get(),0);
        }
        if (FAILED(L->Close())) {
            error("could not close the command list", 1000.0);""")
warp("""        else if (fixed_refresh)
            write_matrix_view(ps.matrix_ptr, shown.cam, fixed_view);""","""        else if (fixed_refresh) {
            // Fixed cameras were already bound above. Matrix routes can
            // take one last sample immediately before queue submission.
            if (shown.cam.display_ref.marker) fixed_view=display_mouse_view(shown.cam,base_view,probe);
            write_matrix_view(ps.matrix_ptr, shown.cam, fixed_view);
        }""")
warp("        last_present = qpc_now();","""        last_present = qpc_now();
        g_pres_fresh.store(fixed_view.fresh);
        if (fixed_view.fresh) g_turn_source.store(3,std::memory_order_relaxed);
        if (observed) {
            auto& b=ps.bench;
            b.pending=true;
            b.ok=fixed_view.valid;
            b.stamp=qpc_ms(ps.submitted);
            b.cpu=qpc_ms(ps.submitted-record_start);
            b.yaw=fixed_view.yaw*57.295779513;
            b.lead=0;
            b.comparable=false;
            // Presenter-only diagnostic in otherwise unused error column.
            b.error=fixed_view.fresh?1.:0.;
        }""")
warp("    for (PSlot& s : g_pres.slots) {\n        s.active = false;", """    g_pres_fresh.store(false);
    for (PSlot& s : g_pres.slots) {
        s.bench=BenchSlot{};
        s.active = false;""")
warp("    st.turns = st.overlay_mode ? g_own_turns : g_game_turns;", """    if (st.overlay_mode) st.fresh_mouse_used=st.overlay_shown && g_pres_fresh.load();
    st.turns = st.overlay_mode ? g_own_turns : g_game_turns;""")
edit("settings.h","    bool fg_fresh_mouse = false;", """    bool fg_fresh_mouse = false;
    bool presenter_probe = false; // instrumented host only, never persisted""")
edit("settings.cpp","#include <cstdlib>","#include <cstdlib>\n#include <cwchar>")
edit("settings.cpp","        g_settings.present_mode=0;", """        const wchar_t* args=GetCommandLineW();
        const bool probe=on && std::wcsstr(args,L"--camera warp-mouse") &&
            std::wcsstr(args,L"--framegen ") && !std::wcsstr(args,L"--framegen 1");
        g_settings.presenter_probe=probe;
        g_settings.present_mode=probe?1:0;
        if (probe) {
            g_settings.fg_fresh_mouse=true;
            g_settings.use_markers=true;
            g_settings.clean_warp=0;
            g_settings.present_fps_cap=0;
        }""")
edit("main.cpp","        if (!s.present_mode && s.fg_support) {","""        if (s.present_mode && s.fg_support) {
            changed(ImGui::Checkbox("Fresh mouse sampling (FG)", &s.fg_fresh_mouse));
            if (s.fg_fresh_mouse) {
                ImGui::TextWrapped("Samples on every presenter refresh. Pan pacing and mouse smoothing are bypassed. Latency reduction still controls the fallback view.");
                ImGui::TextDisabled("%s",st.fresh_mouse_used ? "Fresh input active on last refresh" :
                    "Waiting for motion, matched camera, Reflex markers and calibration");
            }
        }
        if (!s.present_mode && s.fg_support) {""")

# A compositor waitable may signal as soon as the queue is drained, even
# many times per refresh. Never infer refresh rate from those short gaps.
warp("void presenter_loop(Overlay& overlay, HANDLE timer) {","""static int64_t monitor_interval(HWND hwnd) {
    MONITORINFOEXW info{};
    info.cbSize=sizeof(info);
    DEVMODEW mode{};
    mode.dmSize=sizeof(mode);
    if (GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),
                        reinterpret_cast<MONITORINFO*>(&info)) &&
        EnumDisplaySettingsW(info.szDevice,ENUM_CURRENT_SETTINGS,&mode) &&
        mode.dmDisplayFrequency>=24 && mode.dmDisplayFrequency<=1000)
        return qpc_freq()/int64_t(mode.dmDisplayFrequency);
    return refresh_period(0);
}

void presenter_loop(Overlay& overlay, HANDLE timer) {
    RefreshClock clock_fg;
    int64_t mode_period=0,mode_checked=0;""")
warp("""        if (cap > 0 && last_present) sleep_until(last_present + qpc_freq() / std::max(cap, 1), timer);""","""        const bool pace_fg=g_settings.fg_fresh_mouse && g_settings.fg_support &&
            ms_since(hooks::g_info.fg_qpc.load())<1000.;
        if (pace_fg) {
            const auto tick=qpc_now();
            if (!mode_period || tick-mode_checked>=qpc_freq()) {
                mode_period=monitor_interval(hwnd);
                mode_checked=tick;
            }
            const auto cadence=cap>0 ? std::max<int64_t>(mode_period,qpc_freq()/cap) : mode_period;
            sleep_until(clock_fg.deadline(tick,cadence),timer);
        } else {
            clock_fg={};
            if (cap>0 && last_present) sleep_until(last_present+qpc_freq()/std::max(cap,1),timer);
        }""")
warp("        int64_t interval = period;","        int64_t interval = pace_fg ? mode_period : period;")
