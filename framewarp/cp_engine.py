# Applied after cyberpunk.py and side_bars.py.
# Integrates Cyberpunk 2077 engine enhancements adapted from chasmlol/reflex2-framewarp-reshade (MIT)
# under Game-specific -> Cyberpunk 2077 (gated to Cyberpunk2077.exe, zero overhead elsewhere):
#   1. Draw Ahead camera prediction (0-150%, default 100%, with exact FreshMouse & mouse_view lead cancellation)
#   2. Weapon plane camera restore (keeps first-person gun steady while world renders ahead)
#   3. Live look & ADS zoom sensitivity hook
#   4. Native 2.51 camera mode tracker (FP / TPP / Driving / Transition)
#   5. Lag-free fractional HDR10 HUD compositing (COVER_SOURCE fractional coverage, premultiplied HUD extraction,
#      translucent generated-frame background recovery, Latewarp Backbuffer pass, and 4-slot g_tags_cp ring)

def cp_after(file, key, extra):
    edit(file, key, key + "\n" + extra)

# 1. Copy Cyberpunk engine module files into src/ and add to CMakeLists.txt.
for name in ["cp_profile.h", "cp_tracking.h", "cp_owners.h", "cp_engine_math.h", "cp_engine.h", "cp_engine.cpp", "cp_marker.inc", "cp_weapon.inc"]:
    Path("src/" + name).write_text(insert(name), encoding="utf-8")

cp_after("../CMakeLists.txt", "    src/settings.cpp", "    src/cp_engine.cpp")
edit("../CMakeLists.txt",
     "    src/camera.cpp src/hooks.cpp src/input_client.cpp src/overlay.cpp src/settings.cpp)",
     "    src/camera.cpp src/cp_engine.cpp src/hooks.cpp src/input_client.cpp src/overlay.cpp src/settings.cpp)")

# 2. Settings & INI persistence (nested under Game-specific -> Cyberpunk 2077).
cp_after("settings.h", "    bool cp_hud = false;",
"""    bool cp_reticle = true;
    bool cp_world_markers = true;
    bool cp_clean_hud = true;
    int cp_contours = 0;
    bool cp_hud_suppress = true;
    int cp_hud_nits = 250;
    int cp_reticle_nits = 300;
    float cp_draw_ahead = 1.00f;
    bool cp_gun_still = true;
    bool cp_native_look = true;
    bool cp_pause_driving = true;
    bool cp_weapon_bounds = true;
    int near_exclude_dilate = 0;""")
cp_after("settings.cpp", '    f("Cyberpunk2077HUD", s.cp_hud);',
"""    f("CyberpunkReticleFix", s.cp_reticle);
    f("CyberpunkWorldMarkerFix", s.cp_world_markers);
    f("CyberpunkCleanHUD", s.cp_clean_hud);
    f("CyberpunkHUDContours", s.cp_contours);
    f("CyberpunkHUDSuppress", s.cp_hud_suppress);
    f("CyberpunkHUDNits", s.cp_hud_nits);
    f("CyberpunkReticleNits", s.cp_reticle_nits);
    f("CyberpunkDrawAhead", s.cp_draw_ahead);
    f("CyberpunkGunStill", s.cp_gun_still);
    f("CyberpunkNativeLook", s.cp_native_look);
    f("CyberpunkPauseDriving", s.cp_pause_driving);
    f("CyberpunkWeaponBounds", s.cp_weapon_bounds);
    f("NearExclusionDilate", s.near_exclude_dilate);""")
cp_after("settings.cpp", "    s.fg_max_ms = std::clamp(s.fg_max_ms, 0, 17);",
         """    s.cp_draw_ahead = std::clamp(s.cp_draw_ahead, 0.0f, 1.5f);
    s.cp_contours = std::clamp(s.cp_contours, 0, 100);
    s.cp_hud_nits = std::clamp(s.cp_hud_nits, 80, 1000);
    s.cp_reticle_nits = std::clamp(s.cp_reticle_nits, 0, 2000);
    s.near_exclude_dilate = std::clamp(s.near_exclude_dilate, 0, 8);""")

