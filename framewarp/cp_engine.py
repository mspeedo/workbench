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
for name in ["cp_engine_math.h", "cp_engine_probe.h", "cp_engine.h", "cp_engine.cpp"]:
    Path("src/" + name).write_text(insert(name), encoding="utf-8")

cp_after("../CMakeLists.txt", "    src/settings.cpp", "    src/cp_engine.cpp")
edit("../CMakeLists.txt",
     "    src/camera.cpp src/hooks.cpp src/input_client.cpp src/overlay.cpp src/settings.cpp)",
     "    src/camera.cpp src/cp_engine.cpp src/hooks.cpp src/input_client.cpp src/overlay.cpp src/settings.cpp)")

# 2. Settings & INI persistence (nested under Game-specific -> Cyberpunk 2077).
cp_after("settings.h", "    bool cp_hud = false;",
"""    float cp_draw_ahead = 1.00f;
    bool cp_gun_still = true;
    bool cp_sight_fill = true;
    bool cp_world_markers = true;
    bool cp_native_look = true;""")
cp_after("settings.cpp", '    f("Cyberpunk2077HUD", s.cp_hud);',
"""    f("CyberpunkDrawAhead", s.cp_draw_ahead);
    f("CyberpunkGunStill", s.cp_gun_still);
    f("CyberpunkSightFill", s.cp_sight_fill);
    f("CyberpunkWorldMarkers", s.cp_world_markers);
    f("CyberpunkNativeLook", s.cp_native_look);""")
cp_after("settings.cpp", "    s.fg_max_ms = std::clamp(s.fg_max_ms, 0, 17);",
         "    s.cp_draw_ahead = std::clamp(s.cp_draw_ahead, 0.0f, 1.5f);")

# 3. Lifecycle and Game-specific -> Cyberpunk 2077 UI in main.cpp.
cp_after("main.cpp", '#include "camera.h"', '#include "cp_engine.h"')
edit("main.cpp", "            hooks::shutdown();", "            cp_engine::shutdown();\n            hooks::shutdown();")
edit("main.cpp", "    hud::on_present(g_warp.present_count());",
     "    if (cp_engine::tick_probe()) hud::request_trace();\n    hud::on_present(g_warp.present_count());")

# During the D3D12 trace only (zero overhead when not tracing), trace 6 frames (catches real frames under 4x MFG)
# and split draw runs on pipeline switches so ReShade.log shows every distinct PSO pass on screen-sized targets.
edit("hud_capture.cpp", "constexpr uint64_t kTraceFrames = 2;", "constexpr uint64_t kTraceFrames = 6;")
edit("hud_capture.cpp",
"""    ListState& s = list_state(cmd);
    s.pipeline = pipe.handle;""",
"""    ListState& s = list_state(cmd);
    if (s.run_draws && s.pipeline != pipe.handle) {
        const uint64_t keep_res = s.run_res;
        const uint64_t keep_frame = s.run_frame;
        flush_run(s);
        s.run_res = keep_res;
        s.run_frame = keep_frame;
    }
    s.pipeline = pipe.handle;""")

