# S.T.A.L.K.E.R. 2 enhancements under Game-specific:
#   - Persistent settings (Stalker2Enhancements, Stalker2Reticle, Stalker2ReticleNits, Stalker2DrawAhead, Stalker2DrawAheadPercent)
#   - Apply recommended S.T.A.L.K.E.R. 2 settings preset button
#   - Predictive UE5 Camera Draw Ahead (s2_camera.h, s2_ahead.h, s2_camera.inc) with MFG group sync
#   - Protect ADS reticles & lasers (redirects UE5 post-upscale separate translucency into cp_holo unwarped overlay)
#   - Transmittance-alpha support for UE5 SeparateTranslucency (black sniper scope stadia / distance lines)

Path("src/s2_reticle.inc").write_text(insert("s2_reticle.inc"), encoding="utf-8")
Path("src/s2_camera.h").write_text(insert("s2_camera.h"), encoding="utf-8")
Path("src/s2_frames.h").write_text(insert("s2_frames.h"), encoding="utf-8")
Path("src/s2_ahead.h").write_text(insert("s2_ahead.h"), encoding="utf-8")

# 1. Persistent settings in settings.h / settings.cpp.
edit("settings.h", "    int cp_reticle_nits = 300;",
     "    int cp_reticle_nits = 300;\n    bool s2_enhancements = false;\n    bool s2_reticle = true;\n    int s2_reticle_nits = 400;\n    bool s2_pitch_delay = true;\n    bool s2_draw_ahead = true;\n    bool s2_braking = true;\n    int s2_ahead_percent = 100;")
edit("settings.cpp", '    f("CyberpunkReticleNits", s.cp_reticle_nits);',
     '''    f("CyberpunkReticleNits", s.cp_reticle_nits);
    f("Stalker2Enhancements", s.s2_enhancements);
    f("Stalker2Reticle", s.s2_reticle);
    f("Stalker2ReticleNits", s.s2_reticle_nits);
    f("Stalker2PitchDelay", s.s2_pitch_delay);
    f("Stalker2DrawAhead", s.s2_draw_ahead);
    f("Stalker2Braking", s.s2_braking);
    f("Stalker2DrawAheadPercent", s.s2_ahead_percent);
    if (s.s2_ahead_percent < 1 || s.s2_ahead_percent > 150) s.s2_ahead_percent = 100;''')

# 2. Extend cp_holo.h with genericMode, genericNits, transmittance and frame ownership.
edit("cp_holo.h", "    bool submitted=false, additive=false;",
     "    bool submitted=false, additive=false, transmittance=false;")
cp_after("cp_holo.h",
         "inline std::atomic<bool> enabled{false};",
         "inline std::atomic<bool> genericMode{false};\ninline std::atomic<int> genericNits{400};")
edit("cp_holo.h",
'''inline Ref appendLayer(unsigned plane,uint32_t index,uint64_t list,unsigned w,unsigned h,bool additive=false){
    std::lock_guard<std::mutex> l(lock);
    for(auto& r:pool[plane])
        if(r && !r->submitted && r->index==index && r->list==list && r->w==w && r->h==h &&
           ms_since(r->stamp)<120.){
            // Preserve coverage if any draw in this layer attenuates the scene.
            r->additive=r->additive && additive;
            return r;
        }
    return {};
}
inline Ref reserve(ID3D12Device* dev,unsigned plane,uint32_t index,unsigned w,unsigned h,uint64_t list,bool additive=false){''',
'''inline Ref appendLayer(unsigned plane,uint32_t index,uint64_t list,unsigned w,unsigned h,bool additive=false,bool transmittance=false){
    std::lock_guard<std::mutex> l(lock);
    for(auto& r:pool[plane])
        if(r && !r->submitted && r->index==index && r->list==list && r->w==w && r->h==h &&
           r->transmittance==transmittance && ms_since(r->stamp)<120.){
            // Preserve coverage if any draw in this layer attenuates the scene.
            r->additive=r->additive && additive;
            return r;
        }
    return {};
}
inline Ref reserve(ID3D12Device* dev,unsigned plane,uint32_t index,unsigned w,unsigned h,uint64_t list,bool additive=false,bool transmittance=false){''')
edit("cp_holo.h",
     "    r.index=index;r.list=list;r.stamp=qpc_now();r.submitted=false;r.additive=additive;",
     "    r.index=index;r.list=list;r.stamp=qpc_now();r.submitted=false;r.additive=additive;r.transmittance=transmittance;")

