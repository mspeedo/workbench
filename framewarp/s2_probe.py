# Experimental S.T.A.L.K.E.R. 2 section under Game-specific:
#   - Persistent settings (Stalker2Reticle, Stalker2ReticleNits, Stalker2DrawAhead, Stalker2DrawAheadPercent)
#   - Apply recommended S.T.A.L.K.E.R. 2 settings preset button
#   - Predictive UE5 Camera Draw Ahead (s2_camera.h, s2_ahead.h, s2_camera.inc) with MFG 4x sync
#   - Protect ADS reticles & lasers (redirects UE5 post-upscale separate translucency into cp_holo unwarped overlay)
#   - Transmittance-alpha support for UE5 SeparateTranslucency (black sniper scope stadia / distance lines)
#   - One-shot D3D12 ADS reticle/laser probe + diagnostic hide tests

Path("src/s2_probe.inc").write_text(insert("s2_probe.inc"), encoding="utf-8")
Path("src/s2_camera.h").write_text(insert("s2_camera.h"), encoding="utf-8")
Path("src/s2_ahead.h").write_text(insert("s2_ahead.h"), encoding="utf-8")

# 1. Persistent settings in settings.h / settings.cpp.
edit("settings.h", "    int cp_reticle_nits = 300;",
     "    int cp_reticle_nits = 300;\n    bool s2_reticle = false;\n    int s2_reticle_nits = 400;\n    bool s2_draw_ahead = false;\n    int s2_ahead_percent = 100;")
edit("settings.cpp", '    f("CyberpunkReticleNits", s.cp_reticle_nits);',
     '''    f("CyberpunkReticleNits", s.cp_reticle_nits);
    f("Stalker2Reticle", s.s2_reticle);
    f("Stalker2ReticleNits", s.s2_reticle_nits);
    f("Stalker2DrawAhead", s.s2_draw_ahead);
    f("Stalker2DrawAheadPercent", s.s2_ahead_percent);
    if (s.s2_ahead_percent < 1 || s.s2_ahead_percent > 150) s.s2_ahead_percent = 100;''')

# 2. Extend cp_holo.h with genericMode, genericNits, transmittance, and pickLatest().
edit("cp_holo.h", "    bool submitted=false, additive=false;",
     "    bool submitted=false, additive=false, transmittance=false;")
cp_after("cp_holo.h",
         "inline std::atomic<bool> enabled{false};",
         "inline std::atomic<bool> genericMode{false};\ninline std::atomic<int> genericNits{400};")