# Replace the Game-specific -> Cyberpunk 2077 UI block with unified master toggle, preset button, and engine controls.
edit("main.cpp",
'''    if (ImGui::CollapsingHeader("Game-specific", 0)) {
        changed(ImGui::Checkbox("Cyberpunk 2077 HUD fix (experimental)", &s.cp_hud));
        ImGui::SetItemTooltip("HDR10 with Frame Generation in the game's frames. Matches the temporary FP16 scene to the real picture and reuses the mask during interpolation. Overrides the generic HUD switches.");
        if (s.cp_hud) ImGui::TextWrapped("Check Advanced > Debug > Tint the HUD. Look for CP2077 HUD in ReShade.log for matching and conversion results.");
    }''',
'''    if (ImGui::CollapsingHeader("Game-specific", 0)) {
        changed(ImGui::Checkbox("Cyberpunk 2077 enhancements", &s.cp_hud));
        ImGui::SetItemTooltip("Cyberpunk 2077 (HDR10 + Frame Generation): lag-free fractional HUD compositing, engine-level Draw Ahead, weapon plane stabilization, holo sight locking, world marker warping, live ADS zoom sensitivity, and native 2.51 camera mode tracking. Inactive outside Cyberpunk2077.exe.");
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
                s.cp_draw_ahead = 1.00f;
                s.cp_gun_still = true;
                s.cp_sight_fill = true;
                s.cp_world_markers = true;
                s.cp_native_look = true;
                s.edge_blur = 1.0f;
                s.side_bars = 0;
                s.near_exclude = 1.50f;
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
                ImGui::SetTooltip("Configures every add-on option to the recommended Cyberpunk 2077 HDR10 + MFG settings (Draw Ahead 100%), turns OFF overridden generic HUD/weapon toggles, and saves Reflex2Warp.ini immediately.");
            if (cp_preset_qpc && ms_since(cp_preset_qpc) < 8000.0) {
                ImGui::TextColored(kGood, "Recommended Cyberpunk 2077 settings applied and saved.");
            }
            {
                float ahead_pct = s.cp_draw_ahead * 100.0f;
                if (ImGui::SliderFloat("Draw Ahead (reduces blur behind gun)", &ahead_pct, 0.0f, 150.0f, ahead_pct < 0.5f ? "off" : "%.0f%%", 0)) {
                    s.cp_draw_ahead = std::clamp(ahead_pct * 0.01f, 0.0f, 1.5f);
                    changed(true);
                }
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Rotates Cyberpunk's world camera ahead before rendering so the engine itself renders most of the turn, drastically shrinking disocclusion blur behind the weapon and at screen edges. 100% recommended (values above 100% can further compensate pipeline delay).");
            ImGui::BeginDisabled(s.cp_draw_ahead < 0.005f);
            changed(ImGui::Checkbox("Keep weapon steady during Draw Ahead", &s.cp_gun_still));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Restores REDengine's weapon rendering planes (plane 2 & plane 3) to the un-predicted game rotation so the gun, arms, and weapon attachments stay rock-steady while the world renders ahead.");
            ImGui::EndDisabled();
            changed(ImGui::Checkbox("Lock holo gun sights (fill sight glass)", &s.cp_sight_fill));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Fills enclosed transparent optic glass inside the near-depth gun silhouette in NoWarpMask so holographic reticles stay locked to the sight housing instead of warping with the distant wall behind the lens. Check Advanced > Debug > Show no-warp mask.");
            changed(ImGui::Checkbox("Warp world markers (pin border HUD only)", &s.cp_world_markers));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Pins only outer-border/corner 2D HUD (minimap, quest log, health, ammo, subtitles) and lets floating world markers (quest/enemy/loot icons) warp smoothly with the 3D scene across FrameWarp and MFG. Check Advanced > Debug > Tint the HUD.");
            changed(ImGui::Checkbox("Live look & ADS zoom sensitivity", &s.cp_native_look));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Reads exact per-count sensitivity and ADS zoom directly from Cyberpunk's look function.");
            const cp_engine::Status cs = cp_engine::status();
            if (cs.is_cyberpunk) {
                ImGui::TextColored(cs.frame_cam_hooked ? kGood : kWarn,
                    "Engine hooks: Draw Ahead %s | Weapon plane %s | Look %s | 2.51 Cam %s",
                    cs.frame_cam_hooked ? "OK" : "off",
                    (cs.planes_hooked && cs.gun_update_found) ? "OK" : "off",
                    cs.look_hooked ? "OK" : "off",
                    cs.native_cam_ready ? cs.cam_mode : "FP fallback");
                if (cs.frame_cam_hooked) {
                    ImGui::TextDisabled("Reach %.1f ms | Ahead frames %llu | Gun stabilized %llu | Zoom %.2fx",
                        cs.reach_ms, static_cast<unsigned long long>(cs.ahead_turned),
                        static_cast<unsigned long long>(cs.gun_held), cs.live_zoom);
                }
                if (ImGui::Button("Dump CP2077 hooks & passes (in 4s)")) cp_engine::request_probe();
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("After 4 seconds, captures 3 live rendering-plane frames and engine code to CP2077_Probe.txt (next to Cyberpunk2077.exe), plus a 6-frame per-PSO D3D12 HUD trace to ReShade.log.");
                if (cs.probe_state == 1)
                    ImGui::TextColored(kWarn, "Probe armed (%.1fs): close ReShade, ADS holo sight, look at marker & move mouse.", cs.probe_countdown);
                else if (cs.probe_state == 2)
                    ImGui::TextColored(kWarn, "Probe capturing...");
                else if (cs.probe_state == 3)
                    ImGui::TextColored(kGood, "Probe done: upload CP2077_Probe.txt + ReShade.log.");
                else if (cs.probe_state == 4)
                    ImGui::TextColored(kWarn, "Probe failed to write CP2077_Probe.txt.");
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
'''        if (s.cp_hud && s.cp_native_look && cp_engine::is_cyberpunk())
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
        ImGui::EndDisabled();
        changed(ImGui::Checkbox("Keep the first-person weapon in place (depth from DLSS)", &s.weapon_mask));
        if (s.cp_hud) { ImGui::SameLine(); ImGui::TextDisabled("(overridden by Near exclusion + Cyberpunk weapon plane)"); }
        ImGui::BeginDisabled(!s.weapon_mask);
        changed(ImGui::SliderFloat("Weapon depth", &s.weapon_depth, 0.001f, 1.0f, "%.3f", 0));
        ImGui::EndDisabled();''')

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
warp("    ComPtr<ID3D12Resource> cp_color,cp_mode;", "    ComPtr<ID3D12Resource> cp_color,cp_hud,cp_mode;")
warp("    for (int k = kTagRing; k < kTagRing + kSlots; ++k) {",
"""    const int cp_cap = (&ring == &g_tags_cp) ? 4 : kSlots;
    for (int k = kTagRing; k < kTagRing + cp_cap; ++k) {""")

# Pass Latewarp.Backbuffer when supplied (Cyberpunk fractional HUD path, matching chasmlol).
edit("warp.cpp", "    ID3D12Resource* ui = nullptr;\n    ID3D12Resource* depth = nullptr;",
     "    ID3D12Resource* backbuffer = nullptr;\n    ID3D12Resource* ui = nullptr;\n    ID3D12Resource* depth = nullptr;")
warp('    p->Set("Latewarp.Backbuffer", static_cast<ID3D12Resource*>(nullptr));',
     '    p->Set("Latewarp.Backbuffer", in.backbuffer);')
warp('    set_subrect(p, "Latewarp.Backbuffer", 0u, 0u);',
     '    set_subrect(p, "Latewarp.Backbuffer", in.backbuffer ? in.w : 0u, in.backbuffer ? in.h : 0u);')

# Allocate f.cp_hud alongside f.cp_color inside ensure_cp_scene (resting in kAllSrv).
warp("""    if (!f.cp_mode) f.cp_mode=make_buffer(4,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                        D3D12_RESOURCE_STATE_COMMON,L"CP2077 colour match");
    return f.cp_color && f.cp_mode;""",
"""    if (!f.cp_hud) f.cp_hud=make_texture(f.w,f.h,kWarpFormat,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                         kAllSrv,L"CP2077 extracted HUD layer");
    if (!f.cp_mode) f.cp_mode=make_buffer(4,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                        D3D12_RESOURCE_STATE_COMMON,L"CP2077 colour match");
    return f.cp_color && f.cp_hud && f.cp_mode;""")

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
    std::memcpy(&args[3],&threshold,4);
    const UINT border_flag=g_settings.cp_world_markers ? 256u : 0u;""")
warp("    if (!probe) args[2]=cached+2;",
     "    if (!probe) args[2]=(cached+2)|border_flag;")
warp("        L->SetComputeRoot32BitConstant(0,0,2);",
     "        L->SetComputeRoot32BitConstant(0,border_flag,2);")

cp_after("warp.cpp", "    barrier(L,f.cp_color.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,kNpsr);",
         "    barrier(L,f.cp_hud.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,kAllSrv);")

# Coverage pass: mode 4 uses cooperative 16x16 tile loader testing fractional alpha > 0.005.
warp("const uint32_t mode = native ?", "const uint32_t mode = p.cp_src ? 4u : native ?")

# Update kCPScene, kCoverage, kNearMask, and ps_compose in shaders.h.
edit("shaders.h", "uint reservedWord;", "float pin_threshold;")
edit("shaders.h", "RWByteAddressBuffer decision : register(u1);",
     "RWByteAddressBuffer decision : register(u1);\nRWTexture2D<float4> hud_out : register(u2);")
edit("shaders.h",
"""    uint mode=probe-2;
    [branch] if (probe==0) mode=decision.Load(0)&255u;
    // Rejected pairs yield zero difference, so no UI is pinned.
    float3 rgb=mode==255 ? finished.Load(int3(id.xy,0)).rgb :
        encodeScene(scene.Load(int3(id.xy,0)).rgb,mode);
    converted[id.xy]=float4(rgb,1);""",
"""    const bool border_only=(probe&256u)!=0u;
    const uint pmode=probe&255u;
    uint mode=pmode-2;
    [branch] if (pmode==0) mode=decision.Load(0)&255u;
    // Rejected pairs yield zero difference, so no UI is pinned.
    float3 fin=finished.Load(int3(id.xy,0)).rgb;
    float3 rgb=mode==255 ? fin : encodeScene(scene.Load(int3(id.xy,0)).rgb,mode);
    float alpha=0;
    float3 hud_rgb=0;
    bool pin_pixel=true;
    if (border_only) {
        const float2 uv=(float2(id.xy)+0.5)/float2(dims);
        const float aspect=float(dims.x)/max(float(dims.y),1.0);
        const float dx_l=uv.x*aspect;
        const float dx_r=(1.0-uv.x)*aspect;
        const float dx_c=abs(uv.x-0.5)*aspect;
        // Aspect-normalized 2D HUD margins (minimap/quest log, health/RAM, phone/slots, ammo, subtitles, top banner).
        pin_pixel=(dx_l<0.58 && uv.y<0.17) ||
                  (dx_r<0.46 && uv.y<0.42) ||
                  (dx_l<0.48 && uv.y>0.74) ||
                  (dx_r<0.52 && uv.y>0.72) ||
                  (uv.y>0.80) ||
                  (dx_c<0.42 && uv.y<0.13);
    }
    if (mode!=255 && pin_pixel) {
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

# Cooperative shared-memory tile loader in kCoverage for mode 4 (Cyberpunk fractional alpha).
cp_after("shaders.h", "groupshared uint g_count;", "groupshared uint cp_tile[576];")
edit("shaders.h", "    if (gi == 0) g_count = 0;\n    GroupMemoryBarrierWithGroupSync();",
"""    if (gi == 0) g_count = 0;
    uint span = 16 + 2 * radius;
    if (mode == 4) {
        int2 origin = int2(id.xy) - int2(gi % 16, gi / 16) - int(radius);
        for (uint n = gi; n < span * span; n += 256) {
            int2 at = clamp(origin + int2(n % span, n / span), int2(0, 0), int2(size) - 1);
            cp_tile[n] = hudless.Load(int3(at, 0)).a > 0.005 ? 1u : 0u;
        }
    }
    GroupMemoryBarrierWithGroupSync();""")
edit("shaders.h", "                [branch] if (mode >= 2) {",
"""                [branch] if (mode == 4) {
                    if (cp_tile[uint(int(gi / 16) + y + r) * span + uint(int(gi % 16) + x + r)] != 0) a = 1;
                } else if (mode >= 2) {""")

# Fill enclosed transparent sight-glass apertures inside near-depth gun metal in kNearMask (unused.x == 1).
edit("shaders.h",
"""    const float d = depth.Load(int3(id.xy, 0));
    const float k = 1.0 - d * (far_o - near_o) / far_o;
    const float w = k > 1e-6 ? near_o / k : far_o;
    mask[id.xy] = w < limit ? 1.0 : 0.0;""",
"""    const float d0 = depth.Load(int3(id.xy, 0));
    const float k0 = 1.0 - d0 * (far_o - near_o) / far_o;
    const float w0 = k0 > 1e-6 ? near_o / k0 : far_o;
    bool near_hit = w0 < limit;
    [branch] if (!near_hit && unused.x != 0u) {
        const float2 uv = (float2(id.xy) + 0.5) / float2(size);
        const float aspect = float(size.x) / max(float(size.y), 1.0);
        const float dx_c = abs(uv.x - 0.5) * aspect;
        if (dx_c < 0.36 && uv.y > 0.14 && uv.y < 0.90) {
            const int step = max(1, int(size.y / 360));
            const int max_s = 48;
            int hit_l = 0, hit_r = 0, hit_d = 0;
            [loop] for (int i = 1; i <= max_s; ++i) {
                int2 q = clamp(int2(id.xy) - int2(i * step, 0), int2(0, 0), int2(size) - 1);
                float dq = depth.Load(int3(q, 0));
                float kq = 1.0 - dq * (far_o - near_o) / far_o;
                if ((kq > 1e-6 ? near_o / kq : far_o) < limit) { hit_l = i; break; }
            }
            if (hit_l > 0) {
                [loop] for (int i = 1; i <= max_s; ++i) {
                    int2 q = clamp(int2(id.xy) + int2(i * step, 0), int2(0, 0), int2(size) - 1);
                    float dq = depth.Load(int3(q, 0));
                    float kq = 1.0 - dq * (far_o - near_o) / far_o;
                    if ((kq > 1e-6 ? near_o / kq : far_o) < limit) { hit_r = i; break; }
                }
            }
            if (hit_l > 0 && hit_r > 0 && (hit_l + hit_r) <= 72) {
                [loop] for (int i = 1; i <= max_s; ++i) {
                    int2 q = clamp(int2(id.xy) + int2(0, i * step), int2(0, 0), int2(size) - 1);
                    float dq = depth.Load(int3(q, 0));
                    float kq = 1.0 - dq * (far_o - near_o) / far_o;
                    if ((kq > 1e-6 ? near_o / kq : far_o) < limit) { hit_d = i; break; }
                }
            }
            if (hit_l > 0 && hit_r > 0 && hit_d > 0) near_hit = true;
        }
    }
    mask[id.xy] = near_hit ? 1.0 : 0.0;""")

warp("        } c{p.w, p.h, p.near_o, p.far_o, g_settings.near_exclude, {0, 0, 0}};",
     "        } c{p.w, p.h, p.near_o, p.far_o, g_settings.near_exclude, {(g_settings.cp_hud && g_settings.cp_sight_fill && cp_engine::is_cyberpunk()) ? 1u : 0u, 0, 0}};")

# Fractional HUD compositing + generated-frame translucent background recovery in ps_compose.
edit("shaders.h",
"""    const float4 m = warped.Load(p);
    float a = 0;""",
"""    const float4 m = warped.Load(p);
    [branch] if ((mask_flags & 4u) != 0u) {
        const bool valid = mask_count[mask_slot] <= max_hud_pixels;
        const float4 hud_layer = valid ? prior_or_scene.Load(p) : float4(0, 0, 0, 0);
        const float alpha = saturate(hud_layer.a);
        const float3 clean = ui.Load(p).rgb;
        float3 scene = m.rgb;
        if (valid) {
            if ((mask_flags & 8u) != 0u) {
                const bool border_only = (mask_flags & 16u) != 0u;
                if (!border_only || alpha > 0.001 || any(hud_layer.rgb > 0.001) || mask.Load(p) > 0.5)
                    scene = clean;
            } else if (alpha > 0.001 || any(hud_layer.rgb > 0.001) || mask.Load(p) > 0.5) {
                const float3 rec = saturate((m.rgb - hud_layer.rgb) / max(1.0 - alpha, 0.25));
                scene = lerp(rec, clean, smoothstep(0.60, 0.85, alpha));
            }
        }
        Composed o;
        o.color = float4(scene, 1.0);
        o.ui = float4(hud_layer.rgb, alpha);
        return o;
    }
    float a = 0;""")

# Pass extra mask_flags bits (4u = cp_frac, 8u = cp_real, 16u = cp_border_only) via set_blit_params and bind f.cp_hud (already kAllSrv).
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
    write_srv(table + 4, cp_frac ? f.cp_hud.Get() : previous ? f.previous_ui.Get() : nullptr,
              cp_frac ? kWarpFormat : kMaskFormat);""")
warp("    set_blit_params(L, 0, 0, p.w, p.h, p.slot->matrix.Get(), gpu_at(table), !f.native_ui, f.mask_slot, previous, g_overlay_mode);",
     "    set_blit_params(L, 0, 0, p.w, p.h, p.slot->matrix.Get(), gpu_at(table), !f.native_ui, f.mask_slot, previous, g_overlay_mode, cp_frac ? (4u | (p.cp_src ? 8u : 0u) | (g_settings.cp_world_markers ? 16u : 0u)) : 0u);")

# Pass Backbuffer to Latewarp on Cyberpunk HDR10 composed frames so Latewarp blends fractional UIColorAlpha identically to chasmlol.
cp_after("warp.cpp", "    in.hudless = composed ? f.gen.Get() : p.hud_used ? p.hudless : f.bb_copy.Get();",
         "    in.backbuffer = (composed && f.cp_active && f.cp_hud) ? f.bb_copy.Get() : nullptr;")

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

# Preserve last HUD status in the ReShade panel when Cyberpunk 2077 enhancements are active even if generic hud_enable is OFF.
warp("if (g_settings.hud_enable && g_status.fg_on == g_fg.on && overlay_mode == g_status.overlay_mode) {",
     "if ((g_settings.hud_enable || (g_settings.cp_hud && g_fg.on && !overlay_mode)) && g_status.fg_on == g_fg.on && overlay_mode == g_status.overlay_mode) {")
