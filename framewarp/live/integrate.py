"""Install host adapters after production patches. Fail closed on upstream drift."""
from pathlib import Path
import shutil

def install():
    root = Path(__file__).resolve().parent
    dest = Path('src/live')
    dest.mkdir()
    for header in root.glob('*.h'):
        shutil.copyfile(header, dest/header.name)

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
            change('#include "rs.h"', '#include "rs.h"\n#include "live/panel.h"')
            change('    load_settings();','    load_settings();\n    fw_live::request(false);')
            change('    // Main settings','    fw_live::panel();\n    // Main settings')
        else:
            change('#include "fresh_mouse.h"', '#include "fresh_mouse.h"\n#include "live/host.h"')
            for name in ('warp_in_band','game_view'):
                start=s.index('void warp_in_band(' if name=='warp_in_band' else 'View game_view(int64_t now, CamParams c, const GameTarget& target, int64_t x, int64_t y, float phase, PresentRow* diag) {')
                sig=s[start:s.index('{',start)+1]
                change(sig,sig+'\n    fw_live::Lease engine;')
            block('    if (t.horizon <= 0','\n}', '    return fw_live::Lease{}->horizon(t.horizon,t.reach,start,now);')
            block('// How much of the screen\'s width','View limit_frame_turn','')
            block('    const float budget = kFrameEdge','    if (k == 1.0f)', '    const float k = fw_live::Lease{}->turn_scale(reach,c.vfov,c.aspect,v.yaw,v.pitch);\n')
            change('fg_lead_ticks(target.lead','engine->lead(target.lead')
            change('burst_pace_deadline(burst_pacer,','engine->pace(&burst_pacer,')
            change('fresh_rotation(target.fresh,','engine->rotate(&target.fresh,')
            change('fresh_rotation_f(target.fresh,','engine->interpolate(&target.fresh,')
            change('c.pitch_per_count, yaw, pitch))','c.pitch_per_count, &yaw, &pitch))')
            change('c.pitch_per_count, ay, ap))','c.pitch_per_count, &ay, &ap))')
            block('                    if (aim_clock_step(v.pan','                        double mx =',"""                    if (engine->smooth(&v.pan,&prev,cont,first,now,target.interval,qpc_freq(),
                                       target.fresh_place,target.fresh_size,camera::mouse_packet_period_qpc(),
                                       target.smoothing_ms,&target.fresh,c.yaw_per_count,c.pitch_per_count)) {
""")
            change('soft_limit_2d(v.yaw, v.pitch,','engine->limit(&v.yaw, &v.pitch,')
        p.write_text(s,encoding='utf-8')

if __name__=='__main__':
    install()