# 3. Transmittance-alpha support in kSightPack and kSightBlit (bit 2 = 4u, unused in both shaders).
edit("shaders.h",
     "        [branch] if(flags & 32u)b=scaledAt(glassTex,id.xy,glassSize);",
     "        [branch] if(flags & 32u){b=scaledAt(glassTex,id.xy,glassSize);if((flags & 4u)!=0u)b.a=1.0-saturate(b.a);}")
edit("shaders.h",
     "            const float bCov=glassAdd?0.0:saturate(glass.a);",
     "            const bool glassTrans=(mask_flags & 4u)!=0u;\n            const float bCov=glassAdd?0.0:(glassTrans?(1.0-saturate(glass.a)):saturate(glass.a));")

# 4. Allow warp.cpp to composite cp_holo layers in genericMode (e.g. S.T.A.L.K.E.R. 2).
edit("warp.cpp",
'''    unsigned sightFlags=0;
    const bool sightOn=cp_holo::enabled.load();
    const bool sightAvailable=sightOn && f.cp_active && p.by_index && !big_ui && ensureSightPipeline(bbd.Format);
    if(sightAvailable){
        const uint32_t token=p.present_index-(p.generated?1u:0u);
        cp_holo::pick(token,s.holo);
        for(unsigned i=0;i<2;++i){
            auto& layer=s.holo[i];
            if(!layer)continue;
            if(!i && !cp_sight::compatibleOutline(layer->w,layer->h,w,h)){layer.reset();continue;}
            write_srv(p.base+kBlitSrv+5+i,layer->texture.Get(),kWarpFormat);
            sightFlags|=16u<<i;
            if(layer->additive)sightFlags|=1u<<(i?31:19);
        }
        if(sightFlags){
            // Bits 8..18 & 20..30 carry 11-bit nit scales (0..2000); bits 19 & 31 mark additive PSO blend mode.
            const unsigned nits=unsigned(std::clamp(g_settings.cp_reticle_nits,0,2000));
            sightFlags|=(nits<<8)|(nits<<20);
            if(p.hud_used)sightFlags|=64u;
            if(packSight(p,f,s,sightFlags))sightFlags|=128u;
        }
    }''',
'''    unsigned sightFlags=0;
    const bool sightOn=cp_holo::enabled.load();
    const bool sightGeneric=cp_holo::genericMode.load(std::memory_order_relaxed) && !f.cp_active;
    const bool sightAvailable=sightOn && ((f.cp_active && p.by_index) || sightGeneric) && !big_ui && ensureSightPipeline(bbd.Format);
    if(sightAvailable){
        const uint32_t token=p.present_index-(p.generated?1u:0u);
        if(sightGeneric) {
            const auto owner=s2ahead::render_frames.lookup(p.by_index,token);
            if(owner) cp_holo::pick(owner,s.holo);
            else { s.holo[0].reset(); s.holo[1].reset(); }
        } else cp_holo::pick(token,s.holo);
        for(unsigned i=0;i<2;++i){
            auto& layer=s.holo[i];
            if(!layer)continue;
            if(!sightGeneric && !i && !cp_sight::compatibleOutline(layer->w,layer->h,w,h)){layer.reset();continue;}
            write_srv(p.base+kBlitSrv+5+i,layer->texture.Get(),kWarpFormat);
            sightFlags|=16u<<i;
            if(layer->additive)sightFlags|=1u<<(i?31:19);
            if(i==1 && layer->transmittance)sightFlags|=4u;
        }
        if(sightFlags){
            // Bits 8..18 & 20..30 carry 11-bit nit scales (0..2000); bits 19 & 31 mark additive PSO blend mode; bit 2 marks glass transmittance.
            const int rawNits=sightGeneric?cp_holo::genericNits.load(std::memory_order_relaxed):g_settings.cp_reticle_nits;
            const unsigned nits=unsigned(std::clamp(rawNits,0,2000));
            sightFlags|=(nits<<8)|(nits<<20);
            if(!sightGeneric && p.hud_used)sightFlags|=64u;
            if(packSight(p,f,s,sightFlags))sightFlags|=128u;
        }
    }''')

