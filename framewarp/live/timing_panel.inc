                changed(ImGui::Checkbox("Automatic per-axis delay (experimental)", &s.fg_auto_delay));
                ImGui::SetItemTooltip("Learn zero or one real frame per axis. Off observes only. S.T.A.L.K.E.R. 2 enhancements retain manual pitch control.");
                {
                    fw_live::Lease api;
                    const auto id=api->identify(fw_live::executable());
                    const auto t=fw_live::timing_status.load(std::memory_order_relaxed);
                    const auto axes=[](unsigned bits) {
                        const char* labels[]={"none","yaw","pitch","both"};
                        return labels[bits&3];
                    };
                    ImGui::TextDisabled("%s | MFG %s | evidence X %u Y %u",
                        id==FW_STALKER ? "STALKER 2" : id==FW_CYBERPUNK ? "Cyberpunk 2077" : "Generic",
                        (t&32)?"reported":(t&16)?"estimated":"unknown",(t>>8)&255,(t>>16)&255);
                    ImGui::TextDisabled("One frame behind | learned %s | applied %s",axes(t),axes(t>>2));
                }