# 3. Lifecycle and Game-specific -> Cyberpunk 2077 UI in main.cpp.
cp_after("main.cpp", '#include "camera.h"', '#include "cp_engine.h"')
edit("main.cpp", "            hooks::shutdown();", "            cp_engine::shutdown();\n            hooks::shutdown();")
# Replace the Game-specific -> Cyberpunk 2077 UI block with unified master toggle, preset button, and engine controls.
edit("main.cpp",
'''    if (ImGui::CollapsingHeader("Game-specific", 0)) {
        changed(ImGui::Checkbox("Cyberpunk 2077 HUD fix (experimental)", &s.cp_hud));
        ImGui::SetItemTooltip("HDR10 with Frame Generation in the game's frames. Matches the temporary FP16 scene to the real picture and reuses the mask during interpolation. Overrides the generic HUD switches.");
        if (s.cp_hud) ImGui::TextWrapped("Check Advanced > Debug > Tint the HUD. Look for CP2077 HUD in ReShade.log for matching and conversion results.");
    }''',
'''    if (ImGui::CollapsingHeader("Game-specific", 0)) {
        changed(ImGui::Checkbox("Cyberpunk 2077 enhancements", &s.cp_hud));
        ImGui::SetItemTooltip("Cyberpunk 2077 (HDR10 + Frame Generation): lag-free fractional HUD compositing, engine-level Draw Ahead, weapon plane stabilization, live ADS zoom sensitivity, and native 2.51 camera mode tracking. Inactive outside Cyberpunk2077.exe.");
        if (s.cp_hud) {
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
                s.fg_burst_pace = true;
                s.fg_subpixel = true;
                s.clean_warp = 1;
                s.cp_hud = true;
                s.cp_reticle = true;
                s.cp_world_markers = s.cp_clean_hud = true;
                s.cp_contours = 0;
                s.cp_hud_suppress = true;
                s.cp_hud_nits = 250;
                s.cp_reticle_nits = 300;
                s.cp_draw_ahead = 1.00f;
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
                s.skip_when_camera_still = true;
                s.skip_when_no_dlss = false;
                s.debug_view = 0;
                s.test_yaw = 0.0f;
                save_settings();
                g_settings_dirty = false;
                cp_preset_qpc = qpc_now();
            }
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("%s", "Configures every add-on option to the recommended Cyberpunk 2077 HDR10 + MFG settings (Draw Ahead 100%), turns OFF overridden generic HUD/weapon toggles, and saves Reflex2Warp.ini immediately.");
            if (cp_preset_qpc && ms_since(cp_preset_qpc) < 8000.0) {
                ImGui::TextColored(kGood, "Recommended Cyberpunk 2077 settings applied and saved.");
            }
            {
                bool draw_ahead = s.cp_draw_ahead >= 0.005f;
                if (ImGui::Checkbox("Draw Ahead", &draw_ahead)) {
                    s.cp_draw_ahead = draw_ahead ? 1.00f : 0.0f;
                    changed(true);
                }
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Automatically rotates Cyberpunk's world camera ahead using measured pipeline reach (100%) so the engine itself renders most of the turn, drastically shrinking disocclusion blur behind the weapon and at screen edges.");
            ImGui::BeginDisabled(s.cp_draw_ahead < 0.005f);
            changed(ImGui::Checkbox("Keep weapon steady during Draw Ahead", &s.cp_gun_still));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Restores REDengine's weapon rendering planes (plane 2 & plane 3) to the un-predicted game rotation so the gun, arms, and weapon attachments stay rock-steady while the world renders ahead.");
            ImGui::EndDisabled();
            changed(ImGui::Checkbox("Live look & ADS zoom sensitivity", &s.cp_native_look));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Reads exact per-count sensitivity and ADS zoom directly from Cyberpunk's look function.");
            changed(ImGui::Checkbox("Pause Frame Warp in vehicles", &s.cp_pause_driving));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Automatically pauses Frame Warp while driving to avoid vehicle camera parallax/interior shake (MFG keeps running smoothly).");
            changed(ImGui::Checkbox("Dynamic weapon bounds", &s.cp_weapon_bounds));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Tracks the live 2.51 weapon & hand skeleton to protect only the equipped gun's screen area and depth (0%% protected when holstered). Falls back to First-person near exclusion if unavailable.");
            changed(ImGui::Checkbox("Pre-FG native HUD suppression (experimental)", &s.cp_hud_suppress));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Captures Cyberpunk's native RGBA8 HUD surface and clears it before DLSS-G so Frame Generation runs on a 100%% HUD-free 3D scene (eliminating minimap shaking and marker halos), then composites the HUD cleanly after Frame Warp.");
            ImGui::BeginDisabled(!s.cp_hud_suppress);
            changed(ImGui::SliderInt("Native HUD brightness", &s.cp_hud_nits, 80, 600, "%d nits", ImGuiSliderFlags_AlwaysClamp));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("HDR10 UI brightness (Paper White) used when compositing the suppressed native HUD surface.");
            ImGui::EndDisabled();
            const cp_engine::Status cs = cp_engine::status();
            if (cs.is_cyberpunk) {
                if (!cs.native_build) ImGui::TextWrapped("Unverified game build. Native camera, look and marker hooks disabled. See ReShade.log.");
                ImGui::TextColored(cs.frame_cam_hooked ? kGood : kWarn,
                    "Engine hooks: Draw Ahead %s | Weapon plane %s | Look %s | Cam %s",
                    cs.frame_cam_hooked ? "OK" : "off",
                    (cs.planes_hooked && cs.gun_update_found) ? "OK" : "off",
                    cs.look_hooked ? "OK" : "off",
                    cs.native_cam_ready ? cs.cam_mode : (cs.frame_cam_hooked ? "FP fallback" : "off"));
                if (cs.frame_cam_hooked) {
                    ImGui::TextDisabled("Reach %.1f ms | Ahead frames %llu | Gun stabilized %llu | Zoom %.2fx",
                        cs.reach_ms, static_cast<unsigned long long>(cs.ahead_turned),
                        static_cast<unsigned long long>(cs.gun_held), cs.live_zoom);
                }
                if (s.cp_weapon_bounds) {
                    if (!cs.weapon_bounds_hooked)
                        ImGui::TextDisabled("Weapon bounds: unavailable");
                    else if (!cs.weapon_bounds_active)
                        ImGui::TextDisabled("Weapon bounds: waiting for player rig (using static near exclusion)");
                    else if (cs.weapon_bounds_holstered)
                        ImGui::TextDisabled("Weapon bounds: holstered (0%% screen protected)");
                    else
                        ImGui::TextDisabled("Weapon bounds: z=%.2fm | gun %.2fm | box %.0f-%.0f%% x %.0f-%.0f%%",
                            cs.weapon_bounds_zmax, cs.weapon_bounds_len,
                            cs.weapon_bounds_box[0] * 100.0f, cs.weapon_bounds_box[2] * 100.0f,
                            cs.weapon_bounds_box[1] * 100.0f, cs.weapon_bounds_box[3] * 100.0f);
                }
                ImGui::TextDisabled("World markers: %s | Regions %u",
                    cs.marker_state == 2 ? (s.cp_world_markers ? "OK" : "off") :
                    cs.marker_state == 3 ? "cooldown (automatic retry)" :
                    cs.marker_state == 4 ? "safety stop (toggle to re-arm)" :
                    cs.marker_state == 5 ? "paused in vehicle" :
                    cs.marker_state < 0 ? "unavailable" : "idle",
                    cs.marker_last_count);
            } else {
                ImGui::TextDisabled("Inactive: current process is not Cyberpunk2077.exe.");
            }
            ImGui::Unindent();
        }
    }''')

# Annotate settings overridden by Cyberpunk 2077 enhancements in Advanced -> Camera and Advanced -> HUD and weapon.
edit("main.cpp",
'''        if (s.sens_auto) {
            ImGui::TextWrapped("Measured from the game's camera as you turn with the mouse. Saved for the next start.");
        } else {''',
'''        if (s.cp_hud && s.cp_native_look && cp_engine::status().look_hooked)
            ImGui::TextDisabled("(overridden by Cyberpunk live look & ADS zoom sensitivity; used as fallback only)");
        if (s.sens_auto) {
            ImGui::TextWrapped("Measured from the game's camera as you turn with the mouse. Saved for the next start.");
        } else {''')

