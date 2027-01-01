#pragma once
#include "remote.h"
#include "runtime.h"
namespace fw_live {
inline bool panel(bool& enabled,bool& updates,bool& capture) {
    if (!ImGui::CollapsingHeader("Development")) return false;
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
    bool dirty=ImGui::Checkbox("Enable remote development",&enabled);
    ImGui::Indent();
    ImGui::BeginDisabled(!enabled);
    dirty |= ImGui::Checkbox("Allow verified engine updates",&updates);
    ImGui::EndDisabled();
    ImGui::Unindent();
    bool capture_changed=false;
    capture_changed=ImGui::Checkbox("Generic pipeline capture (restart required)",&capture);
    ImGui::SetItemTooltip("Other games only. Cache blended pixel shader IDs for exact adapter matches. No effect on Cyberpunk or STALKER 2.");
    const auto shader=shader_status.load();
    ImGui::TextDisabled("Reticle shaders  %s",shader<0 ? "Rejected - previous pair or native" :
                        shader ? "Ready" : "Inactive");
    ImGui::TextWrapped("Updates run native code from the pinned workbench workflow. Use only in offline single-player games.");
    int state=remote::connection.load();
    const char* labels[]={"Connecting","Online","Processing request","Retrying GitHub",
        "Check mailbox token","Bridge mismatch or error","Check FrameWarpBridge.exe"};
    if (enabled) {
        ImGui::Text("Bridge: %s  %08x",labels[state>=0 && state<=6 ? state : 0],remote::session.load());
        if (state>=4 && ImGui::Button("Reconnect bridge")) dirty=true;
        if (ImGui::Button("Stop remote development")) {
            enabled=updates=false;
            dirty=true;
        }
    } else ImGui::TextDisabled("Bridge offline");
    if (dirty) remote::configure(enabled,updates);
    ImGui::TextWrapped("New hooks, host layouts and ABI changes require a restart. Reticle HLSL reloads with the engine.");
    return dirty || capture_changed;
}
}
