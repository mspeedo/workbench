# Applied last to the pinned upstream tree.
Path("src/hybrid.h").write_text(insert("hybrid.h"),encoding="utf-8")
warp('#include "fresh_mouse.h"', '#include "fresh_mouse.h"\n#include "hybrid.h"')
edit("settings.h","// 1: own presentation in an overlay,", "// 2: hybrid, 1: own presentation in an overlay,")
edit("main.cpp",'''        const char* modes[] = {"In the game's frames (game frame rate)", "Own presentation (display refresh rate)"};
        int mode = s.present_mode != 0 ? 1 : 0;
        if (ImGui::Combo("Presentation", &mode, modes, 2, -1)) {''','''        const char* modes[] = {"In the game's frames (game frame rate)", "Own presentation (display refresh rate)", "Hybrid 360 V2 (experimental)"};
        int mode = s.present_mode==2 ? 2 : (s.present_mode ? 1 : 0);
        if (ImGui::Combo("Presentation", &mode, modes, 3, -1)) {''')
edit("main.cpp",'''        if (st.fg_on) {
            ImGui::PushStyleColor(ImGuiCol_Text, s.present_mode ?''','''        if (s.present_mode==2) {
            ImGui::TextWrapped("Hybrid V2 spreads first-person camera motion across refreshes. Fresh mouse adds a limited lead. The slider affects fallback motion. Cyberpunk native HUD, marker and sight fixes require in-game presentation.");
            if (!st.fg_on) ImGui::TextDisabled("Waiting for Frame Generation. Using ordinary presentation.");
            if (ImGui::Button("Configure hybrid test")) {
                s.enabled=true;
                s.fg_support=s.fg_fresh_mouse=s.use_markers=s.follow_game_camera=true;
                s.present_fps_cap=0;
                s.present_queued_frames=1;
                s.latency_reduction=0.f;
                s.hud_enable=s.hud_streamline=true;
                changed(true);
            }
            ImGui::SetItemTooltip("Use display refresh, one queued frame, 0%% base prediction, FG support, Reflex markers, camera following, fresh mouse and generic Streamline HUD.");
            changed(ImGui::Checkbox("Fresh mouse per refresh", &s.fg_fresh_mouse));
            const int state=g_warp.hybrid_capture(false);
            if (state!=1 && state!=2 && ImGui::Button("Record 20s presenter trace in 4s"))g_warp.hybrid_capture(true);
            if(state==1) ImGui::TextDisabled("Close the panel. Waiting to start...");
            if(state==2) ImGui::TextDisabled("Recording presenter submissions...");
            if(state==3) ImGui::TextDisabled("Presenter trace saved. See ReShade.log.");
            if(state==4) ImGui::TextDisabled("Presenter trace failed or no frames were presented.");
        } else if (st.fg_on) {
            ImGui::PushStyleColor(ImGuiCol_Text, s.present_mode ?''')
edit("main.cpp","            else if (st.fg_on)\n                ImGui::TextWrapped(\"At 0%% each new picture",'''            else if (s.present_mode==2 && st.fg_on)
                ImGui::TextWrapped("Start at 0%%. Hybrid V2 uses automatic rotation timing.");
            else if (st.fg_on)
                ImGui::TextWrapped("At 0%% each new picture''')
cp_after("warp.h","    int capture_state() const;", "    int hybrid_capture(bool start) const;")
cp_after("warp.cpp","int Warp::capture_state() const { return trace_state.load(); }","""int Warp::hybrid_capture(bool start) const {
    if(start) hybrid_state.store(1);
    return hybrid_state.load();
}""")
cp_after("warp.cpp","struct CamParams {","""    FreshMouse hybrid;
    bool hybridPose=false;
    uint32_t sourceToken=0,sourcePlace=0,sourceSize=0;""")
# Reuse the in-game path's exact Reflex timestamp and interpolated pose checks.
code=Path("src/warp.cpp").read_text(encoding="utf-8")
start=code.index("        if (g_settings.fg_fresh_mouse && target.follow")
end=code.index("                camera::Motion group_motion;",start)
reference=code[start:end].replace("target.follow","cam.refresh.follow").replace(
    "(!observe || bench.mode == 1) &&","cam.orbit==0.f && !cam.missing_subject_depth &&")
cp_after("warp.cpp","    const bool keep_picture = protect_unmasked_picture(p, cam);",'''    if(g_settings.present_mode==2 && cam.grouped) {
        cam.sourceToken=p.present_index;
        cam.sourcePlace=g_fg.cadence.place;
        cam.sourceSize=g_fg.cadence.size;
    }''')
# Accept an extra endpoint only with a matched, continuous camera pair.
warp("const CamParams& c, GameTarget& target) {","const CamParams& c, GameTarget& target, bool endpoint=false) {")
warp("cadence.place >= cadence.size) return skip(misses.cadence);",
     "(cadence.place >= cadence.size && !endpoint)) return skip(misses.cadence);")
warp("if (!game_target(p, cam, cam.refresh)) {","""const bool endpoint=g_settings.present_mode==2 && g_fg.cadence.place==g_fg.cadence.size &&
            g_fg.current_ok && cam.base.ok && cam.base.t==g_fg.current.base.t &&
            g_settings.follow_game_camera && !cam.direct && !cam.base.ngx &&
            p.cam_match==2 && p.cam.has_index && p.cam.index==p.present_index;
        if (!game_target(p, cam, cam.refresh, endpoint)) {""")