edit("main.cpp",
'''    if (ImGui::CollapsingHeader("HUD and weapon", 0)) {
        changed(ImGui::Checkbox("Keep the HUD in place", &s.hud_enable));
        ImGui::BeginDisabled(!s.hud_enable);
        changed(ImGui::Checkbox("HUD-less picture from Streamline", &s.hud_streamline));
        changed(ImGui::Checkbox("Copy the picture before the HUD is drawn", &s.hud_patterns));
        ImGui::SetItemTooltip("With Frame Generation, leave both HUD sources on to detect UI draws before interpolation.");
        changed(ImGui::SliderFloat("HUD colour difference", &s.hud_threshold, 0.005f, 0.2f, "%.3f", 0));
        changed(ImGui::SliderInt("HUD border (pixels)", &s.hud_dilate, 0, 4, "%d", 0));
        changed(ImGui::SliderFloat("Largest HUD share of the screen", &s.hud_max_coverage, 0.05f, 1.0f, "%.2f", 0));
        ImGui::EndDisabled();
        changed(ImGui::Checkbox("Keep the first-person weapon in place (depth from DLSS)", &s.weapon_mask));
        ImGui::BeginDisabled(!s.weapon_mask);
        changed(ImGui::SliderFloat("Weapon depth", &s.weapon_depth, 0.001f, 1.0f, "%.3f", 0));
        ImGui::EndDisabled();''',
'''    if (ImGui::CollapsingHeader("HUD and weapon", 0)) {
        const bool cp_override = s.cp_hud && !s.present_mode;
        if (cp_override)
            ImGui::TextDisabled("Generic HUD source switches below are overridden by Cyberpunk 2077 enhancements (HDR10 + FG); leave OFF to avoid generic HUD scan overhead.");
        changed(ImGui::Checkbox("Keep the HUD in place", &s.hud_enable));
        if (cp_override) { ImGui::SameLine(); ImGui::TextDisabled("(overridden by Cyberpunk)"); }
        ImGui::BeginDisabled(!s.hud_enable || cp_override);
        changed(ImGui::Checkbox("HUD-less picture from Streamline", &s.hud_streamline));
        if (cp_override) { ImGui::SameLine(); ImGui::TextDisabled("(overridden by Cyberpunk)"); }
        changed(ImGui::Checkbox("Copy the picture before the HUD is drawn", &s.hud_patterns));
        ImGui::SetItemTooltip("With Frame Generation, leave both HUD sources on to detect UI draws before interpolation.");
        if (cp_override) { ImGui::SameLine(); ImGui::TextDisabled("(overridden by Cyberpunk)"); }
        ImGui::EndDisabled();
        ImGui::BeginDisabled(!s.hud_enable && !cp_override);
        changed(ImGui::SliderFloat("HUD colour difference", &s.hud_threshold, 0.005f, 0.2f, "%.3f", 0));
        changed(ImGui::SliderInt("HUD border (pixels)", &s.hud_dilate, 0, 4, "%d", 0));
        changed(ImGui::SliderFloat("Largest HUD share of the screen", &s.hud_max_coverage, 0.05f, 1.0f, "%.2f", 0));
        changed(ImGui::Checkbox("Reproject clean scene under HUD (FG)", &s.cp_clean_hud));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Reprojects the previous real HUD-less scene under static HUD elements on generated frames to prevent FG optical-flow ghosting.");
        changed(ImGui::SliderInt("Static HUD contour reduction", &s.cp_contours, 0, 100, "%d%%", ImGuiSliderFlags_AlwaysClamp));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Higher values suppress bright contours behind translucent HUD panels. At 100% the scene behind translucent HUD updates at the real frame rate.");
        ImGui::EndDisabled();
        changed(ImGui::Checkbox("Keep the first-person weapon in place (depth from DLSS)", &s.weapon_mask));
        if (s.cp_hud) { ImGui::SameLine(); ImGui::TextDisabled("(overridden by Near exclusion + Cyberpunk weapon plane)"); }
        ImGui::BeginDisabled(!s.weapon_mask);
        changed(ImGui::SliderFloat("Weapon depth", &s.weapon_depth, 0.001f, 1.0f, "%.3f", 0));
        ImGui::EndDisabled();''')

cp_after("main.cpp",
         '        changed(ImGui::SliderFloat("First-person near exclusion", &s.near_exclude, 0.0f, 2.0f, s.near_exclude < 0.01f ? "off" : "%.2f units", 0));',
"""        ImGui::BeginDisabled(s.near_exclude < 0.01f);
        changed(ImGui::SliderInt("Near exclusion border (pixels)", &s.near_exclude_dilate, 0, 8, s.near_exclude_dilate ? "%d px" : "off", ImGuiSliderFlags_AlwaysClamp));
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", "Expands the first-person weapon/hand exclusion mask outward to absorb upscaled depth and anti-aliased silhouette edges.");
        ImGui::EndDisabled();""")

# 4. Camera fields (cp_lead_yaw, cp_lead_pitch, cp_has_lead, cp_handed_qpc) & step/lerp updates.
cp_after("camera.h", "    uint32_t batch_size = 0;  // generated pictures plus the original, if this camera was uniquely matched",
"""    float cp_lead_yaw = 0.0f, cp_lead_pitch = 0.0f;  // Cyberpunk Draw Ahead applied before render (rad, +right/+up)
    bool cp_has_lead = false;
    int64_t cp_handed_qpc = 0;""")
cp_after("camera.h", "    int64_t t = 0;       // the frame's input time (FrameCam::input_qpc)",
"""    float cp_lead_yaw = 0.0f, cp_lead_pitch = 0.0f;
    bool cp_has_lead = false;""")

