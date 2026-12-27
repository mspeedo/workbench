"""Apply the STALKER 2 changes after the other warp.cpp patches."""
Path("src/stalker2.h").write_text(insert("stalker2.h"), encoding="utf-8")
warp('#include "warp.h"', '#include "warp.h"\n#include "stalker2.h"')
warp("std::mutex g_hud_mutex;", "bool is_stalker2();\nstd::mutex g_hud_mutex;")
warp('    logf(Log::info, "frame textures created:', '''    if (is_stalker2())
        logf(Log::info, "STALKER2 Phase 1: %ux%u format=%d HUD=%d Streamline=%d FG support=%d present mode=%d",
             w, h, int(format), int(g_settings.hud_enable), int(g_settings.hud_streamline),
             int(g_settings.fg_support), int(g_settings.present_mode));
    logf(Log::info, "frame textures created:''')

# Use the exact same typed view allowlist for live UI and temporary snapshots.
source = Path("src/warp.cpp").read_text(encoding="utf-8")
anchor = "bool pick_ui(Prep& p, TagRing& ring, bool alpha_only) {"
start = source.index("    DXGI_FORMAT fmt = d.Format;", source.index(anchor))
stop = source.index("    p.sl_ui = tag;", start)
formats = source[start:stop]
warp(formats, """    DXGI_FORMAT fmt = d.Format;
    if (!supported_ui_format(fmt, alpha_only)) return false;
""")
warp(anchor, "bool supported_ui_format(DXGI_FORMAT& fmt, bool alpha_only) {\n" +
     formats.split("\n", 1)[1] + "    return true;\n}\n\n" + anchor)

# UI source is copied, never sampled directly. Reject unknown states, partial
# views and other queues. The regular tag ring owns the copy and fence lifetime.
warp("    const bool color = t.type == 2;", """    const bool color = t.type == 2;
    const bool ui = t.type == 23 || t.type == 69;
    if (ui) {
        const unsigned reads = D3D12_RESOURCE_STATE_COPY_SOURCE |
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        if (!t.state || ((t.state & ~reads) && t.state != D3D12_RESOURCE_STATE_RENDER_TARGET &&
                         t.state != D3D12_RESOURCE_STATE_UNORDERED_ACCESS)) return false;
    }""")
warp("(!color && !(t.state & kNpsr))", "(!color && !ui && !(t.state & kNpsr))")
warp("    } else if ((format != DXGI_FORMAT_R16G16_FLOAT && format != DXGI_FORMAT_R32G32_FLOAT) ||",
     """    } else if (ui) {
        if (!supported_ui_format(format, t.type == 69)) return false;
        std::lock_guard<std::mutex> lock(g_hud_mutex);
        if (!g_frame.bb_copy || !stalker2::full_view(d.Width, d.Height, t.extent, g_frame.w, g_frame.h))
            return false;
    } else if ((format != DXGI_FORMAT_R16G16_FLOAT && format != DXGI_FORMAT_R32G32_FLOAT) ||""")
warp("const bool consumed = color && e.read_until", "const bool consumed = (color || ui) && e.read_until")
warp("(!color && slot->index != t.index)", "(!color && !ui && slot->index != t.index)")
warp('t.type == 0 ? L"Reflex2Warp tagged depth"', 'ui ? L"FrameWarp temporary UI" : t.type == 0 ? L"Reflex2Warp tagged depth"')
marker = "// How far in front of the camera it turns around (0: around itself)."
warp(marker, insert("stalker2.inc") + "\n" + marker)
warp("""        if (t.until_present && t.has_index && g_settings.hud_enable && g_settings.hud_streamline)
            store_tag(t.type == 69 ? g_tags_alpha : g_tags_ui, t);""",
     """        if (!g_settings.hud_enable || !g_settings.hud_streamline) return;
        auto& ring = t.type == 69 ? g_tags_alpha : g_tags_ui;
        if (is_stalker2()) observe_stalker_ui(t, ring);
        else if (t.until_present && t.has_index) store_tag(ring, t);""")
warp("        s.held[4] = p.sl_ui.res;", """        if (native && is_stalker2())
            ++(p.alpha_only ? s2_alpha : s2_color).selected;
        s.held[4] = p.sl_ui.res;""")
warp("        trace->hud=p.hud_used;", """        trace->hud=p.hud_used;
        trace->sceneSource=int(p.hud_source);
        trace->sceneMatch=p.hud_match;
        trace->uiTag=p.sl_ui.res ? (p.alpha_only ? 69 : 23) : 0;
        trace->uiSnapshot=p.sl_ui.snapshot;
        trace->uiMeasured=p.hud_measured && p.sl_ui.res;
        trace->depthSource=int(p.depth_source);
        trace->depthWidth=p.depth_w;
        trace->depthHeight=p.depth_h;
        trace->motionUsed=p.character_motion;""")
