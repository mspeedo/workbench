            {
                using namespace features;
                ImGui::Indent(ImGui::GetTreeNodeToLabelSpacing());
                const auto input=Availability{}.require(s.use_markers,"Enable Reflex markers under Advanced > Camera.")
                                               .require(s.follow_game_camera,"Enable camera following under Advanced > Camera.");
                const bool show=branch("##fresh_mouse");
                changed(toggle("Fresh mouse sampling (FG)",s.fg_fresh_mouse,input,
                               "Update turns with the newest mouse input before each picture."));
                if (show) {
                    ImGui::Indent();
                    const auto fresh=input.child(s.fg_fresh_mouse,"Enable Fresh mouse sampling.");
                    // Timing controls
                    const bool smooth=branch("##mouse_smoothing");
                    changed(toggle("Mouse smoothing",s.fg_aim_clock,fresh,
                                   "Interpolate between mouse packets. Disable for live mouse counts.",false));
                    if (smooth) {
                        ImGui::Indent();
                        changed(slider("Max smoothing delay",s.fg_smoothing_ms,1,40,"%d ms",
                                       fresh.child(s.fg_aim_clock,"Enable Mouse smoothing."),
                                       "Limit how far back smoothing samples mouse history. Lower values can make bursts less smooth."));
                        ImGui::Unindent();
                    }
                    const bool rotation=branch("##subpixel");
                    changed(toggle("Subpixel rotation",s.fg_subpixel,fresh,
                                   "Use an anti-ringed 5-tap Catmull-Rom filter for first-person turns.",false));
                    if (rotation) {
                        ImGui::Indent();
                        changed(toggle("Direct rotation renderer (experimental)",s.fg_direct_rotation,
                                       fresh.child(s.fg_subpixel,"Enable Subpixel rotation."),
                                       "Skip NVIDIA Latewarp during fresh first-person turns. Disable to compare weapon edges and screen borders.",false));
                        ImGui::Unindent();
                    }
                    if (input.blocked()) ImGui::TextWrapped("%s",input.reason);
                    else if (s.fg_fresh_mouse) {
                        if (st.fresh_mouse_used) ImGui::TextDisabled("Fresh mouse active on the last picture");
                        else ImGui::TextWrapped("Standard timing in use. Fresh input needs mouse motion, calibrated sensitivity and a matched Reflex camera.");
                    }
                    ImGui::Unindent();
                }
                ImGui::Unindent(ImGui::GetTreeNodeToLabelSpacing());
            }
            changed(ImGui::Checkbox("Burst present pacing (FG)",&s.fg_burst_pace));
            ImGui::SetItemTooltip("Space burst-submitted FG pictures evenly across the frame interval. Slot zero submits immediately.");