# Subtract Draw Ahead lead difference inside camera::step() so judge() & measure() see un-predicted game turns.
edit("camera.cpp",
"""    const double chord = std::sqrt(n2);
    const double degrees = 2.0 * std::asin(std::min(1.0, chord * 0.5)) * kDegrees;
    double along_right = 0.0, along_up = 0.0;
    for (int i = 0; i < 3; ++i) {
        along_right += dF[i] * double(a.right[i]);
        along_up += dF[i] * double(a.up[i]);
    }
    const double yaw = along_right / std::max(0.2, std::cos(double(a.pitch))) * kDegrees;
    const double pitch = along_up * kDegrees;""",
"""    const double chord = std::sqrt(n2);
    double along_right = 0.0, along_up = 0.0;
    for (int i = 0; i < 3; ++i) {
        along_right += dF[i] * double(a.right[i]);
        along_up += dF[i] * double(a.up[i]);
    }
    const double yaw = along_right / std::max(0.2, std::cos(double(a.pitch))) * kDegrees -
                       double(b.cp_lead_yaw - a.cp_lead_yaw) * kDegrees;
    const double pitch = along_up * kDegrees - double(b.cp_lead_pitch - a.cp_lead_pitch) * kDegrees;
    const double degrees = (a.cp_has_lead || b.cp_has_lead)
                               ? std::hypot(yaw, pitch)
                               : 2.0 * std::asin(std::min(1.0, chord * 0.5)) * kDegrees;""")

cp_after("camera.cpp", "    o.t = c.input_qpc;",
"""    o.cp_lead_yaw = c.cp_lead_yaw;
    o.cp_lead_pitch = c.cp_lead_pitch;
    o.cp_has_lead = c.cp_has_lead;""")

cp_after("camera.cpp", "    r.t = a.t + int64_t(double(b.t - a.t) * double(t));",
"""    r.cp_has_lead = a.cp_has_lead || b.cp_has_lead;
    r.cp_lead_yaw = a.cp_lead_yaw + (b.cp_lead_yaw - a.cp_lead_yaw) * t;
    r.cp_lead_pitch = a.cp_lead_pitch + (b.cp_lead_pitch - a.cp_lead_pitch) * t;""")

# 5. Wire cp_engine::poll() and match_streamline_camera() into hooks.cpp.
cp_after("hooks.cpp", '#include "camera.h"', '#include "cp_engine.h"')
edit("hooks.cpp", "    camera::on_constants(c);\n\n    static std::atomic<int> logged{0};",
"""    if (c.orientation_ok) {
        int cp_mode = 0;
        if (cp_engine::match_streamline_camera(c.fwd, c.right, c.pos, c.position_ok,
                                               c.cp_lead_yaw, c.cp_lead_pitch, c.cp_handed_qpc, cp_mode)) {
            c.cp_has_lead = (c.cp_lead_yaw != 0.0f || c.cp_lead_pitch != 0.0f);
        }
    }
    camera::on_constants(c);

    static std::atomic<int> logged{0};""")
cp_after("hooks.cpp", "    update_dlss_folder();", "    cp_engine::poll();")

# 6. Wire Draw Ahead lead cancellation, live ADS zoom sensitivity, reach timing,
#    and lag-free fractional HDR10 HUD compositing into warp.cpp & shaders.h.
cp_after("warp.cpp", '#include "cp_encoding.h"', '#include "cp_engine.h"')
cp_after("warp.cpp", "                    g_fg.prev.vfov = c.vfov;", "                    g_fg.prev.aspect = c.aspect;")

# Non-FG mouse_view cancels Draw Ahead lead cleanly too.
edit("warp.cpp",
"""    v.yaw = float(x - c.ref_x) * c.yaw_per_count;
    v.pitch = float(y - c.ref_y) * c.pitch_per_count;""",
"""    v.yaw = float(x - c.ref_x) * c.yaw_per_count - (c.base.ok ? c.base.cp_lead_yaw : 0.0f);
    v.pitch = float(y - c.ref_y) * c.pitch_per_count - (c.base.ok ? c.base.cp_lead_pitch : 0.0f);""")

# Add f.cp_hud for extracted premultiplied HUD + fractional alpha, and cap g_tags_cp to 4 slots (saves ~158 MB VRAM).
warp("    ComPtr<ID3D12Resource> cp_color,cp_mode;", "    ComPtr<ID3D12Resource> cp_color,cp_hud,cp_mode;\n    bool frac_hud_ok=false;")
warp("    for (int k = kTagRing; k < kTagRing + kSlots; ++k) {",
"""    const int cp_cap = (&ring == &g_tags_cp) ? 4 : kSlots;
    for (int k = kTagRing; k < kTagRing + cp_cap; ++k) {""")

# Pass Latewarp.Backbuffer when supplied (fractional HUD path, matching chasmlol).
edit("warp.cpp", "    ID3D12Resource* ui = nullptr;\n    ID3D12Resource* depth = nullptr;",
     "    ID3D12Resource* backbuffer = nullptr;\n    ID3D12Resource* ui = nullptr;\n    ID3D12Resource* depth = nullptr;")
warp('    p->Set("Latewarp.Backbuffer", static_cast<ID3D12Resource*>(nullptr));',
     '    p->Set("Latewarp.Backbuffer", in.backbuffer);')
warp('    set_subrect(p, "Latewarp.Backbuffer", 0u, 0u);',
     '    set_subrect(p, "Latewarp.Backbuffer", in.backbuffer ? in.w : 0u, in.backbuffer ? in.h : 0u);')

# Bind f.cp_hud at u2 (kCpUav + 2) and pass hud_threshold into kCPScene.
warp("""    write_uav(p.base+kCpUav,f.cp_color.Get(),kWarpFormat);
    write_uav_raw(p.base+kCpUav+1,probe ? f.cp_mode.Get() : nullptr,4);
    barrier(L,f.cp_color.Get(),kNpsr,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);""",
"""    write_uav(p.base+kCpUav,f.cp_color.Get(),kWarpFormat);
    write_uav_raw(p.base+kCpUav+1,probe ? f.cp_mode.Get() : nullptr,4);
    write_uav(p.base+kCpUav+2,f.cp_hud.Get(),kWarpFormat);
    barrier(L,f.cp_color.Get(),kNpsr,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    barrier(L,f.cp_hud.Get(),kAllSrv,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);""")

