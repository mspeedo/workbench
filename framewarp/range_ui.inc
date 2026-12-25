static void rangeText(const char* label,const depth_range::Test& t){
    if(t.seen<depth_range::train){
        ImGui::Text("%s calibrating %u/%u",label,t.seen,depth_range::train);return;
    }
    const bool stale=gun_depth::running.load() && ms_since(t.stamp)>1500.;
    ImGui::Text("%s | %u validation frames%s",label,t.validations,stale?" (paused)":"");
    if(t.validations)ImGui::Text("0.9000-1.0000  precision %.2f%%  recall %.2f%%",t.fixed.precision(),t.fixed.recall());
    if(!t.fitted){ImGui::TextDisabled("No useful interval in calibration");return;}
    ImGui::Text("Fit [%.4f, %.4f%s",depth_range::edge(t.band.lo),
        depth_range::edge(t.band.hi+1),t.band.hi==1900?"]":")");
    if(t.validations){
        ImGui::Text("Fit precision %.2f%%  recall %.2f%%",t.held.precision(),t.held.recall());
        ImGui::Text("Last false +%llu | missed gun %llu hand %llu",
            (unsigned long long)t.latest.fp,(unsigned long long)(t.latest.gun-t.latest.hitGun),
            (unsigned long long)(t.latest.hand-t.latest.hitHand));
    }
}
