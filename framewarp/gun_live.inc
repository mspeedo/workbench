static void gun_live_text(){
    namespace gd=gun_depth;
    if(!gd::frames || (gd::running.load() && ms_since(gd::stamp)>500.)){
        ImGui::TextDisabled("Waiting for matching gun or hand depth...");
        return;
    }
    const auto& g=gd::result;
    const auto& h=gd::hands;
    const auto line=[](const char* name,const gd::Series& s){
        if(!s.current)ImGui::TextDisabled("%s  --  (%u valid pixels)",name,s.last.count);
        else ImGui::Text("%s  %.2f m   median %.2f m",name,.01*s.current,.01*s.median(s.peak));
    };
    line("Gun  ",g);
    line("Hands",h);
    if(g.current && h.current)
        ImGui::Text("Combined %.2f m",.01*std::max(g.current,h.current));
    else ImGui::TextDisabled("Combined --");
    if(gd::activeLimit<=0)ImGui::TextDisabled("Base mask inactive");
    else if(h.current)
        ImGui::Text("Z %.2f m | hand outside %u | deep %u",gd::activeLimit,gd::outside,gd::tooDeep);
}
static void gun_live_overlay(reshade::api::effect_runtime*){
    namespace gd=gun_depth;
    if(!gd::running.load() || !gd::showHud.load() || !g_settings.cp_hud)return;
    std::lock_guard<std::mutex> l(gd::guard);
    ImGui::SetNextWindowPos(ImVec2(20,80),ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(.75f);
    if(ImGui::Begin("FrameWarp depth##FWGunLive",nullptr,ImGuiWindowFlags_NoDecoration|
        ImGuiWindowFlags_AlwaysAutoResize|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoInputs|
        ImGuiWindowFlags_NoFocusOnAppearing|ImGuiWindowFlags_NoNav)){
        gun_live_text();
        rangeText("Native",depth_range::nativeTest);
        rangeText("Streamline",depth_range::streamTest);
    }
    ImGui::End();
}