edit("warp.cpp",
'''    if(sightAvailable && warped && composed){
        cp_holo::outputSize=(uint64_t(w)<<32)|h;
        cp_holo::heartbeat=qpc_now();
    }''',
'''    if(sightAvailable && warped && (composed || sightGeneric)){
        cp_holo::outputSize=(uint64_t(w)<<32)|h;
        cp_holo::heartbeat=qpc_now();
    }''')

# 5. Wire S.T.A.L.K.E.R. 2 Camera Draw Ahead across hooks.cpp, camera.h/cpp, and warp.cpp.
for unit in ("main.cpp", "warp.cpp", "hooks.cpp"):
    cp_after(unit, '#include "warp.h"', '#include "s2_ahead.h"')

edit("hooks.cpp", "void poll() {", insert("s2_camera.inc") + "\nvoid poll() {\n    camera_probe::poll_camera();")
cp_after("hooks.cpp", "        r.frame.store(frame, std::memory_order_release);",
         "        s2ahead::marker.store(frame, std::memory_order_release);")
edit("hooks.cpp", "    } else if (type == kPresentStart) {",
     "    } else if (type == 2) {\n        s2ahead::render_frames.begin(uint32_t(frame));\n    } else if (type == kPresentStart) {")
edit("hooks.cpp", "    camera::on_constants(c);\n\n    static std::atomic<int> logged{0};",
'''    if (c.has_index) s2ahead::render_frames.begin(c.index);
    const bool s2_predict = s2ahead::percent.load(std::memory_order_relaxed) || c.qpc < s2ahead::drain.load();
    if (s2_predict && c.has_index && c.orientation_ok && std::isfinite(proj[0]) && std::abs(proj[0]) > 0.05f) {
        constexpr double degrees = 57.29577951308232;
        const double yaw = degrees * std::atan2(double(c.fwd[1]), double(c.fwd[0]));
        const double pitch = degrees * std::atan2(double(c.fwd[2]), std::hypot(double(c.fwd[0]), double(c.fwd[1])));
        const double hfov = 2 * degrees * std::atan(1.0 / std::abs(double(proj[0])));
        std::lock_guard<std::mutex> guard(s2ahead::guard);
        if (auto* h = s2ahead::tracker.match(c.index, c.qpc, qpc_freq(), yaw, pitch, hfov)) {
            c.cp_handed_qpc = h->stamp;
            c.cp_lead_yaw = float(h->lead.yaw);
            c.cp_lead_pitch = float(h->lead.pitch);
            c.cp_has_lead = h->turned();
            c.s2_prediction = true;
            c.s2_held = h->held;
            c.s2_zoom_x = h->zoom_x;
            c.s2_zoom_y = h->zoom_y;
        }
    }
    camera::on_constants(c);

    static std::atomic<int> logged{0};''')

cp_after("camera.h", "    int64_t cp_handed_qpc = 0;",
         "    bool s2_prediction = false, s2_held = false;\n    double s2_zoom_x = 0, s2_zoom_y = 0;")
cp_after("camera.h", "    bool smooth_picture = false;", "    bool unlead_s2 = false;")
cp_after("camera.cpp", "struct Sample {", "    float s2_yaw = 0, s2_pitch = 0;")
cp_after("camera.cpp", "            e.pitch = f.pitch;",
'''            if (options.unlead_s2 && f.s2_prediction) {
                e.s2_yaw = f.cp_lead_yaw;
                e.s2_pitch = f.cp_lead_pitch;
            }''')
cp_after("camera.cpp", "    r.pitch = s.pitch - base.pitch;",
         "    r.yaw -= s.s2_yaw; r.pitch -= s.s2_pitch;")

cp_after("warp.cpp", "    options.smooth_picture = phase && c.character_mask;",
         "    options.unlead_s2 = true;")
warp("                                              target.fresh.has_group_delta, c.yaw_per_count, c.pitch_per_count,\n                                              target.fresh_size);",
     "                                              target.fresh.has_group_delta, c.yaw_per_count, c.pitch_per_count,\n                                              target.fresh_size, target.fresh.max_bias_y);")
