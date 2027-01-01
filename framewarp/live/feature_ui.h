#pragma once
#include "availability.h"

namespace r2w::features {
inline const char* caption(Kind k) {
    switch (k) {
    case Kind::Needs: return "Needs setup";
    case Kind::Detecting: return "Detecting";
    case Kind::Unsupported: return "Unavailable";
    case Kind::Fallback: return "Fallback";
    case Kind::Waiting: return "Waiting";
    case Kind::Restart: return "Restart";
    default: return "";
    }
}

// The arrow remains clickable even if the feature is unavailable. Keep its ID
// independent of both the preference and the current compatibility message.
inline bool branch(const char* id) {
    const float x=ImGui::GetCursorPosX();
    ImGui::SetCursorPosX(x-ImGui::GetTreeNodeToLabelSpacing());
    ImGui::AlignTextToFramePadding();
    const bool open=ImGui::TreeNodeEx(id, ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_NoTreePushOnOpen);
    ImGui::SameLine(0,0);
    ImGui::SetCursorPosX(x);
    return open;
}
inline void explain(Availability a, const char* hint, bool badge) {
    const auto hover=ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled;
    bool over=ImGui::IsItemHovered(hover);
    if (badge && a.reason) {
        const auto label=caption(a.kind);
        if (ImGui::GetContentRegionAvail().x > ImGui::CalcTextSize(label).x+30.f) ImGui::SameLine();
        if (a.kind==Kind::Unsupported || a.kind==Kind::Fallback || a.kind==Kind::Restart)
            ImGui::TextColored(ImVec4(1.f,.7f,.32f,1.f),"[%s]",label);
        else ImGui::TextDisabled("[%s]",label);
        over |= ImGui::IsItemHovered(hover);
    }
    if (over && a.reason && hint) ImGui::SetTooltip("%s\n%s",a.reason,hint);
    else if (over && (a.reason || hint)) ImGui::SetTooltip("%s",a.reason ? a.reason : hint);
}
inline bool toggle(const char* label, bool& value, Availability a, const char* hint, bool badge=true) {
    ImGui::BeginDisabled(a.blocked());
    const bool edited=ImGui::Checkbox(label,&value);
    ImGui::EndDisabled();
    explain(a,hint,badge);
    return edited;
}
inline bool slider(const char* label, int& value, int lo, int hi, const char* unit, Availability a, const char* hint) {
    ImGui::BeginDisabled(a.blocked());
    const bool edited=ImGui::SliderInt(label,&value,lo,hi,unit,ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();
    explain(a,hint,false);
    return edited;
}
} // namespace r2w::features
