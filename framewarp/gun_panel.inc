            if (cs.is_cyberpunk) {
                namespace gd = gun_depth;
                std::lock_guard<std::mutex> captureLock(gd::guard);
                if(!gd::running.load()){
                    bool direct=silhouette::directMode.load();
                    if(ImGui::Checkbox("Direct depth (no snapshot)",&direct))silhouette::directMode=direct;
                }
                if(gd::running.load()){
                    if(ImGui::Button("Stop live depth")){gd::running=false;validationReport("stop");}
                    ImGui::SameLine();
                    bool show=gd::showHud.load();
                    if(ImGui::Checkbox("Show live readings in game",&show))gd::showHud=show;
                    if(ImGui::Button("Log checkpoint"))validationReport("checkpoint");
                    ImGui::TextDisabled("Samples %u | depth checks %u | matched %u | excess layers %u",
                        gd::frames,gd::depthFrames.load(),gd::matched.load(),gd::tooMany.load());
                    ImGui::TextDisabled("Gun draws %u | hand draws %u | no camera %u | pipeline errors %u",
                        silhouette::gun.load(),silhouette::hands.load(),silhouette::noCamera.load(),silhouette::failed.load());
                }else if(ImGui::Button("Start live depth")){
                    ++silhouette::generation;
                    silhouette::changed=0;silhouette::denied=0;silhouette::closed=0;
                    silhouette::submittedDirect=0;silhouette::conflicts=0;
                    validation::stats={};margin::run={};
                    depth_range::nativeTest={};depth_range::streamTest={};
                    silhouette::copies=0;silhouette::unsupported=0;silhouette::busy=0;
                    gd::result={};gd::hands={};gd::frames=0;gd::stamp=0;
                    gd::depthFrames=0;gd::matched=0;gd::tooMany=0;
                    ++gd::batch;gd::running=true;
                }
                if(gd::running.load() || gd::frames){
                    gun_live_text();
                    if(!silhouette::directMode.load()){
                    rangeText("Native",depth_range::nativeTest);
                    rangeText("Streamline",depth_range::streamTest);
                    ImGui::TextDisabled("DSV copies %u | unsupported %u | busy %u | predicted draws %u",
                        silhouette::copies.load(),silhouette::unsupported.load(),silhouette::busy.load(),silhouette::expected.load());
                    }else ImGui::Text("Direct passes %u | state changes %u | denied %u | unsupported %u",
                        silhouette::submittedDirect.load(),silhouette::changed.load(),silhouette::denied.load(),silhouette::unsupported.load());
                    ImGui::TextWrapped("Interior max and rolling median of up to 15 valid samples. Combined uses the larger current value. Hand counts are before border expansion. Protection stays unchanged.");
                }
            }
