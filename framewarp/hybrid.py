# Applied last to the pinned upstream tree.
Path("src/hybrid.h").write_text(insert("hybrid.h"),encoding="utf-8")
warp('#include "fresh_mouse.h"', '#include "fresh_mouse.h"\n#include "hybrid.h"')
edit("settings.h","// 1: own presentation in an overlay,", "// 2: hybrid, 1: own presentation in an overlay,")
edit("main.cpp",'''        const char* modes[] = {"In the game's frames (game frame rate)", "Own presentation (display refresh rate)"};
        int mode = s.present_mode != 0 ? 1 : 0;
        if (ImGui::Combo("Presentation", &mode, modes, 2, -1)) {''','''        const char* modes[] = {"In the game's frames (game frame rate)", "Own presentation (display refresh rate)", "Hybrid 360 (experimental)"};
        int mode = s.present_mode==2 ? 2 : (s.present_mode ? 1 : 0);
        if (ImGui::Combo("Presentation", &mode, modes, 3, -1)) {''')
edit("main.cpp",'''        if (st.fg_on) {
            ImGui::PushStyleColor(ImGuiCol_Text, s.present_mode ?''','''        if (s.present_mode==2) {
            ImGui::TextWrapped("Hybrid 360 uses display refresh and fresh first-person mouse rotation with FG. The latency slider controls underlying camera motion. Cyberpunk native HUD, marker and sight fixes require in-game presentation.");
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
                ImGui::TextWrapped("Start at 0%%. Live rotation uses the latest input at every eligible refresh.");
            else if (st.fg_on)
                ImGui::TextWrapped("At 0%% each new picture''')
cp_after("warp.h","    int capture_state() const;", "    int hybrid_capture(bool start) const;")
cp_after("warp.cpp","int Warp::capture_state() const { return trace_state.load(); }","""int Warp::hybrid_capture(bool start) const {
    if(start) hybrid_state.store(1);
    return hybrid_state.load();
}""")
cp_after("warp.cpp","struct CamParams {","""    FreshMouse hybrid;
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
reference=reference.replace('if (g_settings.fg_fresh_mouse','if (g_settings.present_mode==2 && cam.refresh.lead>0 && g_settings.fg_fresh_mouse')
cp_after("warp.cpp","        st.movement_warped = cam.refresh.move;",reference+'''                cam.hybrid=ref;
            }
        }''')
warp("void presenter_loop(Overlay& overlay, HANDLE timer) {",insert("hybrid_trace.inc")+"""
void presenter_loop(Overlay& overlay, HANDLE timer) {
    HybridTrace trace;""")
cp_after("warp.cpp","        ++sequence;\n        overlay.pump();","        trace.tick();")
cp_after("warp.cpp","                    works.add(double(t[1] - t[0]) * 1000.0 / double(g_pres.ts_freq));","""                    trace.gpu(pi,ps.submitted,start,double(t[1]-t[0])*1000.0/double(g_pres.ts_freq));""")
warp("        in.route = select_route(shown.cam, h, sequence,", """        // Grouped sources keep their fixed translation and camera fallback.
        // Only rotation is replaced, just before submission on the live path.
        const bool hybrid = g_settings.present_mode==2 && g_settings.fg_fresh_mouse &&
            shown.cam.grouped && fixed_view.valid && shown.cam.hybrid.marker &&
            fresh_marker_valid(shown.cam.hybrid.marker,shown.cam.hybrid.marker,aim_now,qpc_freq()) &&
            !cp_engine::is_driving() && !cp_engine::is_camera_animated() && camera::follows_mouse()==1;
        in.route = hybrid ? WarpRoute::live : select_route(shown.cam, h, sequence,""")
warp("""        else if (fixed_refresh)
            write_matrix_view(ps.matrix_ptr, shown.cam, fixed_view);""","""        else if (fixed_refresh) {
            if (hybrid) {
                int64_t x=0,y=0;
                const int64_t packet=g_input.read(x,y);
                const int64_t now=qpc_now();
                const auto& c=shown.cam;
                if (hybrid_rotation(c.hybrid,now,qpc_freq(),x,y,c.yaw_per_count,c.pitch_per_count,
                                    c.vfov,c.aspect,c.max_angle,g_settings.edge_blur>.01f,c.bars_cover_yaw,
                                    fixed_view.yaw,fixed_view.pitch)) {
                    fixed_view.fresh=true;
                    fixed_view.sampled=false;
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
