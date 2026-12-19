# Applied after cyberpunk.py and side_bars.py.
# Integrates Cyberpunk 2077 engine enhancements adapted from chasmlol/reflex2-framewarp-reshade (MIT)
# under Game-specific -> Cyberpunk 2077 (gated to Cyberpunk2077.exe, zero overhead elsewhere):
#   1. Draw Ahead camera prediction (with exact FreshMouse & mouse_view lead cancellation)
#   2. Weapon plane camera restore (keeps first-person gun steady while world renders ahead)
#   3. Live look & ADS zoom sensitivity hook
#   4. Native 2.51 camera mode tracker (FP / TPP / Driving / Transition)
#   5. Live DXIL HUD compute shader patching + lag-free fractional HUD compositing
#      (passes Backbuffer + HudlessColor + fractional UIColorAlpha to Latewarp just like chasmlol,
#       and extracts premultiplied HUD + live translucent-HUD background recovery for MFG + Catmull-Rom)

def cp_after(file, key, extra):
    edit(file, key, key + "\n" + extra)

# 1. Copy new Cyberpunk engine module files into src/ and add to CMakeLists.txt.
for name in ["cp_hud_rebuild.h", "cp_engine_math.h", "cp_engine.h", "cp_engine.cpp"]:
    Path("src/" + name).write_text(insert(name), encoding="utf-8")

cp_after("../CMakeLists.txt", "    src/settings.cpp", "    src/cp_engine.cpp")
edit("../CMakeLists.txt", "target_link_libraries(reflex2warp PRIVATE minhook)",
     "target_link_libraries(reflex2warp PRIVATE minhook advapi32)")
edit("../CMakeLists.txt",
     "    src/camera.cpp src/hooks.cpp src/input_client.cpp src/overlay.cpp src/settings.cpp)",
     "    src/camera.cpp src/cp_engine.cpp src/hooks.cpp src/input_client.cpp src/overlay.cpp src/settings.cpp)")
edit("../CMakeLists.txt", "target_link_libraries(check_composite PRIVATE minhook d3d12)",
     "target_link_libraries(check_composite PRIVATE minhook d3d12 advapi32)")

# 2. Settings & INI persistence (nested under Game-specific -> Cyberpunk 2077).
cp_after("settings.h", "    bool cp_hud = false;",
"""    float cp_draw_ahead = 0.70f;
    bool cp_gun_still = true;
    bool cp_native_look = true;
    bool cp_exact_hud = true;""")
cp_after("settings.cpp", '    f("Cyberpunk2077HUD", s.cp_hud);',
"""    f("CyberpunkDrawAhead", s.cp_draw_ahead);
    f("CyberpunkGunStill", s.cp_gun_still);
    f("CyberpunkNativeLook", s.cp_native_look);
    f("CyberpunkExactHUD", s.cp_exact_hud);""")
cp_after("settings.cpp", "    s.fg_max_ms = std::clamp(s.fg_max_ms, 0, 17);",
         "    s.cp_draw_ahead = std::clamp(s.cp_draw_ahead, 0.0f, 1.0f);")