cp_after("warp.cpp", "    UINT args[4]={p.w,p.h,1,0};",
"""    const float threshold=std::max(0.004f,g_settings.hud_threshold);
    std::memcpy(&args[3],&threshold,4);""")

cp_after("warp.cpp", "    barrier(L,f.cp_color.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,kNpsr);",
         "    barrier(L,f.cp_hud.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,kAllSrv);")

# Coverage pass: mode 4 uses probed fractional alpha; mode 1 (general FG difference) writes fractional HUD to f.cp_hud.
warp("""        const uint32_t mode = native ? (p.alpha_only ? 3u : 2u) : g_fg.on ? 1u : 0u;""",
"""        const uint32_t mode = p.cp_src ? 4u : native ? (p.alpha_only ? 3u : 2u) : g_fg.on ? 1u : 0u;
        bool write_frac_hud = false;
        if (mode == 1u) {
            if (!f.cp_hud)
                f.cp_hud = make_texture(f.w, f.h, kWarpFormat, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                        kAllSrv, L"Extracted HUD layer");
            if (f.cp_hud) {
                write_uav(base + kCovUav + 0, f.cp_hud.Get(), kWarpFormat);
                barrier(L, f.cp_hud.Get(), kAllSrv, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                write_frac_hud = true;
            }
        }""")
warp("""        L->SetPipelineState(g_dev.pso_coverage.Get());
        L->SetComputeRoot32BitConstants(0, 8, &c, 0);
        L->SetComputeRootDescriptorTable(1, gpu_at(base + kCovSrv));
        L->SetComputeRootDescriptorTable(2, gpu_at(base + kCovUav));
        L->Dispatch(gx, gy, 1);""",
"""        L->SetPipelineState(g_dev.pso_coverage.Get());
        L->SetComputeRoot32BitConstants(0, 8, &c, 0);
        L->SetComputeRootDescriptorTable(1, gpu_at(base + kCovSrv));
        L->SetComputeRootDescriptorTable(2, gpu_at(base + kCovUav));
        L->Dispatch(gx, gy, 1);
        if (write_frac_hud) barrier(L, f.cp_hud.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kAllSrv);
        if (g_fg.on) f.frac_hud_ok = write_frac_hud || (mode == 4u);""")
warp("            f.last_ui_ok = f.previous_ok = f.color_ok = false;", "            f.last_ui_ok = f.previous_ok = f.color_ok = f.frac_hud_ok = false;")
warp("            f.last_ui_ok = f.previous_ok = false;", "            f.last_ui_ok = f.previous_ok = f.frac_hud_ok = false;")
cp_after("warp.cpp", "        f.cp_active=cp_enabled;", "        f.frac_hud_ok=false;")

# Update kCPScene, kCoverage, kNearMask, and ps_compose in shaders.h.
edit("shaders.h", "uint reservedWord;", "float pin_threshold;")
edit("shaders.h", "RWByteAddressBuffer decision : register(u1);",
     "RWByteAddressBuffer decision : register(u1);\nRWTexture2D<float4> hud_out : register(u2);")
edit("shaders.h",
"""    // Rejected pairs yield zero difference, so no UI is pinned.
    float3 rgb=mode==255 ? finished.Load(int3(id.xy,0)).rgb :
        encodeScene(scene.Load(int3(id.xy,0)).rgb,mode);
    converted[id.xy]=float4(rgb,1);""",
"""    // Rejected pairs yield zero difference, so no UI is pinned.
    float3 fin=finished.Load(int3(id.xy,0)).rgb;
    float3 rgb=mode==255 ? fin : encodeScene(scene.Load(int3(id.xy,0)).rgb,mode);
    float alpha=0;
    float3 hud_rgb=0;
    if (mode!=255) {
        // Fractional HUD coverage (after chasmlol COVER_SOURCE) + exact premultiplied HUD extraction.
        float3 b=saturate(fin), h=saturate(rgb);
        float3 lit=(b-h)/max(1.0-h,1.0/255.0);
        float3 dimmed=(h-b)/max(h,1.0/255.0);
        float3 each=max(lit,dimmed);
        float3 apart=abs(b-h);
        float gap=max(apart.r,max(apart.g,apart.b));
        alpha=saturate(max(each.r,max(each.g,each.b)))*smoothstep(1.5/255.0,max(4.0/255.0,pin_threshold),gap);
        if (alpha>0.001) {
            hud_rgb=saturate(fin-(1.0-alpha)*rgb);
        } else {
            float3 add_d=max(0.0,fin-rgb);
            float add_g=max(add_d.r,max(add_d.g,add_d.b));
            hud_rgb=add_d*smoothstep(2.0/255.0,6.0/255.0,add_g);
        }
    }
    converted[id.xy]=float4(rgb,alpha);
    hud_out[id.xy]=float4(hud_rgb,alpha);""")

