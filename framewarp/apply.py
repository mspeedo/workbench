"""Apply once to a clean JeanueOW/reflex2warp checkout at 0108301dee0c2bd22b558ed5398cdd1512f062fd."""
from pathlib import Path

def edit(name, old, new):
    path = Path("src", name)
    code = path.read_text(encoding="utf-8")
    assert code.count(old) == 1, (name, old)
    path.write_text(code.replace(old, new), encoding="utf-8")

Path("src/fg_lead.h").write_text(r'''#pragma once
#include <algorithm>
#include <cstdint>

namespace r2w {
// The caller already validated camera continuity and limited the horizon to
// one picture interval or 1/60 s. Never advance further, even with bad INI values.
inline int64_t fg_lead_ticks(int64_t budget, int64_t frequency, int percent, int cap_ms) {
    if (budget <= 0 || frequency <= 0) return 0;
    percent = std::clamp(percent, 10, 100);
    cap_ms = std::clamp(cap_ms, 0, 17);
    const auto scaled = budget / 100 * percent + budget % 100 * percent / 100;
    const auto cap = cap_ms ? frequency / 1000 * cap_ms + frequency % 1000 * cap_ms / 1000 : budget;
    // Zero means "no FG" in game_view. Preserve the FG path at low tick resolutions.
    return std::max<int64_t>(1, std::min(scaled, cap));
}
}
''', encoding="utf-8")
edit("settings.h", "int present_mode = 1;", """int fg_advance_percent = 100;
    int fg_max_ms = 0;
    int present_mode = 0;""")
edit("settings.cpp", 'f("PresentMode", s.present_mode);', '''f("PresentMode", s.present_mode);
    f("FGAdvancePercent", s.fg_advance_percent);
    f("FGMaxLeadMs", s.fg_max_ms);''')
edit("settings.cpp", "void load_settings() {", "static void read_settings_file() {")
edit("settings.cpp", "void save_settings() {", """void load_settings() {
    read_settings_file();
    auto& s = g_settings;
    s.fg_advance_percent = std::clamp(s.fg_advance_percent, 10, 100);
    s.fg_max_ms = std::clamp(s.fg_max_ms, 0, 17);
}

void save_settings() {""")
edit("settings.cpp", '#include <cstdio>', '#include <algorithm>\n#include <cstdio>')
edit("warp.h", "bool movement_warped = false;", """double fg_budget_ms = 0, fg_target_ms = 0;
    bool movement_warped = false;""")
edit("warp.cpp", '#include "warp.h"', '#include "warp.h"\n#include "fg_lead.h"')
edit("warp.cpp", "const bool timed = game_target(p, cam, target);", """const bool timed = game_target(p, cam, target);
    st.fg_budget_ms = st.fg_target_ms = 0;
    if (timed && g_fg.on) {
        st.fg_budget_ms = qpc_ms(target.lead);
        target.lead = fg_lead_ticks(target.lead, qpc_freq(),
            g_settings.fg_advance_percent, g_settings.fg_max_ms);
        st.fg_target_ms = qpc_ms(target.lead);
    }""")
edit("main.cpp", 'NAME = "Reflex2Warp";', 'NAME = "Universal FrameWarp (preview)";')
edit("main.cpp", "if (s.present_mode || !st.fg_on) {", """if (!s.present_mode && s.fg_support) {
            changed(ImGui::SliderInt("FG draw ahead", &s.fg_advance_percent, 10, 100, "%d%%", 0));
            changed(ImGui::SliderInt("FG maximum lead", &s.fg_max_ms, 0, 17,
                                    s.fg_max_ms ? "%d ms" : "Auto", 0));
            if (ImGui::Button("Reset FG timing")) {
                s.fg_advance_percent = 100;
                s.fg_max_ms = 0;
                changed(true);
            }
            if (st.fg_on && !st.overlay_mode && st.fg_budget_ms > 0)
                ImGui::Text("FG target %.2f ms of %.2f ms available (prediction only)",
                            st.fg_target_ms, st.fg_budget_ms);
            else ImGui::TextDisabled("Waiting for a timed FG picture");
        }
        if (s.present_mode || !st.fg_on) {""")
