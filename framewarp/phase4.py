"""Direct FMS rotation in the in-game blit. Run after all game adapters."""
edit("settings.h", "bool fg_subpixel = true;", """bool fg_subpixel = true;
    bool fg_direct_rotation = true;""")
edit("settings.cpp", 'f("FGSubpixel", s.fg_subpixel);', '''f("FGSubpixel", s.fg_subpixel);
    f("FGDirectRotation", s.fg_direct_rotation);''')
anchor = "                if (!s.follow_game_camera || !s.use_markers)"
edit("main.cpp", anchor, '''                ImGui::BeginDisabled(!s.fg_subpixel);
                changed(ImGui::Checkbox("Direct rotation renderer (experimental)", &s.fg_direct_rotation));
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("Skip NVIDIA Latewarp during fresh first-person turns. Disable to compare weapon edges and screen borders.");
                ImGui::EndDisabled();
''' + anchor)

warp("    write_srv(p.base + kBlitSrv + 0, f.out.Get(), kWarpFormat);\n", "")
warp("    const bool warped = !big_ui && !cpDriving && timed && evaluate_latewarp(L, in);",
'''    const bool canWarp = !big_ui && !cpDriving && timed;
    const bool directRotation = canWarp && in.route == WarpRoute::live && !observe && !cam.missing_subject_depth &&
        g_settings.test_yaw == 0.f &&
        direct_rotation_ready(g_settings.fg_direct_rotation, target.rotation_only, target.move, g_input.last_event_qpc(), qpc_now(), qpc_freq());
    const bool warped = canWarp && (directRotation || evaluate_latewarp(L, in));
    write_srv(p.base + kBlitSrv + 0, directRotation ? nullptr : f.out.Get(), kWarpFormat);''')
for before, after in (("UNORDERED_ACCESS","PIXEL_SHADER_RESOURCE"),("PIXEL_SHADER_RESOURCE","UNORDERED_ACCESS")):
    line = f"barrier(L, f.out.Get(), D3D12_RESOURCE_STATE_{before}, D3D12_RESOURCE_STATE_{after});"
    warp(line, "if (!directRotation) " + line)
warp("filter_candidate?3u:0u", "directRotation?5u:filter_candidate?3u:0u")
warp("        write_matrix_view(s.matrix_ptr, cam, submitted);",
'''        // A stall can cross the idle boundary after recording. Keep the final
        // sampled angles but never feed a translated matrix to the direct blit.
        if (directRotation) {
            for (float& axis : submitted.eye) axis = 0.f;
        }
        write_matrix_view(s.matrix_ptr, cam, submitted);''')
warp("trace->subpixel=filtered;", """trace->subpixel=filtered;
        trace->directRotation=directRotation ? (filtered ? 1 : -1) : 0;""")
warp("if (warped) g_lw.routes.submitted", "if (warped && !directRotation) g_lw.routes.submitted")

# Share the filtered interior, stationary HUD, marker and sight code between paths.
path = Path("src/shaders.h")
shader = path.read_text(encoding="utf-8")
def both(old, new):
    global shader
    assert shader.count(old)==2, old
    shader = shader.replace(old, new)

both("float3 edge_smear(int2 p, float3 here)", insert("rotation_fill.hlsl") + "\nfloat3 edge_smear(int2 p, float3 here)")
for load in ("c = warped.Load(p); c.rgb = edge_smear(p.xy, c.rgb);",
             "c=warped.Load(p); c.rgb=edge_smear(p.xy,c.rgb);"):
    old = "else { " + load
    assert shader.count(old)==1
    shader = shader.replace(old, "else if (convert != 5u) { " + load)
both("if (convert == 3 && filter_rotation > 0.5)", "if (convert == 5u || (convert == 3 && filter_rotation > 0.5))")
both("""                    c.rgb = hud.rgb + sampled * (1.0 - hud.a);
                }
            }""", """                    c.rgb = hud.rgb + sampled * (1.0 - hud.a);
                }
                else if (convert == 5u)
                {
                    // The footprint crosses protected geometry. Keep local background.
                    c.rgb = hud.rgb + prior_or_scene.Load(p).rgb * (1.0 - hud.a);
                }
            }
            else if (convert == 5u)
            {
                c.rgb = hud.rgb + rotation_fill(p,xy,src.w) * (1.0 - hud.a);
            }""")
path.write_text(shader, encoding="utf-8")

# Exercise mode 5 on D3D12 WARP as well as the upstream NVIDIA-output blit.
check = "../tools/check_composite.cpp"
edit(check, "    for (const auto& turn : {View{}, View{0.01f, 0},",
"""    for (bool direct : {false,true})
    for (const auto& turn : {View{}, View{0.01f, 0},""")
edit(check, "        write_matrix_view(slot.matrix_ptr, cam, turn);",
"""        write_srv(kBlitSrv, direct ? nullptr : textures[0].Get(), format);
        write_srv(kBlitSrv + 4, direct ? textures[0].Get() : nullptr, format);
        write_matrix_view(slot.matrix_ptr, cam, turn);""")
edit(check, "            data[i] = expected[i] = original(i, hole);",
"""            if (direct) {
                // A separated green scene with magenta protected pixels and blue
                // fixed UI. A null t0 catches accidental reads of Latewarp output.
                expected[i] = original(i, false);
                data[i] = expected[i] == magenta ? magenta : green;
                data[i + pixels] = expected[i] == blue ? blue : 0;
                data[i + 2 * pixels] = expected[i] == magenta ? 255 : 0;
                if (i == w * (h / 2) + w / 2) {
                    data[i + pixels] = 0x80800000;
                    expected[i] = 0xff807f00;
                }
                continue;
            }
            data[i] = expected[i] = original(i, hole);""")
edit(check, "set_blit_params(list, 0, 0, w, h, slot.matrix.Get(), gpu_at(kBlitSrv));",
            "set_blit_params(list, 0, direct ? 5u : 0u, w, h, slot.matrix.Get(), gpu_at(kBlitSrv));")
edit(check, "Mirrored edges OK:", "Direct rotation HUD and mask OK. Mirrored edges OK:")