# Cooperative shared-memory tile loader and fractional HUD extraction for all modes in kCoverage.
cp_after("shaders.h", "groupshared uint g_count;", """groupshared uint cp_tile[576];
void extract_hud(float3 fin, float3 clean, float thresh, out float3 hud_rgb, out float alpha) {
    const float peak = max(1.0, max(max(fin.r, max(fin.g, fin.b)), max(clean.r, max(clean.g, clean.b))));
    const float3 b = max(fin, 0.0) / peak;
    const float3 h = max(clean, 0.0) / peak;
    const float3 lit = (b - h) / max(1.0 - h, 1.0 / 255.0);
    const float3 dimmed = (h - b) / max(h, 1.0 / 255.0);
    const float3 each = max(lit, dimmed);
    const float3 apart = abs(b - h);
    const float gap = max(apart.r, max(apart.g, apart.b));
    alpha = saturate(max(each.r, max(each.g, each.b))) * smoothstep(1.5 / 255.0, max(4.0 / 255.0, thresh), gap);
    if (alpha > 0.001) {
        hud_rgb = max(0.0, fin - (1.0 - alpha) * clean);
    } else {
        const float3 add_d = max(0.0, fin - clean);
        const float add_g = max(add_d.r, max(add_d.g, add_d.b)) / peak;
        hud_rgb = add_d * smoothstep(2.0 / 255.0, 6.0 / 255.0, add_g);
    }
}""")
edit("shaders.h", """    if (gi == 0) g_count = 0;
    GroupMemoryBarrierWithGroupSync();
    if (id.x < size.x && id.y < size.y)
    {
        const int r = (int)radius;
        const int2 hi = int2(size) - 1;
        float a = 0;
        [loop] for (int y = -r; y <= r; ++y)
        {
            [loop] for (int x = -r; x <= r; ++x)
            {
                const int2 p = clamp(int2(id.xy) + int2(x, y), int2(0, 0), hi);
                [branch] if (mode >= 2) {
                    const float4 sample_ui = tagged_ui.Load(int3(p, 0));
                    if ((mode == 3 ? sample_ui.r : sample_ui.a) > 0.01) a = 1;
                } else {
                    const float3 c = frame.Load(int3(p, 0)).rgb;
                    const float3 h = hudless.Load(int3(p, 0)).rgb;
                    const float3 d = abs(c - h);
                    const float scale = max(1.0, max(h.r, max(h.g, h.b)));  // relative above 1 (scRGB HDR)
                    if (max(d.r, max(d.g, d.b)) > threshold * scale) a = 1;
                }
            }
        }
        if (mode == 0)
            ui[id.xy] = float4(frame.Load(int3(id.xy, 0)).rgb * a, a);
        else
            coverage[id.xy] = a;
        if (a > 0) InterlockedAdd(g_count, 1);
    }""",
"""    if (gi == 0) g_count = 0;
    const uint span = 16 + 2 * radius;
    const int2 origin = int2(id.xy) - int2(gi % 16, gi / 16) - int(radius);
    const int2 hi = int2(size) - 1;
    for (uint n = gi; n < span * span; n += 256) {
        const int2 at = clamp(origin + int2(n % span, n / span), int2(0, 0), hi);
        uint hit = 0u;
        [branch] if (mode == 4) {
            hit = hudless.Load(int3(at, 0)).a > 0.005 ? 1u : 0u;
        } else if (mode >= 2) {
            const float4 sample_ui = tagged_ui.Load(int3(at, 0));
            hit = (mode == 3 ? sample_ui.r : sample_ui.a) > 0.01 ? 1u : 0u;
        } else {
            const float3 c = frame.Load(int3(at, 0)).rgb;
            const float3 h = hudless.Load(int3(at, 0)).rgb;
            const float3 d = abs(c - h);
            const float scale = max(1.0, max(h.r, max(h.g, h.b)));  // relative above 1 (scRGB HDR)
            hit = max(d.r, max(d.g, d.b)) > threshold * scale ? 1u : 0u;
        }
        cp_tile[n] = hit;
    }
    GroupMemoryBarrierWithGroupSync();
    if (id.x < size.x && id.y < size.y)
    {
        const int r = (int)radius;
        float a = 0;
        [loop] for (int y = -r; y <= r; ++y)
        {
            [loop] for (int x = -r; x <= r; ++x)
            {
                if (cp_tile[uint(int(gi / 16) + y + r) * span + uint(int(gi % 16) + x + r)] != 0) a = 1;
            }
        }
        if (mode <= 1) {
            float3 hud_rgb = 0;
            float alpha = 0;
            extract_hud(frame.Load(int3(id.xy, 0)).rgb, hudless.Load(int3(id.xy, 0)).rgb, threshold, hud_rgb, alpha);
            ui[id.xy] = float4(hud_rgb, alpha);
        }
        if (mode != 0)
            coverage[id.xy] = a;
        if (a > 0) InterlockedAdd(g_count, 1);
    }""")

# Configurable 0-8 px separable shared-memory dilation + dynamic per-weapon UV box & depth limit in kNearMask.
warp("""    if (!p.masked && !g_settings.weapon_mask && g_settings.near_exclude > 0.0f && p.depth_source != DepthSource::none &&
        first_person()) {
        write_srv(base + kMaskSrv + 0, depth_target, kWarpDepthFormat);
        struct {
            uint32_t w, h;
            float near_o, far_o, limit;
            uint32_t pad[3];
        } c{p.w, p.h, p.near_o, p.far_o, g_settings.near_exclude, {0, 0, 0}};
        L->SetPipelineState(g_dev.pso_near_mask.Get());
        L->SetComputeRoot32BitConstants(0, 8, &c, 0);
        L->SetComputeRootDescriptorTable(1, gpu_at(base + kMaskSrv));
        L->SetComputeRootDescriptorTable(2, gpu_at(base + kMaskUav));
        barrier(L, mask_target, kAllSrv, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        L->Dispatch(gx, gy, 1);
        barrier(L, mask_target, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kAllSrv);
        p.masked = true;
    }""",
"""    if (!p.masked && !g_settings.weapon_mask && g_settings.near_exclude > 0.0f && p.depth_source != DepthSource::none &&
        first_person()) {
        float wb_u0 = 0.0f, wb_v0 = 0.0f, wb_u1 = 1.0f, wb_v1 = 1.0f;
        float wb_limit = g_settings.near_exclude;
        bool wb_empty = false;
        const float vfov = (p.cam_match && p.cam.vfov > 0.05f && p.cam.vfov < 3.0f) ? p.cam.vfov : 1.22f;
        const float asp = p.h > 0 ? float(p.w) / float(p.h) : (16.0f / 9.0f);
        if (!cp_engine::weapon_bounds(vfov, asp, g_settings.near_exclude, wb_u0, wb_v0, wb_u1, wb_v1, wb_limit, wb_empty)) {
            wb_u0 = 0.0f; wb_v0 = 0.0f; wb_u1 = 1.0f; wb_v1 = 1.0f;
            wb_limit = g_settings.near_exclude;
            wb_empty = false;
        }
        if (!wb_empty) {
            write_srv(base + kMaskSrv + 0, depth_target, kWarpDepthFormat);
            struct {
                uint32_t w, h;
                float near_o, far_o, limit;
                uint32_t radius, pad0, pad1;
                float u0, v0, u1, v1;
            } c{p.w, p.h, p.near_o, p.far_o, wb_limit,
                uint32_t(std::clamp(g_settings.near_exclude_dilate, 0, 8)), 0, 0,
                wb_u0, wb_v0, wb_u1, wb_v1};
            L->SetPipelineState(g_dev.pso_near_mask.Get());
            L->SetComputeRoot32BitConstants(0, 12, &c, 0);
            L->SetComputeRootDescriptorTable(1, gpu_at(base + kMaskSrv));
            L->SetComputeRootDescriptorTable(2, gpu_at(base + kMaskUav));
            barrier(L, mask_target, kAllSrv, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            L->Dispatch(gx, gy, 1);
            barrier(L, mask_target, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kAllSrv);
            p.masked = true;
        }
    }""")