warp("                target.previous = last_fresh;",
     """                // game_target already validated camera continuity and cadence.
                if (g_settings.s2_pitch_delay && g_settings.s2_enhancements &&
                    s2ahead::force_z_up.load(std::memory_order_relaxed) &&
                    g_fg.on && g_fg.by_index && g_fg.cadence.size >= 2 &&
                    g_fg.prev_ok && g_fg.prev.base.ok && !g_fg.prev.base.ngx)
                    previous_pitch_reference(target.fresh, p.present_index, g_fg.prev.base.t,
                                             qpc_freq(), hooks::frame_ref);
                target.previous = last_fresh;""")
warp("                target.fresh = ref;",
     "                ref.max_bias_y = (p.cam.s2_prediction && s2cam::pvr_active.load(std::memory_order_relaxed)) ? 0.035f : 0.015f;\n                target.fresh = ref;")
warp("        if (g_settings.fg_fresh_mouse && target.follow && !cam.direct && cam.extra_yaw == 0 &&",
     "        if (g_settings.fg_fresh_mouse && !p.cam.s2_held && target.follow && !cam.direct && cam.extra_yaw == 0 &&")
edit("warp.cpp",
'''    c.yaw_per_count = yaw * d2r;
    c.pitch_per_count = pitch * d2r;''',
'''    if (p.cam.s2_prediction) {
        yaw = s2ahead::corrected(yaw, p.cam.s2_zoom_x);
        pitch = s2ahead::corrected(pitch, p.cam.s2_zoom_y);
    }
    c.yaw_per_count = yaw * d2r;
    c.pitch_per_count = pitch * d2r;''')
cp_after("warp.cpp", "        cp_engine::note_warp_active(qpc_now(), handed, budget(tx, lim.yaw), budget(ty, lim.pitch));\n    }",
'''    if (s2ahead::percent.load(std::memory_order_relaxed) && warped && p.cam_match == 2 &&
        p.cam.s2_prediction && !p.cam.ngx && (!g_fg.on || g_fg.cadence.original()) &&
        cam.orbit == 0 && (!g_settings.sens_auto || camera::measured().yaw_ok)) {
        const auto when = qpc_now();
        const double tan_y = std::tan(double(cam.vfov) * 0.5);
        const double tan_x = tan_y * double(cam.aspect);
        const auto lim = fresh_turn_limits(target.rotation_limit, target.rotation_only);
        const double corr_yaw = std::min<double>(double(cam.max_angle), double(lim.yaw) * 2.0 * tan_x / (1.0 + tan_x * tan_x));
        std::lock_guard<std::mutex> lock(s2ahead::guard);
        s2ahead::tracker.presented(when, qpc_ms(when - p.cam.cp_handed_qpc) * .001,
                                   cam.yaw_per_count, cam.pitch_per_count, corr_yaw,
                                   std::min<double>(cam.max_angle, lim.pitch * 2.0 * tan_y / (1.0 + tan_y * tan_y)));
    }''')
warp("        const uint32_t batch = first && g_settings.fg_support ? camera::batch_size(g_fg.index, qpc_now()) : 0;", "")
warp("        const bool first = !cadence.have_index || g_fg.index != cadence.index;",
'''        bool first = !cadence.have_index || g_fg.index != cadence.index;
        const uint32_t batch = first && g_settings.fg_support ? camera::batch_size(g_fg.index, qpc_now()) : 0;
        if (first && cadence.have_index && g_fg.current_ok && g_settings.fg_support &&
            s2ahead::percent.load(std::memory_order_relaxed) &&
            s2ahead::finish_group(cadence.index, g_fg.index, cadence.size, cadence.place, cadence.reported, batch)) {
            g_fg.index = cadence.index;
            first = false;
        }''')

cp_after("warp.cpp","    track_fg();",
         "    s2ahead::render_frames.present(g_fg.by_index,g_fg.on,g_fg.index);")
cp_after("warp.cpp","    streamline_axis.reset();",
         "    s2ahead::render_frames.reset();")

