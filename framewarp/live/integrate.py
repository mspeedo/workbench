"""Install host adapters after production patches. Fail closed on upstream drift."""
from pathlib import Path
import shutil
from embed import embed

def install():
    root = Path(__file__).resolve().parent
    dest = Path('src/live')
    embed()
    dest.mkdir()
    for header in root.glob('*.h'):
        shutil.copyfile(header, dest/header.name)

    for unit,anchor,fields in (
        ("settings.h","    bool fg_fresh_mouse = true;","    bool live_remote = false, live_updates = false, fg_auto_delay = false, live_capture = false;"),
        ("settings.cpp",'    f("FGFreshMouse", s.fg_fresh_mouse);','    f("LiveRemote", s.live_remote);\n    f("LiveUpdates", s.live_updates);\n    f("FGAutoDelay", s.fg_auto_delay);\n    f("LivePipelineCapture", s.live_capture);')):
        p=Path("src")/unit
        s=p.read_text(encoding="utf-8")
        assert s.count(anchor)==1
        p.write_text(s.replace(anchor,fields+"\n"+anchor),encoding="utf-8")

    shader_test=Path("tools/check_shaders.cpp")
    text=shader_test.read_text(encoding="utf-8")
    a=text.index('    ok &= compile(kSightBlit')
    b=text.index('    ok &= compile(kCPScene',a)
    text=text[:a]+"""    std::string livePS,liveCS;
    if (!fw_live::sight_sources(kSightBlit,kSightPack,fw_engine::sight_body,fw_engine::pack_body,livePS,liveCS)) return 1;
    ok &= compile(livePS.c_str(),"live_sight","ps_main","ps_5_1",sight_blit);
    ok &= compile(liveCS.c_str(),"live_pack","main","cs_5_1",sight_pack);
"""+text[b:]
    shader_test.write_text('#include "../src/live/embedded.h"\n#include "../src/live/shader_text.h"\n'+text,encoding="utf-8")
    hooks=Path("src/hooks.cpp")
    src=hooks.read_text(encoding="utf-8")
    axis="const int forced_axis = s2ahead::force_z_up.load(std::memory_order_relaxed) ? 2 : 0;"
    assert src.count(axis)==1 and src.count('#include "warp.h"')==1
    src=src.replace('#include "warp.h"', '#include "warp.h"\n#include "live/runtime.h"')
    hooks.write_text(src.replace(axis,"""fw_live::Lease camera_engine;
        const bool force=s2ahead::force_z_up.load(std::memory_order_relaxed);
        const uint32_t profile=force ? uint32_t(FW_STALKER) : fw_live::profile_id(camera_engine);
        const int forced_axis=!force && profile==FW_STALKER ? 0 : int(fw_live::rules(camera_engine,profile).axis);"""),encoding="utf-8")
    for unit in ('main.cpp','warp.cpp'):
        p = Path('src')/unit
        s = p.read_text(encoding='utf-8')
        def change(old,new):
            nonlocal s
            assert s.count(old)==1, (unit,old)
            s = s.replace(old,new)
        def block(start,end,new):
            a=s.index(start)
            change(s[a:s.index(end,a)],new)
        if unit=='main.cpp':
            change('                    // Timing controls',(root/'timing_panel.inc').read_text(encoding="utf-8").rstrip())
            change('#include "rs.h"', '#include "rs.h"\n#include "live/feature_ui.h"')
            change('#include "rs.h"', '#include "rs.h"\n#include "live/runtime.h"')
            change('#include "rs.h"', '#include "rs.h"\n#include "live/panel.h"')
            change('    load_settings();','    load_settings();\n    fw_live::publish_braking(g_settings.s2_braking,g_settings.cp_braking);\n    fw_live::request(false);\n    if (g_settings.live_remote) fw_live::remote::configure(true,g_settings.live_updates);')
            change('    // Main settings','    if (fw_live::panel(s.live_remote,s.live_updates,s.live_capture)) { save_settings(); g_settings_dirty=false; }\n    // Main settings')
        else:
            change('#include "fresh_mouse.h"', '#include "fresh_mouse.h"\n#include "live/runtime.h"')
            change('p.trace=present_trace.row;\n    if (!begin_frame(p, st)) return;',
                   'p.trace=present_trace.row;\n    if (!begin_frame(p, st)) return;\n    fw_live::Lease engine;')
            start=s.index('View game_view(int64_t now, CamParams c, const GameTarget& target, int64_t x, int64_t y, float phase, PresentRow* diag) {')
            sig=s[start:s.index('{',start)+1]
            change(sig,sig+'\n    fw_live::Lease engine;')
            change('ensureSightPipeline(bbd.Format)', 'ensureSightPipeline(bbd.Format,s,*engine.operator->())')
            change('std::clamp(rawNits,0,2000)', 'std::clamp(int(float(std::clamp(rawNits,0,2000))*fw_live::rules(engine).nits_scale),0,2000)')
            anchor='    // A short group can miss its original.'
            change(anchor, """    FWSelection pick{};
    {
        fw_live::Lease phase;
        const FWResources info{p.w,p.h,p.depth_w,p.depth_h,uint32_t(p.generated),uint32_t(p.hud_match),
            uint32_t(f.native_ui),g_settings.weapon_depth,p.cam_match ? p.cam.vfov : 0.f,g_settings.weapon_mask_dilate};
        phase->resources(&fw_live::rules(phase),&info,&pick);
        if (!std::isfinite(pick.threshold)) pick.threshold=info.threshold;
        pick.threshold=std::clamp(pick.threshold,0.f,1.f);
        pick.dilation=std::min(pick.dilation,6u);
    }
"""+anchor)
            change('p.holdHud || own_mask || reuse_native || reuse_difference',
                   'p.holdHud || own_mask || (pick.allow_reuse && (reuse_native || reuse_difference))')
            change('p.depth_h, g_settings.weapon_depth,','p.depth_h, pick.threshold,')
            change('uint32_t(std::clamp(g_settings.weapon_mask_dilate, 0, 6))','pick.dilation')
            change('void warp_in_band(reshade::api::command_queue* queue,',
                   'void warp_in_band(reshade::api::swapchain* chain, reshade::api::command_queue* queue,')
            change('warp_in_band(queue, bb, frame, st);','warp_in_band(swapchain, queue, bb, frame, st);')
            change('    streamline_axis.reset();','    fw_live::swap_epoch.fetch_add(1);\n    streamline_axis.reset();')
            block('                // game_target already validated camera continuity','                target.previous = last_fresh;', '')
            anchor='    if (!timed) ++g_fg.untimed;'
            change(anchor,(root/'observe.inc').read_text(encoding="utf-8")+anchor)
            change('v.pan.pitch_marker = target.fresh.pitch_marker;', 'v.pan.pitch_marker = target.fresh.pitch_marker;\n                v.pan.yaw_marker = target.fresh.yaw_marker;')
            block('    if (t.horizon <= 0','\n}', '    return fw_live::Lease{}->horizon(t.horizon,t.reach,start,now);')
            block('    const float budget = kFrameEdge','    if (k == 1.0f)', '    const float k = fw_live::Lease{}->turn_scale(reach,c.vfov,c.aspect,v.yaw,v.pitch);\n')
            change('fg_lead_ticks(target.lead','engine->lead(target.lead')
            change('burst_pace_deadline(burst_pacer,','engine->pace(&burst_pacer,')
            change('            if (deadline > 0) {\n                if(trace)',
                   '''            // A faulty pacing experiment must never spin the host indefinitely.
            const auto checked_at = deadline > 0 ? qpc_now() : 0;
            if (deadline > 0 && deadline - checked_at <= qpc_freq()*18/1000) {
                if(trace)''')
            change('fresh_rotation(target.fresh,','engine->rotate(&target.fresh,')
            change('fresh_rotation_f(target.fresh,','engine->interpolate(&target.fresh,')
            change('c.pitch_per_count, yaw, pitch))','c.pitch_per_count, &yaw, &pitch))')
            change('c.pitch_per_count, ay, ap))','c.pitch_per_count, &ay, &ap))')
            block('                    if (aim_clock_step(v.pan','                        resume_fresh_bias(',"""                    if (engine->smooth(&v.pan,&prev,cont,first,now,target.interval,qpc_freq(),
                                       target.fresh_place,target.fresh_size,camera::mouse_packet_period_qpc(),
                                       target.smoothing_ms,&target.fresh,c.yaw_per_count,c.pitch_per_count)) {
""")
            change('soft_limit_2d(v.yaw, v.pitch,','engine->limit(&v.yaw, &v.pitch,')
            change('s.stats_scope || g_last_coverage <= g_settings.hud_max_coverage',
                   'fw_live::Lease{}->hud(s.stats_scope,g_last_coverage,g_settings.hud_max_coverage)!=0')
            change('g_last_scope_coverage || g_last_coverage <= g_settings.hud_max_coverage',
                   'fw_live::Lease{}->hud(g_last_scope_coverage,g_last_coverage,g_settings.hud_max_coverage)!=0')
            block('    } c{view, convert, float(w), float(h), std::clamp(g_settings.edge_blur',
                  '    L->SetGraphicsRoot32BitConstants(0, 8, &c, 0);',"""    } c{view, convert, float(w), float(h), 0.f, 0, mask_slot,
        uint32_t(previous) | (protect_repeats ? 2u : 0u) | extra_flags};
    fw_live::Lease{}->blit(w,h,g_settings.edge_blur,g_settings.hud_max_coverage,hud_limit,
                           &c.strength,&c.max_hud_pixels);
""")
            change('trace->submit=qpc_now();', 'trace->submit=qpc_now();\n        trace->overrun=engine->overrun_ms(trace->flushStart,trace->deadline,qpc_freq());')
        p.write_text(s,encoding='utf-8')

if __name__=='__main__':
    install()
