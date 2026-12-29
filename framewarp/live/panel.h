#pragma once
#include "remote.h"
namespace fw_live {
inline bool panel(bool& enabled,bool& updates) {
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
    dirty |= ImGui::Checkbox("Allow verified engine updates",&updates);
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
    ImGui::TextWrapped("Host, hooks, shaders and ABI changes require a game restart.");
    return dirty;
}
}
