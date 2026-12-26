static void draw_turn_latency(reshade::api::effect_runtime*){
    if(!latency::show.load())return;
    ImGui::SetNextWindowPos(ImVec2(20,80),ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(.75f);
    if(ImGui::Begin("Mouse latency##FWLatency",nullptr,ImGuiWindowFlags_NoDecoration|
        ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoInputs|
        ImGuiWindowFlags_NoFocusOnAppearing|ImGuiWindowFlags_NoNav)){
        bool recent=ms_since(latency::lastUpdate.load())<600.;
        int p=latency::presentUs.load(),d=latency::refreshUs.load();
        if(recent && p>=0)ImGui::Text("Mouse to Present return  %.2f ms",p*.001);
        else ImGui::TextDisabled("Mouse to Present return  --");
        if(recent && d>=0)ImGui::Text("Mouse to refresh        %.2f ms",d*.001);
        else ImGui::TextDisabled("Mouse to refresh        --");
        if(recent && p>=0)ImGui::TextDisabled("1 s mean  |  DXGI matches %u / %u",latency::matches.load(),latency::frames.load());
        else ImGui::TextDisabled("Pan with Fresh mouse and FG enabled");
    }
    ImGui::End();
}
