static void draw_turn_latency(reshade::api::effect_runtime*){
    if(!latency::show.load())return;
    ImGui::SetNextWindowPos(ImVec2(20,80),ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(.75f);
    if(ImGui::Begin("Mouse latency##FWLatency",nullptr,ImGuiWindowFlags_NoDecoration|
        ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoInputs|
        ImGuiWindowFlags_NoFocusOnAppearing|ImGuiWindowFlags_NoNav)){
        bool recent=ms_since(latency::lastUpdate.load())<600.;
        ImGui::Text("FrameWarp %s  |  1 s mean",g_settings.enabled?"ON":"OFF (marker estimate)");
        const auto line=[&](const char* label,int us){
            if(recent && us>=0)ImGui::Text("%s  %.2f ms",label,us*.001);
            else ImGui::TextDisabled("%s  --",label);
        };
        line("Mouse to Present return",latency::presentUs.load());
        line("Mouse to GPU",latency::gpuUs.load());
        line("Mouse to refresh",latency::refreshUs.load());
        if(recent && latency::frames.load())ImGui::TextDisabled("Frames %u  |  GPU %u  |  DXGI %u",
            latency::frames.load(),latency::gpuFrames.load(),latency::matches.load());
        else ImGui::TextDisabled("Pan continuously with FG and Fresh mouse, or F8 off");
    }
    ImGui::End();
}
