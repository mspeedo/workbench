#pragma once
#include "host.h"
namespace fw_live {
inline void panel() {
    if (!ImGui::CollapsingHeader("Development")) return;
    {
        Lease read;
        ImGui::Text("Active v%u  %s",read->version,read->commit);
        if (previous.api.version)
            ImGui::Text("Previous v%u  %s",previous.api.version,previous.api.commit);
        else ImGui::TextDisabled("Previous engine unavailable");
    }
    ImGui::TextWrapped("%s",message(status.load()));
    ImGui::BeginDisabled(busy.load());
    if (ImGui::Button("Reload engine")) request(false);
    ImGui::SameLine();
    if (ImGui::Button("Restore previous engine")) request(true);
    ImGui::EndDisabled();
    ImGui::TextDisabled("Local DLL only. Bridge disconnected.");
    ImGui::TextWrapped("Host, hooks, shaders and ABI changes require a game restart.");
}
}
