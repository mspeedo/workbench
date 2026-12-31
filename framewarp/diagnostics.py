"""Last pass over the generated FrameWarp sources. Capture is the only log sink."""
Path("src/capture_log.h").write_text(insert("capture_log.h"), encoding="utf-8")
edit("common.h", "#include <psapi.h>", '#include <psapi.h>\n#include "capture_log.h"')
edit("common.h", '// Writes to ReShade.log (prefixed with "Reflex2Warp: ").',
     '// Buffered only during a manual diagnostic recording.')
edit("main.cpp", 'void logf(Log level, const char* fmt, ...) {',
'''void logf(Log level, const char* fmt, ...) {
    if (!fw_capture::active()) return;''')
edit("main.cpp", '    reshade::log::message(static_cast<reshade::log::level>(level), text);',
     '    fw_capture::messages.append(qpc_now(),int(level),text);')
# The MFG object is built separately. Use only primitive types at this boundary.
with Path('src/main.cpp').open('a',encoding='utf-8') as out:
    out.write('''
extern "C" bool FWLoggingActive() { return fw_capture::active(); }
extern "C" void FWLogMfg(int level,const char* text) {
    fw_capture::messages.append(r2w::qpc_now(),level,text);
}
''')

ui=Path("src/main.cpp").read_text(encoding="utf-8")
old=ui.index('        if (ImGui::Button("Trace two frames to ReShade.log"))')
edit("main.cpp",ui[ui.rindex("        const hud::Status hs",0,old):ui.index("        if (!s.present_mode) {",old)],"")
edit("main.cpp","    hud::on_present(g_warp.present_count());","")
edit("main.cpp"," Native camera, look and marker hooks disabled. See ReShade.log.",
     " Native camera, look and marker hooks disabled.")
# The old HUD tracer's private request flag was its only activation path.
hud=Path("src/hud_capture.cpp").read_text(encoding="utf-8")
i=hud.index("bool tracing(uint64_t frame) {")
edit("hud_capture.cpp",hud[i:hud.index("\n}",i)+2],"constexpr bool tracing(uint64_t) { return false; }")

# Avoid timers, locking, tag enumeration and log-only formatting outside capture.
warp("    log_camera_changes();","    if (fw_capture::active()) log_camera_changes();")
warp("void log_hud_measurement(HudSource source, float coverage, int verdict, uint64_t frame) {",
     "void log_hud_measurement(HudSource source, float coverage, int verdict, uint64_t frame) {\n    if (!fw_capture::active()) return;")
warp("    if ((logged < 3 || ms_since(last_logged)", "    if (fw_capture::active() && (logged < 3 || ms_since(last_logged)")
warp("        if (ms_since(last_log) >= 5000.0)", "        if (fw_capture::active() && ms_since(last_log) >= 5000.0)")
warp("    if (ms_since(last_log) >= 3000.0)", "    if (fw_capture::active() && ms_since(last_log) >= 3000.0)")
warp("if (ms_since(last_turn_log) >= 3000.0)", "if (fw_capture::active() && ms_since(last_turn_log) >= 3000.0)")
warp("if (qpc_ms(qpc_now() - fg_stats_start) >= 10000.0)", "if (fw_capture::active() && qpc_ms(qpc_now() - fg_stats_start) >= 10000.0)")
warp("if (!g_pres_shown.load()) {\n        next_report = 0;", "if (!fw_capture::active() || !g_pres_shown.load()) {\n        next_report = 0;")
warp("            save_settings();\n            const camera::Sensitivity m = camera::measured();",
     "            save_settings();\n            if (fw_capture::active()) {\n            const camera::Sensitivity m = camera::measured();")
warp('m.pitch > 0.0f ? "inverted" : "not inverted");','m.pitch > 0.0f ? "inverted" : "not inverted");\n            }')
warp("if (ms_since(last_log) > 10000.0) {\n        logf", "if (fw_capture::active() && ms_since(last_log) > 10000.0) {\n        logf")
# Rotate FG report counters once on entry, discarding pre-capture counts.
# Always advance cadence and notify the camera even when diagnostics are off.
warp("    static int64_t last_log = 0;\n    if (ms_since(last_log) > 10000.0) {\n        last_log = qpc_now();",
'''    static int64_t last_log = 0;
    static uint64_t session = 0;
    if (!fw_capture::active()) return;
    const auto current_session=fw_capture::messages.session.load(std::memory_order_relaxed);
    if (session!=current_session || ms_since(last_log)>10000.0) {
        last_log=qpc_now();
        if (session!=current_session) {
            session=current_session;
            hooks::g_info.fg_matches.exchange(0);
            hooks::g_info.fg_reports.exchange(0);
        } else {''')
warp('        g_fg.batches = g_fg.reported = 0;\n        g_fg.misses = {};\n','')
warp('        g_fg.draws = g_fg.rejected_draws = g_fg.unwarped = 0;',
'''        }
        g_fg.batches = g_fg.reported = 0;
        g_fg.misses = {};
        g_fg.draws = g_fg.rejected_draws = g_fg.unwarped = 0;''')
warp('        if (first) {\n            ++g_fg.batches;', '        if (!fw_capture::active()) return;\n        if (first) {\n            ++g_fg.batches;')
warp('const unsigned seq=++events;', 'const unsigned seq=fw_capture::active()?++events:0;')
warp('if (seq<=3 || seq%600==0)', 'if (seq && (seq<=3 || seq%600==0))')
warp('if (++samples<=5 || samples%300==0)', 'if (fw_capture::active() && (++samples<=5 || samples%300==0))')
for unit in ('hooks.cpp','warp.cpp'):
    edit(unit,'if (!reported.exchange(true))\n                logf(Log::info, "Streamline:',
         'if (fw_capture::active() && !reported.exchange(true))\n                logf(Log::info, "Streamline:')
def hook(a,b): edit('hooks.cpp',a,b)
hook('const bool first = first_tag_of_type(type);','const bool first = fw_capture::active() && first_tag_of_type(type);')
hook('log_hudless_change(r, state, extent, lifecycle, first);','if (fw_capture::active()) log_hudless_change(r, state, extent, lifecycle, first);')
hook('if (!logged.exchange(true))\n        logf(Log::info,','if (fw_capture::active() && !logged.exchange(true))\n        logf(Log::info,')
hook('if ((logged.fetch_or(log_bit) & log_bit) == 0)', 'if (fw_capture::active() && (logged.fetch_or(log_bit) & log_bit) == 0)')
hook('''                ++g_info.fg_reports;
                if (camera::note_batch(clip_to_prev, picture, generated, now)) ++g_info.fg_matches;''',
'''                const bool matched=camera::note_batch(clip_to_prev, picture, generated, now);
                if (fw_capture::active()) {
                    ++g_info.fg_reports;
                    if (matched) ++g_info.fg_matches;
                }''')
