Path("src/side_bars.h").write_text(insert("side_bars.h"), encoding="utf-8")
edit("settings.h","    float edge_blur = 1.0f;", """    int side_bars = 0; // 0 off, 1 manual pixels per side, 2 automatic
    int side_pixels = 160;
    float edge_blur = 1.0f;""")
edit("settings.cpp",'    f("EdgeBlur", s.edge_blur);','''    f("SideBars", s.side_bars);
    f("SideBarPixels", s.side_pixels);
    f("EdgeBlur", s.edge_blur);''')
edit("settings.cpp","    auto& s = g_settings;","""    auto& s = g_settings;
    if (s.side_bars<0 || s.side_bars>2) s.side_bars=0;
    s.side_pixels=std::clamp(s.side_pixels,0,4096);""")
edit("main.cpp",'#include "settings.h"', '#include "settings.h"\n#include "side_bars.h"')
edit("main.cpp",'        ImGui::TextDisabled("Mirrors and softens the scenery at uncovered edges. Set to zero to disable.");','''        ImGui::TextDisabled("Mirrors and softens the scenery at uncovered edges. Set to zero to disable.");
        const char* bar_modes[]={"Off","Manual","Auto"};
        changed(ImGui::Combo("Black side bars", &s.side_bars, bar_modes, 3));
        if (s.side_bars) {
            if (s.side_bars==1)
                changed(ImGui::SliderInt("Width per side", &s.side_pixels, 0,
                    st.width ? int(std::min(4096u,st.width/4)) : 1024, "%d px", 0));
            else
                ImGui::TextWrapped("Estimates side exposure for FG rotation. Top and bottom edges and nearby moving objects may still show artifacts.");
            if (st.width && st.height) {
                const auto px=side_bar_width(s.side_bars,s.side_pixels,st.width,st.height,
                    st.vfov_deg*.01745329252f,s.max_angle*.01745329252f,
                    s.fg_fresh_mouse && s.fg_subpixel && (s.edge_blur>.01f || s.side_bars!=0));
                ImGui::TextDisabled("%u px per side | %u x %u visible",px,st.width-2*px,st.height);
            }
            ImGui::TextWrapped("Covers the outside of the picture including HUD elements. The center stays at its original scale.");
        }''')
warp('#include "settings.h"', '#include "settings.h"\n#include "side_bars.h"')
warp("    bool cp_active=false;", "    bool cp_active=false;\n    float last_matched_vfov=0.f;")
warp("const float fraction = !c.direct ? 0.025f :", "const float fraction = !c.direct ? normal_turn_budget :")
warp("struct CamParams {", "struct CamParams {\n    bool bars_cover_yaw=false;")
warp("    c.pitch0 = p.cam_match && p.cam.orientation_ok ? p.cam.pitch : 0.0f;",
     """    c.bars_cover_yaw=bars_cover_wide_yaw(g_settings.side_bars,g_settings.side_pixels,p.w,p.h,c.vfov,c.max_angle);
    c.pitch0 = p.cam_match && p.cam.orientation_ok ? p.cam.pitch : 0.0f;""")
warp("""            const float budget = (target.rotation_only && g_settings.edge_blur > 0.01f) ? 0.045f : 0.025f;
            const auto edge_lim = [&](float tangent) {""",
     """            const bool blur=target.rotation_only && g_settings.edge_blur > 0.01f;
            const auto edge_lim = [&](float tangent,bool horizontal) {
                const float budget=(blur || (horizontal && target.rotation_only && c.bars_cover_yaw))
                    ? wide_turn_budget : normal_turn_budget;""")
warp("const float yaw_lim = edge_lim(tan_x), pitch_lim = edge_lim(tan_y);",
     "const float yaw_lim = edge_lim(tan_x,true), pitch_lim = edge_lim(tan_y,false);")
warp("void set_blit_params(", """// Only clear the outer strips in the output target. Scissoring the final
// blit avoids sampling the hidden border without changing the viewport.
D3D12_RECT visible_area(ID3D12GraphicsCommandList* list,D3D12_CPU_DESCRIPTOR_HANDLE rtv,
                        uint32_t w,uint32_t h,const CamParams& cam,float vfov_override=0.f) {
    const auto& s=g_settings;
    const float vfov=vfov_override>.05f && vfov_override<3.f ? vfov_override : cam.vfov;
    const LONG inset=LONG(side_bar_width(s.side_bars,s.side_pixels,w,h,vfov,cam.max_angle,
                      s.fg_fresh_mouse && s.fg_subpixel && (s.edge_blur>.01f || s.side_bars!=0)));
    if (inset) {
        const D3D12_RECT strips[2]={{0,0,inset,LONG(h)},{LONG(w)-inset,0,LONG(w),LONG(h)}};
        const float black[4]={0.f,0.f,0.f,1.f};
        list->ClearRenderTargetView(rtv,black,2,strips);
    }
    return {inset,0,LONG(w)-inset,LONG(h)};
}

void set_blit_params(""")
warp("    fg_camera(p, cam);\n    if(observe && bench.mode>=6) {",
     "    fg_camera(p, cam);\n    if (p.cam_match && cam.vfov>.05f && cam.vfov<3.f) f.last_matched_vfov=cam.vfov;\n    if(observe && bench.mode>=6) {")
warp("        const D3D12_RECT sc{0, 0, LONG(w), LONG(h)};",
     "        const float bar_vfov=(!p.cam_match && f.last_matched_vfov>.05f) ? f.last_matched_vfov : cam.vfov;\n        const D3D12_RECT sc=visible_area(L,rtv,w,h,cam,bar_vfov);")
warp("        const D3D12_RECT sc{0, 0, LONG(td.Width), LONG(td.Height)};",
     "        const D3D12_RECT sc=visible_area(L,rtv,uint32_t(td.Width),td.Height,shown.cam);")
warp("""    }
    const bool captured=trace && present_trace.visual""","""    } else if (g_settings.side_bars && !big_ui) {
        // A missing camera match in one FG slot must not flash or twitch the edges.
        const auto bar_rtv=rtv_at(UINT(p.slot_index));
        D3D12_RENDER_TARGET_VIEW_DESC desc{};
        desc.Format=typed_format(f.format);
        desc.ViewDimension=D3D12_RTV_DIMENSION_TEXTURE2D;
        g_dev.dev->CreateRenderTargetView(bb,&desc,bar_rtv);
        const float bar_vfov=(!p.cam_match && f.last_matched_vfov>.05f) ? f.last_matched_vfov : cam.vfov;
        visible_area(L,bar_rtv,w,h,cam,bar_vfov);
    }
    const bool captured=trace && present_trace.visual""")
warp("            st.pivot = g_status.pivot;", """            st.vfov_deg = g_status.vfov_deg;
            st.pivot = g_status.pivot;""")