# 6. Wire events, tick, and UI in main.cpp.
cp_after("main.cpp", '#include "cp_holo.inc"', '#include "s2_reticle.inc"')
cp_after("main.cpp", "            cp_sight::events(true);", "            s2_reticle::events(true);")
cp_after("main.cpp", "            cp_sight::events(false);", "            s2_reticle::events(false);")
cp_after("main.cpp", "    cp_sight::tick();", "    s2_reticle::tick();")
cp_after("main.cpp", "    f8_down = down;",
'''    const bool s2_zup = g_settings.enabled && s2_reticle::is_stalker2() && g_settings.s2_enhancements;
    if (s2_zup != s2ahead::force_z_up.load(std::memory_order_relaxed))
        s2ahead::force_z_up.store(s2_zup, std::memory_order_relaxed);
    const bool s2_ahead = s2_zup &&
        g_settings.s2_draw_ahead && !g_settings.present_mode && game_in_foreground() && g_settings.use_markers &&
        g_settings.follow_game_camera && !g_settings.test_yaw && !g_settings.debug_view;
    s2ahead::configure(s2_ahead ? g_settings.s2_ahead_percent : 0, qpc_now(), qpc_freq());
    if (s2_ahead != s2cam::armed.load(std::memory_order_relaxed)) s2cam::armed.store(s2_ahead);''')

edit("main.cpp",
'''            } else {
                ImGui::TextDisabled("Inactive: current process is not Cyberpunk2077.exe.");
            }
            ImGui::Unindent();
        }
    }''',
'''            } else {
                ImGui::TextDisabled("Inactive: current process is not Cyberpunk2077.exe.");
            }
            ImGui::Unindent();
        }
        const auto enable_s2_features = [&s]() {
            s.s2_pitch_delay = true;
            s.s2_draw_ahead = true;
            s.s2_reticle = true;
        };
        if (ImGui::Checkbox("S.T.A.L.K.E.R. 2 enhancements", &s.s2_enhancements)) {
            if (s.s2_enhancements) enable_s2_features();
            changed(true);
        }
        ImGui::SetItemTooltip("Enables vertical camera delay compensation, Draw Ahead and ADS reticle & laser protection. Each can be turned off individually. Inactive outside Stalker2.");
        if (s.s2_enhancements) {
            ImGui::Indent();
            if (s2_reticle::is_stalker2()) {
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
                    enable_s2_features();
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
                changed(ImGui::Checkbox("Compensate one-frame vertical camera delay", &s.s2_pitch_delay));
                ImGui::SetItemTooltip("Uses the previous real frame's mouse Y reference with live input. Requires in-game FG and Fresh Mouse Sampling. Fast turns may reveal more of the screen edges.");
                changed(ImGui::Checkbox("Draw Ahead##Stalker2", &s.s2_draw_ahead));
                ImGui::SetItemTooltip("Predicts mouse rotation before UE5 renders so camera and weapon rotate together, shrinking warp angles and edge disocclusion. Requires Reflex markers and Follow game camera.");
                if (s.s2_draw_ahead) {
                    changed(ImGui::Checkbox("Braking-aware prediction##S2", &s.s2_braking));
                    ImGui::SetItemTooltip("Shortens Draw Ahead when slowing or reversing. Vertical delay compensation is independent.");
                    s.s2_ahead_percent = 100;
                    if (!s.use_markers || !s.follow_game_camera)
                        ImGui::TextDisabled("Enable Reflex markers and Follow game camera for Draw Ahead.");
                }
                changed(ImGui::Checkbox("Protect ADS reticles & lasers (unwarped overlay)", &s.s2_reticle));
                ImGui::SetItemTooltip("Redirects S.T.A.L.K.E.R. 2's post-upscale translucent reticle & laser draws into a separate unwarped overlay so DLSS-FG and FrameWarp cannot ghost or smear them.");
                ImGui::BeginDisabled(!s.s2_reticle);
                changed(ImGui::SliderInt("Reticle & laser brightness (nits)", &s.s2_reticle_nits, 50, 1500, "%d nit"));
                ImGui::EndDisabled();
            } else {
                ImGui::TextDisabled("Inactive: current process is not Stalker2.");
            }
            ImGui::Unindent();
        }
    }''')
