"""Universal Streamline resource compatibility, after HUD/FP16 integration."""
Path("src/sl_tag_policy.h").write_text(insert("sl_tag_policy.h"),encoding="utf-8")
for unit in ("hooks.cpp","warp.cpp"):
    edit(unit,'#include "warp.h"', '#include "warp.h"\n#include "sl_tag_policy.h"')

# Both slSetTag entry points use this version-aware parser. Recover only the
# observer's local SlTag. Do not write to the SDK objects or resubmit the batch.
edit("hooks.cpp", """        if (!res || !guid_is(res, 0x3a9d70cf, 0x2418, 0x4b72, kResourceD4)) continue;""",
"""        if (!res || lifecycle > 2) continue;
        if (i >= 2 && !guid_is(tag, 0x4c6a5aad, 0xb445, 0x496c, kResourceTagD4)) continue;
        const bool recover = !guid_is(res, 0x3a9d70cf, 0x2418, 0x4b72, kResourceD4);
        if (recover) {
            uint8_t id[16];
            uint64_t version;
            if (stride < 64 || !safe_read(res + 8, id, sizeof(id)) ||
                !safe_read(res + 24, &version, sizeof(version)) ||
                !sl_tag::missing_id(id, version, type, lifecycle)) continue;
        }""")
edit("hooks.cpp", "        if (rtype != 0 /* eTex2d */ || !native) {",
"""        if (recover && state == ~0u) continue;
        if (rtype != 0 /* eTex2d */ || !native) {""")
edit("hooks.cpp", "        if (!safe_read(tag + 48, extent, sizeof(extent))) std::memset(extent, 0, sizeof(extent));",
"""        if (!safe_read(tag + 48, extent, sizeof(extent))) {
            if (recover || type == kBufferTypeUi || type == kBufferTypeUiAlpha) continue;
            std::memset(extent, 0, sizeof(extent));
        }""")
edit("hooks.cpp","        if (!r) continue;\n        if (first) {",
"""        if (!r) continue;
        if (recover) {
            static std::atomic<bool> reported{false};
            if (!reported.exchange(true))
                logf(Log::info, "Streamline: accepted a validated texture with missing resource ID (tag %u)", type);
        }
        if (first) {""")

# Share the live UI format conversion/allowlist with private GPU snapshots.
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
        ComPtr<ID3D12Device> owner;
        if (FAILED(t.resource->GetDevice(IID_PPV_ARGS(&owner))) ||
            (owner.Get() != g_dev.dev.Get() && owner.Get() != g_dev.native)) return false;
        std::lock_guard<std::mutex> lock(g_hud_mutex);
        if (!g_frame.bb_copy || !sl_tag::full_view(d.Width, d.Height, t.extent, g_frame.w, g_frame.h))
            return false;
    } else if ((format != DXGI_FORMAT_R16G16_FLOAT && format != DXGI_FORMAT_R32G32_FLOAT) ||""")
warp("const bool consumed = color && e.read_until && int32_t(t.index - e.index) > 0;",
     "const bool consumed = sl_tag::consumed(color || ui, e.read_until, t.index, e.index);")
warp("(!color && slot->index != t.index)", "(!color && !ui && slot->index != t.index)")
warp('t.type == 0 ? L"Reflex2Warp tagged depth"', 'ui ? L"FrameWarp temporary UI" : t.type == 0 ? L"Reflex2Warp tagged depth"')
warp("        if (ms_since(e.qpc) > lifetime) continue;", """        const bool ui_copy = e.snapshot && (&ring == &g_tags_ui || &ring == &g_tags_alpha);
        if (ms_since(e.qpc) > (ui_copy ? kDifferenceLifetimeMs : lifetime)) continue;""")
warp("""        if (t.until_present && t.has_index && g_settings.hud_enable && g_settings.hud_streamline)
            store_tag(t.type == 69 ? g_tags_alpha : g_tags_ui, t);""",
"""        auto& ring = t.type == 69 ? g_tags_alpha : g_tags_ui;
        const auto action = sl_tag::ui_action(g_settings.hud_enable && g_settings.hud_streamline,
            t.has_index, t.until_present, !g_settings.present_mode, t.list != nullptr);
        if (action == sl_tag::UiAction::retain) store_tag(ring, t);
        else if (action == sl_tag::UiAction::snapshot && snapshot_fg_tag(ring, t)) {
            static std::atomic<bool> reported{false};
            if (!reported.exchange(true))
                logf(Log::info, "Streamline: captured temporary UI tag %u for frame %u", t.type, t.index);
        }""")
