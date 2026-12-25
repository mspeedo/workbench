    const auto& v=validation::stats;
    if(v.ref && v.value)
        ImGui::Text("Native %.2f m | delta %+d cm",.01*v.value,int(v.value)-int(v.ref));
    else ImGui::TextDisabled("Native comparison unavailable on this frame");
    ImGui::Text("Paired %u/%u | short %u long %u (>2 cm)",v.paired,v.total,v.under,v.over);
    if(v.paired)ImGui::Text("Worst -%u / +%u cm | p95 %u cm",v.worstUnder,v.worstOver,v.p95());
    if(v.combined.n)ImGui::Text("GPU copy %.3f + compute %.3f ms | p95 sum %.3f",
        v.copy.mean(),v.compute.mean(),v.combined.p95());