cp_after("cp_holo.h",
'''inline void pick(uint32_t index,Ref (&layers)[2]){
    // Snapshot both planes under one lock, including on generated frames.
    std::lock_guard<std::mutex> l(lock);
    for(unsigned plane=0;plane<2;++plane){
        layers[plane].reset();
        for(const auto& r:pool[plane]){
            if(r && r->index==index && r->submitted && ms_since(r->stamp)<120.){
                layers[plane]=r;
                break;
            }
        }
    }
}''',
'''inline void pickLatest(Ref (&layers)[2]){
    std::lock_guard<std::mutex> l(lock);
    for(unsigned plane=0;plane<2;++plane){
        layers[plane].reset();
        for(const auto& r:pool[plane]){
            if(r && r->submitted && ms_since(r->stamp)<60.){
                if(!layers[plane] || r->stamp>layers[plane]->stamp) layers[plane]=r;
            }
        }
    }
}''')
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
        if(sightGeneric) cp_holo::pickLatest(s.holo);
        else cp_holo::pick(p.present_index-(p.generated?1u:0u),s.holo);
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
edit("hooks.cpp", "    camera::on_constants(c);\n\n    static std::atomic<int> logged{0};",
'''    const bool s2_predict = s2ahead::percent.load(std::memory_order_relaxed) || c.qpc < s2ahead::drain.load();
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
cp_after("warp.cpp", "    if (warped) cp_engine::note_warp_active(qpc_now(), (p.cam_match == 2 && (!g_fg.on || g_fg.cadence.original())) ? p.cam.cp_handed_qpc : 0);",
'''    if (s2ahead::percent.load(std::memory_order_relaxed) && warped && p.cam_match == 2 &&
        p.cam.s2_prediction && !p.cam.ngx && (!g_fg.on || g_fg.cadence.original()) &&
        cam.orbit == 0 && (!g_settings.sens_auto || camera::measured().yaw_ok)) {
        const auto when = qpc_now();
        std::lock_guard<std::mutex> lock(s2ahead::guard);
        s2ahead::tracker.presented(when, qpc_ms(when - p.cam.cp_handed_qpc) * .001,
                                   cam.yaw_per_count, cam.pitch_per_count);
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

# 6. Wire events, tick, and UI in main.cpp.
cp_after("main.cpp", '#include "cp_holo.inc"', '#include "s2_probe.inc"')
cp_after("main.cpp", "            cp_sight::events(true);", "            s2_probe::events(true);")
cp_after("main.cpp", "            cp_sight::events(false);", "            s2_probe::events(false);")
cp_after("main.cpp", "    cp_sight::tick();", "    s2_probe::tick();")
cp_after("main.cpp", "    f8_down = down;",
'''    const bool s2_ahead = g_settings.enabled && s2_probe::is_stalker2() && g_settings.s2_draw_ahead &&
        !g_settings.present_mode && game_in_foreground() && g_settings.use_markers &&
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
        ImGui::Separator();
        ImGui::TextUnformatted("S.T.A.L.K.E.R. 2 (experimental)");
        ImGui::Indent();
        if (s2_probe::is_stalker2()) {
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
                s.s2_draw_ahead = true;
                s.s2_ahead_percent = 100;
                s.s2_reticle = true;
                s.s2_reticle_nits = 400;
                s.edge_blur = 1.0f;
                s.side_bars = 0;
                s.near_exclude = 0.0f;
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
                s.hud_enable = true;
                s.hud_streamline = true;
                s.hud_patterns = true;
                s.hud_threshold = 0.03f;
                s.hud_dilate = 1;
                s.hud_max_coverage = 0.40f;
                s.weapon_mask = true;
                s.weapon_depth = 0.20f;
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
                ImGui::SetTooltip("%s", "Applies S.T.A.L.K.E.R. 2 HDR10 + MFG settings with Camera Draw Ahead (100%), Streamline HUD separation, DLSS weapon mask (0.20 depth, 0 px border), unwarped ADS reticle & laser overlay, fresh mouse sampling, and 20 ms smoothing. Saves Reflex2Warp.ini immediately.");
            if (s2_preset_qpc && ms_since(s2_preset_qpc) < 8000.0) {
                ImGui::TextColored(kGood, "Recommended S.T.A.L.K.E.R. 2 settings applied and saved.");
            }
            changed(ImGui::Checkbox("Draw Ahead##Stalker2", &s.s2_draw_ahead));
            ImGui::SetItemTooltip("Predicts mouse rotation before UE5 renders, shrinking warp angles and edge/weapon disocclusion. Requires Reflex markers and Follow game camera.");
            if (s.s2_draw_ahead) {
                changed(ImGui::SliderInt("Camera prediction##S2", &s.s2_ahead_percent, 1, 150, "%d%%", ImGuiSliderFlags_AlwaysClamp));
                double reach = 0.0;
                unsigned turns = 0, misses = 0;
                {
                    std::lock_guard<std::mutex> guard(s2ahead::guard);
                    reach = s2ahead::tracker.reach;
                    turns = s2ahead::tracker.turns;
                    misses = s2ahead::tracker.misses;
                }
                ImGui::TextDisabled("Camera: %s | delay %.1f ms | predicted matches %u | mismatches %u",
                                    s2cam::status[s2cam::state.load()], reach * 1000.0, turns, misses);
                if (!s.use_markers || !s.follow_game_camera)
                    ImGui::TextDisabled("Enable Reflex markers and Follow game camera for Draw Ahead.");
            }
            changed(ImGui::Checkbox("Protect ADS reticles & lasers (unwarped overlay)", &s.s2_reticle));
            ImGui::SetItemTooltip("Redirects S.T.A.L.K.E.R. 2's post-upscale translucent reticle & laser draws into a separate unwarped overlay so DLSS-FG and FrameWarp cannot ghost or smear them.");
            ImGui::BeginDisabled(!s.s2_reticle);
            changed(ImGui::SliderInt("Reticle & laser brightness (nits)", &s.s2_reticle_nits, 50, 1500, "%d nit"));
            ImGui::EndDisabled();
            if (s.s2_reticle) {
                ImGui::TextDisabled("Redirected draws: %llu", static_cast<unsigned long long>(s2_probe::redirected_draws()));
            }
            ImGui::Spacing();
            const int pst = s2_probe::probe_state();
            ImGui::BeginDisabled(pst == 1 || pst == 2);
            if (ImGui::Button("Probe ADS reticle & laser draws in 4s")) s2_probe::request_probe();
            ImGui::EndDisabled();
            ImGui::SetItemTooltip("Close the overlay and aim down sights with a holo sight + laser pointer ON. Logs translucent/no-depth-write D3D12 draws for ~150 ms to ReShade.log.");
            switch (pst) {
            case 1: ImGui::TextDisabled("Close overlay & ADS with laser ON. Probe starts in 4s..."); break;
            case 2: ImGui::TextDisabled("Probing translucent draws..."); break;
            case 3: ImGui::TextDisabled("Probe complete. See STALKER2 PROBE in ReShade.log."); break;
            default: break;
            }
            if (ImGui::TreeNode("Diagnostic hide tests")) {
                uint32_t hm = s2_probe::hide_mask();
                const uint32_t hm0 = hm;
                auto hcb = [&](const char* label, uint32_t bit) {
                    bool on = (hm & (1u << bit)) != 0;
                    if (ImGui::Checkbox(label, &on)) {
                        if (on) hm |= (1u << bit);
                        else hm &= ~(1u << bit);
                    }
                };
                hcb("Hide A: post-upscale alpha v=84 (0x58cf...)", 0);
                hcb("Hide B: post-upscale additive quad v=6 #1 (0xd142...)", 1);
                hcb("Hide C: post-upscale additive v=84 (0xa763...)", 2);
                hcb("Hide D: post-upscale additive quad v=6 #2 (0x19d0...)", 3);
                hcb("Hide E: pre-upscale additive v=432 (0xd03f...)", 4);
                hcb("Hide ALL post-upscale translucent draws (any sight/laser)", 5);
                if (hm != hm0) s2_probe::set_hide_mask(hm);
                ImGui::TreePop();
            }
        } else {
            ImGui::TextDisabled("Inactive: current process is not Stalker2.");
        }
        ImGui::Unindent();
    }''')