reference="""        cam.hybridPose=g_settings.present_mode==2 && cam.refresh.lead>0 && cam.refresh.follow &&
            !cam.direct && !cam.base.ngx && cam.extra_yaw==0 && cam.orbit==0 && !cam.missing_subject_depth &&
            p.cam_match==2 && p.cam.has_index && p.cam.index==p.present_index;
"""+reference.replace("if (g_settings.fg_fresh_mouse", "if (cam.hybridPose && g_settings.fg_fresh_mouse")
edit("camera.h","    bool smooth_picture = false;", "    bool smooth_picture = false;\n    bool hybrid = false;")
edit("camera.cpp","    if (in_game || base.ngx) {\n        // Even a later camera", """    if (options.hybrid) {
        const auto lo=std::min(qpc,base.t), hi=std::max(qpc,base.t);
        if(s[0].t>lo || s[n-1].t<base.t || qpc-s[n-1].t>qpc_freq()*12/1000)return false;
        for(int i=1;i<n && s[i-1].t<hi;++i)
            if(s[i].t>lo && (s[i].t-s[i-1].t>qpc_freq()/10 || cut(i)))return false;
        if(qpc>s[n-1].t && (n<2 || cut(n-1) || s[n-1].t-s[n-2].t>qpc_freq()/10))return false;
    }
    if (in_game || base.ngx) {
        // Even a later camera""")
cp_after("warp.cpp","    const auto hide_presenter = [&](const char* reason) {","        timeline={};")
cp_after("warp.cpp","                current_gen = g_pub.generation;","                timeline={};")
cp_after("warp.cpp","        st.movement_warped = cam.refresh.move;",reference+'''                cam.hybrid=ref;
            }
        }''')
warp("void presenter_loop(Overlay& overlay, HANDLE timer) {",insert("hybrid_trace.inc")+"""
void presenter_loop(Overlay& overlay, HANDLE timer) {
    HybridTrace trace;
    HybridClock timeline;""")
cp_after("warp.cpp","        ++sequence;\n        overlay.pump();","        trace.tick();")
cp_after("warp.cpp","                    works.add(double(t[1] - t[0]) * 1000.0 / double(g_pres.ts_freq));","""                    trace.gpu(pi,ps.submitted,start,double(t[1]-t[0])*1000.0/double(g_pres.ts_freq));""")
warp("        in.route = select_route(shown.cam, h, sequence,", """        // Grouped sources keep their fixed translation and camera fallback.
        // Only rotation is replaced, just before submission on the live path.
        camera::Motion motion;
        camera::MotionOptions options;
        options.hybrid=true;
        const bool hybrid = g_settings.present_mode==2 && shown.cam.hybridPose && shown.cam.grouped &&
            !cp_engine::is_driving() && !cp_engine::is_camera_animated() && camera::follows_mouse()==1 &&
            timeline.advance(aim_now,shown.cam.base.t,qpc_freq(),shown.cam.vfov) &&
            camera::motion_at(timeline.aim,shown.cam.base,true,motion,options);
        if(!hybrid)timeline={};
        in.route = hybrid ? WarpRoute::live : select_route(shown.cam, h, sequence,""")
warp("""        else if (fixed_refresh)
            write_matrix_view(ps.matrix_ptr, shown.cam, fixed_view);""","""        else if (fixed_refresh) {
            if (hybrid) {
                int64_t x=0,y=0;
                const auto& c=shown.cam;
                const bool mouse=g_settings.fg_fresh_mouse && c.hybrid.marker;
                const int64_t packet=mouse?g_input.read(x,y):0;
                const int64_t now=qpc_now();
                float rawX=0,rawY=0;
                const bool fresh=mouse && fresh_rotation(c.hybrid,now,qpc_freq(),x,y,
                    c.yaw_per_count,c.pitch_per_count,rawX,rawY);
                if (timeline.compose(c.aspect,c.max_angle,g_settings.edge_blur>.01f,c.bars_cover_yaw,
                                     fresh,rawX,rawY,motion.yaw,motion.pitch)) {
                    fixed_view.valid=true;
                    fixed_view.yaw=motion.yaw;
                    fixed_view.pitch=motion.pitch;
                    fixed_view.fresh=fresh;
                    fixed_view.sampled=motion.sampled;
                    fixed_view.pan.aim_time=timeline.aim;
                    fixed_view.pan.bias_x=timeline.bx;
                    fixed_view.pan.bias_y=timeline.by;
                    fixed_view.pan.time=now;
                    fixed_view.pan.marker=packet;
                    fixed_view.pan.x=x-c.hybrid.x;
                    fixed_view.pan.y=y-c.hybrid.y;
                }
            }
            write_matrix_view(ps.matrix_ptr, shown.cam, fixed_view);
        }""")
warp("        last_present = qpc_now();\n        if (shown_prev) {","""        last_present = qpc_now();
        trace.record(pi,shown_seq,stay_now,shown,fixed_view,ps.submitted,last_present,due,cfg.latency);
        if (shown_prev) {""")
