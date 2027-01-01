    if (ImGui::CollapsingHeader("Game-specific", 0)) {
        using namespace features;
        ImGui::Indent(ImGui::GetTreeNodeToLabelSpacing());
        const auto in_game = [&] (Availability a) {
            return a.require(!s.present_mode, "Select In the game's frames.");
        };
        const auto with_fg = [&] (Availability a) {
            return in_game(a).require(s.fg_support, "Enable warping with DLSS Frame Generation under Advanced.");
        };
        const auto camera = [&] (Availability a) {
            return a.require(s.use_markers,"Enable Reflex markers under Advanced > Camera.")
                    .require(s.follow_game_camera,"Enable camera following under Advanced > Camera.");
        };
        const auto sights = [&] (Availability parent, bool cp) {
            if (parent.blocked()) return parent;
            fw_live::Lease engine;
            const auto& rules=fw_live::rules(engine,cp ? FW_CYBERPUNK : FW_STALKER);
            bool configured=false;
            if (cp) {
                for (auto hash : rules.optics) configured |= hash!=0;
            } else configured=rules.blend_mask!=0;
            return reticle(parent, cp ? cp_sight::installed : s2_reticle::installed, configured,
                           cp ? s.cp_reticle : s.s2_reticle,
                           (cp ? cp_sight::seen_candidate : s2_reticle::seen_candidate).load(std::memory_order_relaxed),
                           fw_live::shader_status.load(std::memory_order_relaxed));
        };
        const auto inactive = [](const char* label, bool& value) {
            // Let users clear a stale master imported from a different game.
            ImGui::BeginDisabled(!value);
            changed(ImGui::Checkbox(label,&value));
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::TextDisabled("(different game)");
        };
        if (!s.enabled) ImGui::TextDisabled("Frame Warp paused (F8). Preferences remain saved.");
        if (cp_engine::is_cyberpunk()) {
            const bool show=branch("##cyberpunk");
            changed(ImGui::Checkbox("Cyberpunk 2077 enhancements",&s.cp_hud));
            if (show) {
                ImGui::Indent();
                static int64_t cp_preset_qpc = 0;
                if (ImGui::Button("Apply recommended Cyberpunk 2077 settings")) {
                    s.enabled = true;
                    s.present_mode = 0;
                    s.fg_support = true;
                    s.fg_advance_percent = 100;
                    s.fg_max_ms = 0;
                    s.fg_fresh_mouse = true;
                    s.fg_aim_clock = true;
                    s.fg_smoothing_ms = 5;
                    s.fg_burst_pace = true;
                    s.fg_subpixel = true;
                    s.clean_warp = 1;
                    s.cp_hud = true;
                    s.cp_reticle = true;
                    s.cp_hud_fix = true;
                    s.cp_hud_nits = 300;
                    s.cp_reticle_nits = 300;
                    s.cp_draw_ahead = 1.00f;
                    s.cp_braking = true;
                    s.cp_gun_still = true;
                    s.cp_native_look = true;
                    s.cp_pause_driving = true;
                    s.cp_weapon_bounds = true;
                    s.edge_blur = 1.0f;
                    s.side_bars = 0;
                    s.near_exclude = 1.50f;
                    s.near_exclude_dilate = 8;
                    s.sens_auto = true;
                    s.follow_game_camera = true;
                    s.warp_movement = true;
                    s.warp_movement_third_person = false;
                    s.protect_character = false;
                    s.auto_fov = true;
                    s.max_angle = 20.0f;
                    s.use_depth = true;
                    s.pivot_mode = 1;
                    s.use_markers = true;
                    // Overridden by Cyberpunk 2077 enhancements in HDR10 + FG; set OFF to avoid generic overhead.
                    s.hud_enable = false;
                    s.hud_streamline = false;
                    s.hud_patterns = false;
                    s.hud_threshold = 0.03f;
                    s.hud_dilate = 1;
                    s.hud_max_coverage = 0.40f;
                    s.weapon_mask = false;
                    s.skip_when_cursor = true;
                    s.skip_when_camera_still = false;
                    s.skip_when_no_dlss = false;
                    s.debug_view = 0;
                    s.test_yaw = 0.0f;
                    save_settings();
                    g_settings_dirty = false;
                    cp_preset_qpc = qpc_now();
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", "Applies Cyberpunk 2077 HDR10 + MFG settings with Draw Ahead 100%, fresh mouse sampling on and Mouse smoothing on (5 ms maximum delay). Disables overridden generic HUD/weapon options and saves Reflex2Warp.ini immediately.");
                if (cp_preset_qpc && ms_since(cp_preset_qpc) < 8000.0) {
                    ImGui::TextColored(kGood, "Recommended Cyberpunk 2077 settings applied and saved.");
                }
                const auto group=Availability{}.child(s.cp_hud,"Enable Cyberpunk 2077 enhancements.");
                const auto cs=cp_engine::status();
                const auto hook=[&] (bool ok, const char* why) {
                    return native_hook(group,cs.native_build,cs.hooks_checked,ok,why);
                };
                if (s.cp_hud && !cs.native_build)
                    ImGui::TextWrapped("Unverified game build. Native hooks are off. HUD separation and reticle matching remain independent.");
                auto ahead=hook(cs.frame_cam_hooked,"Frame camera hook unavailable for this build.");
                if (!ahead.blocked() && !cs.native_cam_ready)
                    ahead={Kind::Fallback,"Camera mode tracking unavailable. Assuming first person."};
                bool draw=s.cp_draw_ahead>=0.005f;
                const bool show_draw=branch("##cp_draw");
                if (toggle("Draw Ahead##CP",draw,ahead,"Render the world ahead of the last mouse position to reduce exposed edges.")) {
                    s.cp_draw_ahead=draw ? 1.f : 0.f;
                    changed(true);
                }
                if (show_draw) {
                    ImGui::Indent();
                    const auto child=ahead.child(draw,"Enable Draw Ahead.");
                    changed(toggle("Braking-aware prediction##CP",s.cp_braking,child,
                                   "Shorten prediction while slowing or reversing.",false));
                    const auto gun=native_hook(child,cs.native_build,cs.hooks_checked,cs.planes_hooked && cs.gun_update_found,
                                               "Weapon plane or camera update hook unavailable.");
                    changed(toggle("Keep weapon steady",s.cp_gun_still,gun,
                                   "Restore the original rotation for hands, weapons and attachments.",!child.blocked()));
                    ImGui::Unindent();
                }
                changed(toggle("Live look & ADS zoom sensitivity",s.cp_native_look,
                               hook(cs.look_hooked,"Look hook unavailable. FrameWarp uses regular sensitivity."),
                               "Read mouse sensitivity and ADS zoom from the game."));
                changed(toggle("Pause Frame Warp in vehicles",s.cp_pause_driving,
                               hook(cs.native_cam_ready,"Native camera mode tracking unavailable."),
                               "Pause while driving. MFG keeps running."));
                auto bounds=hook(cs.weapon_bounds_hooked,"Weapon tracking unavailable. Static near exclusion can still be used.")
                    .require(s.use_depth,"Enable game depth under Advanced > Camera.")
                    .require(s.near_exclude>0.f,"Set first-person near exclusion above zero.")
                    .require(!s.weapon_mask,"Disable the DLSS weapon mask. It overrides near exclusion.");
                if (!bounds.blocked() && s.cp_weapon_bounds && !cs.weapon_bounds_active)
                    bounds={Kind::Fallback,"Using static near exclusion until first-person weapon tracking is available."};
                changed(toggle("Dynamic weapon bounds",s.cp_weapon_bounds,bounds,
                               "Use the weapon and hand positions to narrow first-person near exclusion."));

                const bool show_hud=branch("##cp_hud");
                auto hud=with_fg(group);
                if (!hud.blocked() && s.cp_hud_fix && !st.fg_on)
                    hud={Kind::Waiting,"Waiting for DLSS Frame Generation."};
                if (toggle("HUD fix",s.cp_hud_fix,hud,"Separate the HDR10 HUD before Frame Generation and composite it after warping.")) {
                    if (s.cp_hud_fix) cp_engine::request_marker_reset();
                    changed(true);
                }
                if (show_hud) {
                    ImGui::Indent();
                    const auto child=hud.child(s.cp_hud_fix,"Enable HUD fix.");
                    changed(slider("HUD brightness",s.cp_hud_nits,80,600,"%d nits",child,"Paper white for the separated HUD."));
                    if (child.blocked()) ImGui::TextDisabled("World markers (inactive)");
                    else if (!cs.native_build || cs.marker_state<0) ImGui::TextColored(kWarn,"World markers unavailable on this build or hook configuration.");
                    else if (cs.marker_state==2) ImGui::TextDisabled("World markers active | Regions %u",cs.marker_last_count);
                    else ImGui::TextDisabled("World markers %s",cs.marker_state==3 ? "cooling down, automatic retry" :
                        cs.marker_state==4 ? "stopped for safety, toggle HUD fix to retry" :
                        cs.marker_state==5 ? "paused in vehicle" : "waiting for activation");
                    ImGui::Unindent();
                }
                const bool show_sight=branch("##cp_sight");
                const auto sight=sights(with_fg(group),true);
                changed(toggle("Reticle fix",s.cp_reticle,sight,
                               "Stabilize supported reticles, glass and full-screen scopes. Shared scenery may also be affected."));
                if (show_sight) {
                    ImGui::Indent();
                    changed(slider("Reticle brightness",s.cp_reticle_nits,0,2000,"%d nits",
                                   sight.child(s.cp_reticle,"Enable Reticle fix."),"Adjust sight brightness while preserving opacity."));
                    if (s.cp_reticle && !cp_sight::installed) ImGui::TextDisabled("Restart the game to enable Reticle fix.");
                    if (!s.cp_reticle && cp_sight::installed) ImGui::TextDisabled("Restart to unload the disabled draw callbacks.");
                    ImGui::Unindent();
                }
                if (s.cp_hud && ImGui::TreeNode("Camera and weapon details")) {
                    ImGui::TextDisabled("Camera %s | Reach %.1f ms | Zoom %.2fx",
                        cs.native_cam_ready ? cs.cam_mode : (cs.frame_cam_hooked ? "first-person fallback" : "off"),
                        cs.reach_ms,cs.live_zoom);
                    ImGui::TextDisabled("Ahead frames %llu | Gun stabilized %llu",
                        static_cast<unsigned long long>(cs.ahead_turned),static_cast<unsigned long long>(cs.gun_held));
                    if (s.cp_weapon_bounds && cs.weapon_bounds_active) {
                        if (cs.weapon_bounds_holstered) ImGui::TextDisabled("Weapon holstered");
                        else ImGui::TextDisabled("Bounds %.2fm | gun %.2fm | box %.0f-%.0f%% x %.0f-%.0f%%",
                            cs.weapon_bounds_zmax,cs.weapon_bounds_len,
                            cs.weapon_bounds_box[0]*100.f,cs.weapon_bounds_box[2]*100.f,
                            cs.weapon_bounds_box[1]*100.f,cs.weapon_bounds_box[3]*100.f);
                    }
                    ImGui::TreePop();
                }
                ImGui::Unindent();
            }
        } else inactive("Cyberpunk 2077 enhancements",s.cp_hud);

        if (s2_reticle::is_stalker2()) {
            const bool show=branch("##stalker");
            changed(ImGui::Checkbox("S.T.A.L.K.E.R. 2 enhancements",&s.s2_enhancements));
            if (show) {
                ImGui::Indent();
                static int64_t s2_preset_qpc = 0;
                if (ImGui::Button("Apply recommended S.T.A.L.K.E.R. 2 settings")) {
                    s.enabled = true;
                    s.present_mode = 0;
                    s.fg_support = true;
                    s.fg_advance_percent = 100;
                    s.fg_max_ms = 0;
                    s.fg_fresh_mouse = true;
                    s.fg_aim_clock = true;
                    s.fg_smoothing_ms = 20;
                    s.fg_burst_pace = true;
                    s.fg_subpixel = true;
                    s.clean_warp = 1;
                    s.cp_hud = false;
                    s.s2_enhancements = true;
                    s.s2_draw_ahead = true;
                    s.s2_pitch_delay = true;
                    s.s2_reticle = true;
                    s.s2_braking = true;
                    s.s2_ahead_percent = 100;
                    s.s2_reticle_nits = 400;
                    s.edge_blur = 1.0f;
                    s.fg_rotation_limit = 1;
                    s.side_bars = 0;
                    s.near_exclude = 0.0f;
                    s.sens_auto = true;
                    s.follow_game_camera = true;
                    s.warp_movement = true;
                    s.warp_movement_third_person = false;
                    s.protect_character = false;
                    s.auto_fov = true;
                    s.max_angle = 20.0f;
                    s.use_depth = false;
                    s.pivot_mode = 1;
                    s.use_markers = true;
                    s.hud_enable = true;
                    s.hud_streamline = true;
                    s.hud_patterns = false;
                    s.hud_threshold = 0.03f;
                    s.hud_dilate = 1;
                    s.hud_max_coverage = 0.40f;
                    s.weapon_mask = true;
                    s.weapon_depth = 0.02f;
                    s.weapon_mask_dilate = 0;
                    s.scope_zoom_pause = false;
                    s.skip_when_cursor = true;
                    s.skip_when_camera_still = false;
                    s.skip_when_no_dlss = false;
                    s.debug_view = 0;
                    s.test_yaw = 0.0f;
                    save_settings();
                    g_settings_dirty = false;
                    s2_preset_qpc = qpc_now();
                }
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", "Applies S.T.A.L.K.E.R. 2 HDR10 + MFG settings with vertical camera delay compensation, Camera Draw Ahead, Streamline HUD separation, DLSS weapon mask (0.02 depth, 0 px border), unwarped ADS reticle & laser overlay, fresh mouse sampling, and 20 ms smoothing. Saves Reflex2Warp.ini immediately.");
                if (s2_preset_qpc && ms_since(s2_preset_qpc) < 8000.0) {
                    ImGui::TextColored(kGood, "Recommended S.T.A.L.K.E.R. 2 settings applied and saved.");
                }
                const auto group=Availability{}.child(s.s2_enhancements,"Enable S.T.A.L.K.E.R. 2 enhancements.");
                auto pitch=camera(with_fg(group)).require(s.fg_fresh_mouse,"Enable Fresh mouse sampling.");
                if (!pitch.blocked() && s.s2_pitch_delay && (!st.fg_on || !st.fresh_mouse_used))
                    pitch={Kind::Waiting,"Waiting for generated frames, mouse input and a matching camera reference."};
                changed(toggle("Compensate one-frame vertical camera delay",s.s2_pitch_delay,pitch,
                               "Use the previous real frame's pitch reference with live input. Fast turns may reveal more of the screen edges."));
                const auto prereq=camera(in_game(group)).require(!s.test_yaw && !s.debug_view,"Disable test yaw and debug view.");
                const auto state=s2cam::state.load(std::memory_order_acquire);
                const auto ahead=stalker_camera(prereq,state,s.s2_draw_ahead,s2cam::armed.load(),
                                                s2cam::pvr_active.load(std::memory_order_relaxed));
                const bool show_draw=branch("##s2_draw");
                changed(toggle("Draw Ahead##Stalker2",s.s2_draw_ahead,ahead,
                               "Predict rotation before UE5 renders so the camera and weapon turn together."));
                if (show_draw) {
                    ImGui::Indent();
                    changed(toggle("Braking-aware prediction##S2",s.s2_braking,ahead.child(s.s2_draw_ahead,"Enable Draw Ahead."),
                                   "Shorten prediction while slowing or reversing. Vertical delay compensation is independent.",false));
                    ImGui::Unindent();
                }
                const bool show_sight=branch("##s2_sight");
                const auto sight=sights(in_game(group),false);
                changed(toggle("Protect ADS reticles & lasers",s.s2_reticle,sight,
                               "Draw the post-upscale reticle and laser overlay separately to prevent warping and ghosting."));
                if (show_sight) {
                    ImGui::Indent();
                    changed(slider("Reticle & laser brightness",s.s2_reticle_nits,50,1500,"%d nits",
                                   sight.child(s.s2_reticle,"Enable ADS reticle and laser protection."),nullptr));
                    ImGui::Unindent();
                }
                ImGui::Unindent();
            }
        } else inactive("S.T.A.L.K.E.R. 2 enhancements",s.s2_enhancements);
        ImGui::Unindent(ImGui::GetTreeNodeToLabelSpacing());
    }
