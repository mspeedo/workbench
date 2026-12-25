            if (cs.is_cyberpunk) {
                namespace gd = gun_depth;
                std::lock_guard<std::mutex> captureLock(gd::guard);
                auto& r=gd::result;
                if(gd::running.load()){
                    if(ImGui::Button("Stop gun measurement"))gd::running=false;
                    ImGui::TextDisabled("Gun %u/15 | depth checks %u | matched %u | rejected %u | excess layers %u",
                        r.n,gd::depthFrames.load(),gd::matched.load(),r.rejected,gd::tooMany.load());
                    ImGui::TextDisabled("Gun draws %u | no camera %u | pipeline errors %u",
                        silhouette::gun.load(),silhouette::noCamera.load(),silhouette::failed.load());
                }else if(ImGui::Button("Measure gun depth")){
                    r={};gd::depthFrames=0;gd::matched=0;gd::tooMany=0;
                    ++gd::batch;
                    gd::running=true;
                }
                ImGui::TextWrapped("Hold one weapon and pose steady. Resume gameplay until 15 samples are collected. Protection stays unchanged.");
                if(r.n){
                    ImGui::Text("Gun Z %.2f m | with edges %.2f m | interior max %.2f m (%u/15)",
                        r.median(r.core)*.01,r.median(r.edge)*.01,r.median(r.peak)*.01,r.n);
                    ImGui::TextDisabled("Last interior %u pixels | invalid or beyond 3 m %u",
                        r.last.count,r.last.overflow);
                    ImGui::TextDisabled("Median of 99.9th percentiles. Large differences indicate uncertain edges or thin parts.");
                }
            }
