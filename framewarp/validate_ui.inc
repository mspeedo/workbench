    if(silhouette::directMode.load()){
        const auto& d=validation::stats;
        ImGui::Text("Direct valid %u/%u | snapshots %u",d.directValid,d.total,silhouette::copies.load());
        if(d.direct.n)ImGui::Text("Direct GPU %.4f ms | p95 %.4f ms",d.direct.mean(),d.direct.p95());
    }
    const auto& v=validation::stats;
    if(v.ref && v.value)
        ImGui::Text("Native %.2f m | delta %+d cm",.01*v.value,int(v.value)-int(v.ref));
    else ImGui::TextDisabled("Native comparison unavailable on this frame");
    ImGui::Text("Paired %u/%u | short %u long %u (>2 cm)",v.paired,v.total,v.under,v.over);
    if(v.paired)ImGui::Text("Worst -%u / +%u cm | p95 %u cm",v.worstUnder,v.worstOver,v.p95());
    if(v.combined.n)ImGui::Text("GPU copy %.3f + compute %.3f ms | p95 sum %.3f",
        v.copy.mean(),v.compute.mean(),v.combined.p95());
    const auto& mr=margin::run;
    if(mr.lastPeak && mr.lastRef)
        ImGui::Text("Remap %.3f m | signed error %+.2f cm",mr.lastPeak,100.*(mr.lastPeak-mr.lastRef));
    else ImGui::TextDisabled("Remap comparison unavailable");
    if(mr.frames.n){
        ImGui::Text("Remap worst -%.2f / +%.2f cm | n=%llu",mr.frames.under,mr.frames.over,(unsigned long long)mr.frames.n);
        ImGui::Text("Short after cap 0/1/2/5 cm: %u / %u / %u / %u",mr.trial[0].cappedShort,
                    mr.trial[1].cappedShort,mr.trial[2].cappedShort,mr.trial[3].cappedShort);
    }