edit("shaders.h",
"""cbuffer Params : register(b0) { uint2 size; float near_o; float far_o; float limit; uint3 unused; };
Texture2D<float> depth : register(t0);
RWTexture2D<float> mask : register(u0);
[RootSignature(RS)]
[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= size.x || id.y >= size.y) return;
    const float d = depth.Load(int3(id.xy, 0));
    const float k = 1.0 - d * (far_o - near_o) / far_o;
    const float w = k > 1e-6 ? near_o / k : far_o;
    mask[id.xy] = w < limit ? 1.0 : 0.0;
}""",
"""cbuffer Params : register(b0) { uint2 size; float near_o; float far_o; float limit; uint radius; uint2 unused; float4 uv_box; };
Texture2D<float> depth : register(t0);
RWTexture2D<float> mask : register(u0);
groupshared uint near_tile[32][32];
groupshared uint near_horiz[32][16];
uint is_near_px(int2 p)
{
    const float2 uv = (float2(p) + 0.5) / float2(size);
    if (uv.x < uv_box.x || uv.x > uv_box.z || uv.y < uv_box.y || uv.y > uv_box.w) return 0u;
    const float d = depth.Load(int3(p, 0));
    const float q = 1.0 - d * (far_o - near_o) / far_o;
    const float w = q > 1e-6 ? near_o / q : far_o;
    return w < limit ? 1u : 0u;
}
[RootSignature(RS)]
[numthreads(16, 16, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 tid : SV_GroupThreadID, uint gi : SV_GroupIndex)
{
    const uint r = min(radius, 8u);
    [branch] if (r == 0u) {
        if (all(id.xy < size)) mask[id.xy] = is_near_px(int2(id.xy)) ? 1.0 : 0.0;
        return;
    }
    const uint span = 16u + 2u * r;
    const int2 hi = int2(size) - 1;
    for (uint i = gi; i < span * span; i += 256u) {
        const int2 k = int2(i % span, i / span);
        const int2 p = clamp(int2(group.xy * 16) + k - int(r), int2(0, 0), hi);
        near_tile[k.y][k.x] = is_near_px(p);
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint row = tid.y; row < span; row += 16u) {
        uint h = 0u;
        for (uint dx = 0u; dx <= 2u * r; ++dx) h |= near_tile[row][tid.x + dx];
        near_horiz[row][tid.x] = h;
    }
    GroupMemoryBarrierWithGroupSync();
    if (any(id.xy >= size)) return;
    uint keep = 0u;
    for (uint dy = 0u; dy <= 2u * r; ++dy) keep |= near_horiz[tid.y + dy][tid.x];
    mask[id.xy] = keep ? 1.0 : 0.0;
}""")

# Fractional HUD compositing + generated-frame translucent background recovery in ps_compose.
edit("shaders.h",
"""    const float4 m = warped.Load(p);
    float a = 0;""",
"""    const float4 m = warped.Load(p);
    [branch] if ((mask_flags & 4u) != 0u) {
        const bool valid = mask_count[mask_slot] <= max_hud_pixels;
        const float3 clean = ui.Load(p).rgb;
        if (!valid) {
            if ((mask_flags & 1u) != 0u && mask_count[mask_slot ^ 1] <= max_hud_pixels) {
                const float pa = marker_hud.Load(p).r;
                Composed fb;
                fb.color = float4(lerp(m.rgb, clean, pa), 1.0);
                fb.ui = float4(m.rgb * pa, pa);
                return fb;
            }
            if ((mask_flags & 2u) != 0u) {
                Composed original;
                original.color = original.ui = float4(m.rgb, 1.0);
                return original;
            }
        }
        const float4 hud_layer = valid ? prior_or_scene.Load(p) : float4(0, 0, 0, 0);
        const float alpha = saturate(hud_layer.a);
        float3 scene = m.rgb;
        if (valid) {
            if ((mask_flags & 8u) != 0u) {
                scene = clean;
            } else if (alpha > 0.001 || any(hud_layer.rgb > 0.001) || mask.Load(p) > 0.5) {
                const float3 rec = max(0.0, (m.rgb - hud_layer.rgb) / max(1.0 - alpha, 0.25));
                scene = lerp(rec, clean, smoothstep(0.60, 0.85, alpha));
            }
        }
        const float3 ui_rgb = ((mask_flags & 256u) == 0u && valid)
            ? lerp(hud_layer.rgb, m.rgb, smoothstep(0.95, 0.999, alpha))
            : hud_layer.rgb;
        Composed o;
        o.color = float4(scene, 1.0);
        o.ui = float4(ui_rgb, alpha);
        return o;
    }
    float a = 0;""")