# 3. Lifecycle, ReShade events, and Game-specific -> Cyberpunk 2077 UI in main.cpp.
cp_after("main.cpp", '#include "camera.h"', '#include "cp_engine.h"')
cp_after("main.cpp", "            hud::register_events();", "            cp_engine::register_events();")
cp_after("main.cpp", "            hud::unregister_events();", "            cp_engine::unregister_events();")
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
        ImGui::SetItemTooltip("Cyberpunk 2077 (HDR10 + Frame Generation): lag-free fractional HUD compositing, engine-level Draw Ahead, weapon plane stabilization, live ADS zoom sensitivity, exact DXIL HUD alpha (with fractional fallback), and native 2.51 camera mode tracking. Inactive outside Cyberpunk2077.exe.");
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
                s.cp_draw_ahead = 0.70f;
                s.cp_gun_still = true;
                s.cp_native_look = true;
                s.cp_exact_hud = true;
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
                ImGui::SetTooltip("Configures every add-on option to the recommended Cyberpunk 2077 HDR10 + MFG settings, turns OFF overridden generic HUD/weapon toggles, and saves Reflex2Warp.ini immediately.");
            const cp_engine::Status cs = cp_engine::status();
            if (cp_preset_qpc && ms_since(cp_preset_qpc) < 8000.0) {
                ImGui::TextColored(kGood, "Recommended Cyberpunk 2077 settings applied and saved.%s",
                    cs.hud_rebuilt == 1 ? "" : " Restart once if DXIL HUD shaders were not patched at startup.");
            }
            {
                float ahead_pct = s.cp_draw_ahead * 100.0f;
                if (ImGui::SliderFloat("Draw Ahead (reduces blur behind gun)", &ahead_pct, 0.0f, 100.0f, ahead_pct < 0.5f ? "off" : "%.0f%%", 0)) {
                    s.cp_draw_ahead = std::clamp(ahead_pct * 0.01f, 0.0f, 1.0f);
                    changed(true);
                }
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Rotates Cyberpunk's world camera ahead before rendering so the engine itself renders most of the turn, drastically shrinking disocclusion blur behind the weapon and at screen edges. 70% recommended.");
            ImGui::BeginDisabled(s.cp_draw_ahead < 0.005f);
            changed(ImGui::Checkbox("Keep weapon steady during Draw Ahead", &s.cp_gun_still));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Restores REDengine's weapon rendering plane to the un-predicted game rotation so the gun and arms stay rock-steady while the world renders ahead.");
            ImGui::EndDisabled();
            changed(ImGui::Checkbox("Live look & ADS zoom sensitivity", &s.cp_native_look));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Reads exact per-count sensitivity and ADS zoom directly from Cyberpunk's look function.");
            changed(ImGui::Checkbox("Exact HUD alpha (DXIL shader patch)", &s.cp_exact_hud));
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("Patches Cyberpunk's two HUD compute shaders at startup via dxcompiler.dll (+ dxil.dll) for exact fractional HUD alpha. Automatically falls back to fractional colour coverage if unavailable. Requires game restart when toggled.");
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
                ImGui::TextColored(cs.hud_rebuilt == 1 ? kGood : kWarn,
                    "Exact HUD alpha: %s (%llu frames)", cs.hud_reason,
                    static_cast<unsigned long long>(cs.exact_hud_frames));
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
        if (cp_override) { ImGui::SameLine(); ImGui::TextDisabled("(fractional fallback)"); }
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
#    and lag-free fractional HUD compositing into warp.cpp & shaders.h.
cp_after("warp.cpp", '#include "cp_encoding.h"', '#include "cp_engine.h"')
cp_after("warp.cpp", "                    g_fg.prev.vfov = c.vfov;", "                    g_fg.prev.aspect = c.aspect;")

# Non-FG mouse_view cancels Draw Ahead lead cleanly too.
edit("warp.cpp",
"""    v.yaw = float(x - c.ref_x) * c.yaw_per_count;
    v.pitch = float(y - c.ref_y) * c.pitch_per_count;""",
"""    v.yaw = float(x - c.ref_x) * c.yaw_per_count - (c.base.ok ? c.base.cp_lead_yaw : 0.0f);
    v.pitch = float(y - c.ref_y) * c.pitch_per_count - (c.base.ok ? c.base.cp_lead_pitch : 0.0f);""")

# Slot held[7] -> held[8] for exact HUD companion snapshot; add f.cp_hud & f.cp_exact_scene for 1-pass direct HUD path.
warp("    ComPtr<ID3D12Resource> held[7];", "    ComPtr<ID3D12Resource> held[8];")
warp("    ComPtr<ID3D12Resource> cp_color,cp_mode;", "    ComPtr<ID3D12Resource> cp_color,cp_hud,cp_mode,cp_exact_scene;\n    bool cp_direct_ok=false;")
cp_after("warp.cpp", "    ComPtr<ID3D12Resource> cp_src;", "    ComPtr<ID3D12Resource> cp_exact_ui;\n    bool cp_direct=false;")
warp("TagRing g_tags_cp, g_tags_cp_depth, g_tags_hudless, g_tags_draw, g_tags_depth, g_tags_motion, g_tags_ui, g_tags_alpha;",
     "TagRing g_tags_cp, g_tags_cp_ui, g_tags_cp_depth, g_tags_hudless, g_tags_draw, g_tags_depth, g_tags_motion, g_tags_ui, g_tags_alpha;\nstd::atomic<ID3D12Resource*> g_cp_pinned_scene{nullptr};")
warp("{&g_tags_cp, &g_tags_cp_depth, &g_tags_hudless,", "{&g_tags_cp, &g_tags_cp_ui, &g_tags_cp_depth, &g_tags_hudless,")
warp("        g_tags_cp = TagRing{};", "        g_cp_pinned_scene.store(nullptr, std::memory_order_relaxed);\n        g_tags_cp = TagRing{};\n        g_tags_cp_ui = TagRing{};")
warp("        if (&ring==&g_tags_cp) {", "        if (&ring==&g_tags_cp || &ring==&g_tags_cp_ui) {")
warp("        if (&ring!=&g_tags_cp) format = typed_format(g_frame.format);",
     "        if (&ring!=&g_tags_cp && &ring!=&g_tags_cp_ui) format = typed_format(g_frame.format);")

# Cap g_tags_cp and g_tags_cp_ui rings to 4 slots (saves ~317 MB VRAM at 3440x1440 FP16) and never overwrite the active MFG group's pinned scene.
warp("    for (int k = kTagRing; k < kTagRing + kSlots; ++k) {",
"""    const int cp_cap = (&ring == &g_tags_cp || &ring == &g_tags_cp_ui) ? 4 : kSlots;
    ID3D12Resource* const cp_pinned = (&ring == &g_tags_cp) ? g_cp_pinned_scene.load(std::memory_order_relaxed) : nullptr;
    for (int k = kTagRing; k < kTagRing + cp_cap; ++k) {""")
cp_after("warp.cpp", "        if (e.read_until > done) continue;",
         "        if (cp_pinned && e.res.Get() == cp_pinned) continue;")

# Pass Latewarp.Backbuffer when supplied (Cyberpunk fractional HUD path, matching chasmlol).
edit("warp.cpp", "    ID3D12Resource* ui = nullptr;\n    ID3D12Resource* depth = nullptr;",
     "    ID3D12Resource* backbuffer = nullptr;\n    ID3D12Resource* ui = nullptr;\n    ID3D12Resource* depth = nullptr;")
warp('    p->Set("Latewarp.Backbuffer", static_cast<ID3D12Resource*>(nullptr));',
     '    p->Set("Latewarp.Backbuffer", in.backbuffer);')
warp('    set_subrect(p, "Latewarp.Backbuffer", 0u, 0u);',
     '    set_subrect(p, "Latewarp.Backbuffer", in.backbuffer ? in.w : 0u, in.backbuffer ? in.h : 0u);')

# Inform cp_engine of swapchain backbuffer dimensions and format.
cp_after("warp.cpp", "bool ensure_frame(uint32_t w, uint32_t h, DXGI_FORMAT format) {",
         "    cp_engine::set_backbuffer_info(w, h, format);")

# Allocate f.cp_hud alongside f.cp_color (usable as both UAV in fallback kCPScene and RTV1 in 1-pass direct ps_compose, resting in kAllSrv).
warp("""    if (!f.cp_mode) f.cp_mode=make_buffer(4,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                        D3D12_RESOURCE_STATE_COMMON,L"CP2077 colour match");
    return f.cp_color && f.cp_mode;""",
"""    if (!f.cp_hud) f.cp_hud=make_texture(f.w,f.h,kWarpFormat,
                                         D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET|D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                         kAllSrv,L"CP2077 extracted HUD layer");
    if (!f.cp_mode) f.cp_mode=make_buffer(4,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                        D3D12_RESOURCE_STATE_COMMON,L"CP2077 colour match");
    return f.cp_color && f.cp_hud && f.cp_mode;""")

# Capture companion exact-alpha shown surface BEFORE copying g_tags_cp (matching chasmlol order so copy barriers never touch t_ui).
warp("            const bool copied=paired && snapshot_fg_tag(g_tags_cp,cp);",
"""            ID3D12Resource* shown = (paired && g_settings.cp_exact_hud)
                ? cp_engine::take_exact_hud_surface(t.list, t.resource) : nullptr;
            const bool copied=paired && snapshot_fg_tag(g_tags_cp,cp);
            if (copied && shown) {
                SlTag ui_tag = cp;
                ui_tag.resource = shown;
                ui_tag.state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
                snapshot_fg_tag(g_tags_cp_ui, ui_tag);
            }""")

# Reset direct-mode pinned scene whenever Cyberpunk HUD state resets or times out.
cp_after("warp.cpp", "\n        f.last_ui_ok=f.previous_ok=f.color_ok=false;",
         "        f.cp_direct_ok=false; f.cp_exact_scene.Reset(); g_cp_pinned_scene.store(nullptr,std::memory_order_relaxed);")
cp_after("warp.cpp", "\n            f.last_ui_ok=f.previous_ok=f.color_ok=false;",
         "            f.cp_direct_ok=false; f.cp_exact_scene.Reset(); g_cp_pinned_scene.store(nullptr,std::memory_order_relaxed);")

# Select companion exact-alpha snapshot; when encoding is confirmed mode 0 (already PQ) and exact_ui is present,
# use the 1-pass direct path (bypassing kCPScene and kCoverage, matching chasmlol's GPU cost).
warp("""    if (g_fg.cadence.original()) {
        TagEntry tag;
        auto got=pick_fg_tag(g_tags_cp,p.present_index,g_fg.cadence.place,tag);
        if ((got==FgTag::found || got==FgTag::late) && tag.snapshot &&
            tag.res->GetDesc().Width==p.w && tag.res->GetDesc().Height==p.h &&
            ms_since(tag.qpc)<100.0 && ensure_cp_scene(f)) {
            p.cp_src=tag.res;
            p.hudless=f.cp_color.Get();
            p.hud_match=2;
            ++g_fg.tag_copied;
        }
    } else if (p.generated && f.color_ok && f.last_ui_ok && f.cp_color &&
               f.color_index+1==p.present_index && f.mask_index==f.color_index &&
               ms_since(f.color_time)<100.0) {
        p.hudless=f.cp_color.Get();
        p.hud_match=1;
    }""",
"""    if (g_fg.cadence.original()) {
        TagEntry tag;
        auto got=pick_fg_tag(g_tags_cp,p.present_index,g_fg.cadence.place,tag);
        if ((got==FgTag::found || got==FgTag::late) && tag.snapshot &&
            tag.res->GetDesc().Width==p.w && tag.res->GetDesc().Height==p.h &&
            ms_since(tag.qpc)<100.0 && ensure_cp_scene(f)) {
            p.cp_src=tag.res;
            p.hud_match=2;
            ++g_fg.tag_copied;
            if (g_settings.cp_exact_hud) {
                TagEntry ui_tag;
                auto ui_got=pick_fg_tag(g_tags_cp_ui,p.present_index,g_fg.cadence.place,ui_tag);
                if ((ui_got==FgTag::found || ui_got==FgTag::late) && ui_tag.snapshot &&
                    ui_tag.res->GetDesc().Width==p.w && ui_tag.res->GetDesc().Height==p.h &&
                    ms_since(ui_tag.qpc)<100.0) {
                    p.cp_exact_ui=ui_tag.res;
                }
            }
            const bool can_direct = p.cp_exact_ui && f.cp_encoding.mode==0 && f.cp_encoding.uses<60 &&
                f.color_ok && f.color_index+1==p.present_index;
            if (can_direct) {
                ++f.cp_encoding.uses;
                p.cp_direct=true;
                p.hudless=p.cp_src.Get();
                f.cp_exact_scene=p.cp_src;
                g_cp_pinned_scene.store(p.cp_src.Get(),std::memory_order_relaxed);
                f.cp_direct_ok=true;
                f.color_ok=true;
                f.color_index=p.present_index;
                f.last_ui_ok=true;
                f.native_ui=false;
                f.mask_index=p.present_index;
                ++g_captures[int(HudSource::streamline)];
            } else {
                f.cp_direct_ok=false;
                f.cp_exact_scene.Reset();
                g_cp_pinned_scene.store(nullptr,std::memory_order_relaxed);
                p.hudless=f.cp_color.Get();
            }
        }
    } else if (p.generated && f.color_ok && f.last_ui_ok &&
               f.color_index+1==p.present_index && f.mask_index==f.color_index &&
               ms_since(f.color_time)<100.0) {
        if (f.cp_direct_ok && f.cp_exact_scene && f.cp_hud) {
            p.cp_direct=true;
            p.hudless=f.cp_exact_scene.Get();
            p.hud_match=1;
        } else if (f.cp_color) {
            p.hudless=f.cp_color.Get();
            p.hud_match=1;
        }
    }""")

# Skip cp_convert (kCPScene) on 1-pass direct frames, while keeping snapshot references held on the slot.
warp("    if (p.cp_src) cp_convert(p,f,s);",
"""    if (p.cp_direct) {
        s.held[0] = p.cp_src ? p.cp_src : f.cp_exact_scene;
        s.held[7] = p.cp_exact_ui;
    } else if (p.cp_src) cp_convert(p,f,s);""")

# Bind exact_ui at t2 (kCpSrv + 2) and f.cp_hud at u2 (kCpUav + 2) for fallback / 1-in-60 probe frames.
warp("""    s.held[0]=p.cp_src;
    write_srv(p.base+kCpSrv,p.cp_src.Get(),kWarpFormat);
    write_srv(p.base+kCpSrv+1,f.bb_copy.Get(),typed_format(f.format));
    write_uav(p.base+kCpUav,f.cp_color.Get(),kWarpFormat);
    write_uav_raw(p.base+kCpUav+1,probe ? f.cp_mode.Get() : nullptr,4);
    barrier(L,f.cp_color.Get(),kNpsr,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);""",
"""    s.held[0]=p.cp_src;
    s.held[7]=p.cp_exact_ui;
    write_srv(p.base+kCpSrv,p.cp_src.Get(),kWarpFormat);
    write_srv(p.base+kCpSrv+1,f.bb_copy.Get(),typed_format(f.format));
    write_srv(p.base+kCpSrv+2,p.cp_exact_ui.Get(),kWarpFormat);
    write_uav(p.base+kCpUav,f.cp_color.Get(),kWarpFormat);
    write_uav_raw(p.base+kCpUav+1,probe ? f.cp_mode.Get() : nullptr,4);
    write_uav(p.base+kCpUav+2,f.cp_hud.Get(),kWarpFormat);
    barrier(L,f.cp_color.Get(),kNpsr,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    barrier(L,f.cp_hud.Get(),kAllSrv,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);""")

cp_after("warp.cpp", "    UINT args[4]={p.w,p.h,1,0};",
"""    const float threshold=p.cp_exact_ui ? -1.f : std::max(0.004f,g_settings.hud_threshold);
    std::memcpy(&args[3],&threshold,4);""")

cp_after("warp.cpp", "    barrier(L,f.cp_color.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,kNpsr);",
         "    barrier(L,f.cp_hud.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,kAllSrv);")

# Skip kCoverage + GPU stats readback on 1-pass direct frames; keep cooperative mode 4 for fallback/probe frames.
warp("    p.hud_measured = p.hudless && (!g_fg.on || native || (p.hud_match == 2 && (p.hud_draw || (!recent_native && estimate))));",
     "    p.hud_measured = !p.cp_direct && p.hudless && (!g_fg.on || native || (p.hud_match == 2 && (p.hud_draw || (!recent_native && estimate))));")
warp("const uint32_t mode = native ?", "const uint32_t mode = p.cp_src ? 4u : native ?")

# Update kCPScene, kCoverage, and ps_compose in shaders.h.
edit("shaders.h", "uint reservedWord;", "float pin_threshold;")
edit("shaders.h", "Texture2D<float4> finished : register(t1);",
     "Texture2D<float4> finished : register(t1);\nTexture2D<float4> exact_ui : register(t2);")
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
        if (pin_threshold<0) {
            alpha=saturate(exact_ui.Load(int3(id.xy,0)).a);
        } else {
            // Fractional HUD coverage (after chasmlol COVER_SOURCE) when DXIL shader patch is absent.
            float3 b=saturate(fin), h=saturate(rgb);
            float3 lit=(b-h)/max(1.0-h,1.0/255.0);
            float3 dimmed=(h-b)/max(h,1.0/255.0);
            float3 each=max(lit,dimmed);
            float3 apart=abs(b-h);
            float gap=max(apart.r,max(apart.g,apart.b));
            alpha=saturate(max(each.r,max(each.g,each.b)))*smoothstep(1.5/255.0,max(4.0/255.0,pin_threshold),gap);
        }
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

# Cooperative shared-memory tile loader in kCoverage for mode 4 (Cyberpunk fractional alpha fallback/probe).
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

# Direct 1-pass Exact HUD compositing (bits 16u/32u) and fractional fallback compositing (bits 4u/8u) in ps_compose.
edit("shaders.h",
"""    const float4 m = warped.Load(p);
    float a = 0;""",
"""    const float4 m = warped.Load(p);
    [branch] if ((mask_flags & 16u) != 0u) {
        // 1-pass direct Exact HUD on real frame (t1 = PQ scene, t4 = exact_ui alpha; writes f.gen + f.cp_hud).
        const float alpha = saturate(prior_or_scene.Load(p).a);
        const float3 clean = saturate(ui.Load(p).rgb);
        float3 hud_rgb;
        if (alpha > 0.001) {
            hud_rgb = saturate(m.rgb - (1.0 - alpha) * clean);
        } else {
            float3 add_d = max(0.0, m.rgb - clean);
            float add_g = max(add_d.r, max(add_d.g, add_d.b));
            hud_rgb = add_d * smoothstep(2.0 / 255.0, 6.0 / 255.0, add_g);
        }
        Composed o;
        o.color = float4(clean, 1.0);
        o.ui = float4(hud_rgb, alpha);
        return o;
    }
    [branch] if ((mask_flags & 32u) != 0u) {
        // 1-pass direct Exact HUD on generated MFG frame (t1 = real PQ scene, t4 = f.cp_hud).
        const float4 hud_layer = prior_or_scene.Load(p);
        const float alpha = saturate(hud_layer.a);
        const float3 clean = saturate(ui.Load(p).rgb);
        float3 scene = m.rgb;
        if (alpha > 0.001 || any(hud_layer.rgb > 0.001)) {
            const float3 rec = saturate((m.rgb - hud_layer.rgb) / max(1.0 - alpha, 0.25));
            scene = lerp(rec, clean, smoothstep(0.60, 0.85, alpha));
        }
        Composed o;
        o.color = float4(scene, 1.0);
        o.ui = float4(hud_layer.rgb, alpha);
        return o;
    }
    [branch] if ((mask_flags & 4u) != 0u) {
        const bool valid = mask_count[mask_slot] <= max_hud_pixels;
        const float4 hud_layer = valid ? prior_or_scene.Load(p) : float4(0, 0, 0, 0);
        const float alpha = saturate(hud_layer.a);
        const float3 clean = ui.Load(p).rgb;
        float3 scene = m.rgb;
        if (valid) {
            if ((mask_flags & 8u) != 0u) {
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

# Pass extra mask_flags bits (4u=cp_frac, 8u=cp_real, 16u=cp_direct_real, 32u=cp_direct_gen) via set_blit_params.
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
"""    const bool cp_direct_real = p.cp_direct && p.cp_src != nullptr && p.cp_exact_ui != nullptr;
    const bool cp_direct_gen = p.cp_direct && !cp_direct_real && f.cp_hud != nullptr;
    const bool cp_frac = !p.cp_direct && f.cp_active && f.cp_hud != nullptr;
    write_srv(table + 4, cp_direct_real ? p.cp_exact_ui.Get() : (cp_direct_gen || cp_frac) ? f.cp_hud.Get() :
              previous ? f.previous_ui.Get() : nullptr,
              (cp_direct_real || cp_direct_gen || cp_frac) ? kWarpFormat : kMaskFormat);""")

cp_after("warp.cpp", "        L->ResourceBarrier(4, b);",
         "        if (cp_direct_real) barrier(L, p.cp_exact_ui.Get(), kNpsr, kAllSrv);")
warp("    set_blit_params(L, 0, 0, p.w, p.h, p.slot->matrix.Get(), gpu_at(table), !f.native_ui, f.mask_slot, previous, g_overlay_mode);",
     "    const uint32_t cp_flags = cp_direct_real ? 16u : cp_direct_gen ? 32u : cp_frac ? (4u | (p.cp_src ? 8u : 0u)) : 0u;\n    set_blit_params(L, 0, 0, p.w, p.h, p.slot->matrix.Get(), gpu_at(table), !f.native_ui, f.mask_slot, previous, g_overlay_mode, cp_flags);")
cp_after("warp.cpp", "        L->ResourceBarrier(4, a);",
         "        if (cp_direct_real) barrier(L, p.cp_exact_ui.Get(), kAllSrv, kNpsr);")

# Route direct real frames' UI output directly into f.cp_hud (reused read-only on generated frames; already kAllSrv).
warp("    const bool composed = g_fg.on && record_compose(p, f.gen.Get(), f.ui.Get(), kNpsr);",
"""    ID3D12Resource* const cp_ui_out = (p.cp_direct && p.cp_src && f.cp_hud) ? f.cp_hud.Get() : f.ui.Get();
    const bool composed = g_fg.on && record_compose(p, f.gen.Get(), cp_ui_out, kNpsr);""")
warp("    write_srv(p.base + kBlitSrv + 1, p.hud_used ? f.ui.Get() : nullptr, p.hud_used ? kWarpFormat : DXGI_FORMAT_R8G8B8A8_UNORM);",
     "    write_srv(p.base + kBlitSrv + 1, p.hud_used ? cp_ui_out : nullptr, p.hud_used ? kWarpFormat : DXGI_FORMAT_R8G8B8A8_UNORM);")
warp("    in.ui = p.hud_used ? f.ui.Get() : nullptr;",
     "    in.ui = p.hud_used ? cp_ui_out : nullptr;")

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
