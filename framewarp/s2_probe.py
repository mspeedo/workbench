# Experimental S.T.A.L.K.E.R. 2 section under Game-specific + one-shot D3D12 ADS reticle/laser probe.

Path("src/s2_probe.inc").write_text(insert("s2_probe.inc"), encoding="utf-8")
cp_after("main.cpp", '#include "cp_holo.inc"', '#include "s2_probe.inc"')
cp_after("main.cpp", "            cp_sight::events(true);", "            s2_probe::events(true);")
cp_after("main.cpp", "            cp_sight::events(false);", "            s2_probe::events(false);")
cp_after("main.cpp", "    cp_sight::tick();", "    s2_probe::tick();")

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
            const int pst = s2_probe::probe_state();
            ImGui::BeginDisabled(pst == 1 || pst == 2);
            if (ImGui::Button("Probe ADS reticle & laser draws in 4s")) s2_probe::request_probe();
            ImGui::EndDisabled();
            ImGui::SetItemTooltip("Close the overlay and aim down sights with a holo sight + laser pointer ON. Logs translucent/no-depth-write D3D12 draws for ~150 ms to ReShade.log.");
            switch (pst) {
            case 1: ImGui::TextDisabled("Close overlay & ADS with laser ON. Probe starts in 4s..."); break;
            case 2: ImGui::TextDisabled("Probing translucent draws..."); break;
            case 3: ImGui::TextDisabled("Probe complete. See STALKER2 PROBE in ReShade.log."); break;
            default: ImGui::TextDisabled("Idle (zero overhead until clicked)."); break;
            }
            ImGui::Spacing();
            ImGui::TextDisabled("Diagnostic hide tests (toggle while ADS to identify reticle & laser):");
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
        } else {
            ImGui::TextDisabled("Inactive: current process is not Stalker2.");
        }
        ImGui::Unindent();
    }''')