# Pass extra mask_flags bits (4u = frac_hud, 8u = real_hudless) via set_blit_params and bind f.cp_hud (already kAllSrv).
warp("""void set_blit_params(ID3D12GraphicsCommandList* L, uint32_t view, uint32_t convert, uint32_t w, uint32_t h, ID3D12Resource* matrix,
                     D3D12_GPU_DESCRIPTOR_HANDLE table, bool hud_limit = true, uint32_t mask_slot = 0, bool previous = false,
                     bool protect_repeats = false) {
    struct {
        uint32_t view, convert;
        float w, h, strength;
        uint32_t max_hud_pixels, slot, mask_flags;
    } c{view, convert, float(w), float(h), std::clamp(g_settings.edge_blur, 0.0f, 2.0f),
        hud_limit ? uint32_t(w * h * std::clamp(g_settings.hud_max_coverage, 0.0f, 1.0f)) : 0xFFFFFFFFu, mask_slot,
        uint32_t(previous) | (protect_repeats ? 2u : 0u)};""",
"""void set_blit_params(ID3D12GraphicsCommandList* L, uint32_t view, uint32_t convert, uint32_t w, uint32_t h, ID3D12Resource* matrix,
                     D3D12_GPU_DESCRIPTOR_HANDLE table, bool hud_limit = true, uint32_t mask_slot = 0, bool previous = false,
                     bool protect_repeats = false, uint32_t extra_flags = 0) {
    struct {
        uint32_t view, convert;
        float w, h, strength;
        uint32_t max_hud_pixels, slot, mask_flags;
    } c{view, convert, float(w), float(h), std::clamp(g_settings.edge_blur, 0.0f, 2.0f),
        hud_limit ? uint32_t(w * h * std::clamp(g_settings.hud_max_coverage, 0.0f, 1.0f)) : 0xFFFFFFFFu, mask_slot,
        uint32_t(previous) | (protect_repeats ? 2u : 0u) | extra_flags};""")

warp("    write_srv(table + 4, previous ? f.previous_ui.Get() : nullptr, kMaskFormat);",
"""    const bool cp_frac = f.cp_active && f.cp_hud != nullptr;
    const bool frac_hud = (f.cp_active || (f.frac_hud_ok && !f.native_ui)) && f.cp_hud != nullptr;
    const bool real_hudless = p.cp_src != nullptr;
    write_srv(table + 4, frac_hud ? f.cp_hud.Get() : previous ? f.previous_ui.Get() : nullptr,
              frac_hud ? kWarpFormat : kMaskFormat);""")
warp("    set_blit_params(L, 0, 0, p.w, p.h, p.slot->matrix.Get(), gpu_at(table), !f.native_ui, f.mask_slot, previous, g_overlay_mode);",
     "    set_blit_params(L, 0, 0, p.w, p.h, p.slot->matrix.Get(), gpu_at(table), !f.native_ui, f.mask_slot, previous, g_overlay_mode, frac_hud ? (4u | (real_hudless ? 8u : 0u)) : 0u);")

# Pass Backbuffer to Latewarp on fractional HUD composed frames so Latewarp blends fractional UIColorAlpha cleanly.
cp_after("warp.cpp", "    in.hudless = composed ? f.gen.Get() : p.hud_used ? p.hudless : f.bb_copy.Get();",
         "    in.backbuffer = (composed && (f.cp_active || (f.frac_hud_ok && !f.native_ui)) && f.cp_hud) ? f.bb_copy.Get() : nullptr;")

# Use live ADS-zoom-adjusted sensitivity in make_cam when Cyberpunk look hook is active.
warp("""    float yaw = 0.0f, pitch = 0.0f;
    const char* source = "";
    camera::sensitivity(yaw, pitch, &source);""",
"""    float yaw = 0.0f, pitch = 0.0f;
    const char* source = "";
    if (cp_engine::live_sensitivity(yaw, pitch)) {
        source = "Cyberpunk live look";
    } else {
        camera::sensitivity(yaw, pitch, &source);
    }""")

# FreshMouse: allow live look sensitivity immediately and cancel Draw Ahead lead identically!
warp("""            camera::follows_mouse() == 1 &&
            (!g_settings.sens_auto || camera::measured().yaw_ok)) {""",
"""            camera::follows_mouse() == 1 &&
            (!g_settings.sens_auto || camera::measured().yaw_ok ||
             std::strcmp(st.sens_source, "Cyberpunk live look") == 0)) {""")

warp("""                ref.to_marker_yaw = motion.yaw;
                ref.to_marker_pitch = motion.pitch;""",
"""                ref.to_marker_yaw = motion.yaw - end.cp_lead_yaw;
                ref.to_marker_pitch = motion.pitch - end.cp_lead_pitch;""")

warp("""                    ref.group_yaw = group_motion.yaw;
                    ref.group_pitch = group_motion.pitch;""",
"""                    ref.group_yaw = group_motion.yaw - (end.cp_lead_yaw - g_fg.prev.base.cp_lead_yaw);
                    ref.group_pitch = group_motion.pitch - (end.cp_lead_pitch - g_fg.prev.base.cp_lead_pitch);""")

# Keep Draw Ahead armed while Frame Warp is actively warping and update reach latency on real frames.
cp_after("warp.cpp", "    const bool warped = !big_ui && timed && evaluate_latewarp(L, in);",
         "    if (warped) cp_engine::note_warp_active(qpc_now(), (p.cam_match == 2 && (!g_fg.on || g_fg.cadence.original())) ? p.cam.cp_handed_qpc : 0);")

# Pause Frame Warp cleanly while driving in Cyberpunk 2077 (avoids vehicle camera parallax/interior shake).
cp_after("warp.cpp", "const char* skip_reason(bool foreground) {\n    const bool testing = g_settings.test_yaw != 0.0f;",
         """    const bool driving=!testing && cp_engine::is_driving();
    if(cp_engine::update_marker_capture(driving)) {
        g_frame.markerValid=false;
        g_frame.splitHistory=false;
    }""")
cp_after("warp.cpp", "    if (!testing && camera_ignores_mouse()) return camera::follow_reason();",
         '    if (driving) return "paused: driving (Cyberpunk 2077)";\n    if (!testing && cp_engine::is_camera_animated()) return "paused: camera animation (Cyberpunk 2077)";')

# Preserve last HUD status in the ReShade panel when Cyberpunk 2077 enhancements are active even if generic hud_enable is OFF.
warp("if (g_settings.hud_enable && g_status.fg_on == g_fg.on && overlay_mode == g_status.overlay_mode) {",
     "if ((g_settings.hud_enable || (g_settings.cp_hud && g_fg.on && !overlay_mode)) && g_status.fg_on == g_fg.on && overlay_mode == g_status.overlay_mode) {")
