#include "engine.h"
#include "record.h"
#include <cassert>
#include <fstream>

int main() {
    const auto api=fw_engine::make_api("test");
    assert(api.identify("stalker2-win64-shipping.exe")==FW_STALKER);
    assert(api.identify("cyberpunk2077.exe")==FW_CYBERPUNK);
    assert(api.identify("other-cyberpunk2077.exe")==FW_GENERIC);
    std::ofstream out("phase6.csv");
    out<<"frame,mfg_group,mfg_source,mfg_original,delay_learned,delay_applied,p6_v1\n";
    for (unsigned desired=0;desired<4;++desired) {
        FWHistory h{};
        FWObservation o{};
        o.frame=1+desired*1000;
        o.stream=desired+1;
        float old[2]{};
        for (unsigned group=0;group<80;++group) {
            o.token=0xfffffff0u+group;
            o.count=group%2 ? 4 : 6;
            o.previous=100+group*10;
            o.marker=o.previous+10;
            for (o.slot=0;o.slot<o.count;++o.slot,++o.frame) {
                o.flags=FW_INDEXED|FW_REFERENCE|FW_AUTO;
                if (group%3) o.flags|=FW_REPORTED;
                if (!o.slot) {
                    o.flags|=FW_MOTION;
                    for (int i=0;i<2;++i) {
                        o.input[i]=(group%2 ? -.017f : .012f)*(i?1:-1);
                        o.camera[i]=(desired&(1u<<i) ? old[i] : o.input[i])+.00003f;
                        old[i]=o.input[i];
                    }
                }
                fw_record::Event e{};
                e.valid=true;
                e.start=group==12 && o.slot==2;
                e.seed=h;
                e.input=o;
                FWDecision d{};
                api.step(&h,&o,&d);
                assert(d.group==o.frame-o.slot && d.original==(o.slot+1==o.count));
                assert(d.source==(group%3?2u:1u));
                assert(h.axis[0].votes==group);
                assert(d.applied==(group>=32 ? desired : 0));
                if (group>12 || (group==12 && o.slot>=2)) {
                    out<<o.frame<<','<<d.group<<','<<d.source<<','<<d.original<<','<<d.learned
                       <<','<<d.applied<<','<<fw_record::encode(e)<<'\n';
                }
            }
        }
        // A missing slot zero must not borrow a previous token's result.
        o.slot=1; ++o.token;
        FWDecision d{};
        api.step(&h,&o,&d);
        assert(!d.source && !d.applied && !h.count);
    }
    assert(out.good());
    FWHistory h{};
    FWDecision d{};
    FWObservation o{1,1,1,0,4,FW_INDEXED|FW_REFERENCE|FW_AUTO|FW_S2_MANUAL,FW_STALKER,20,10};
    api.step(&h,&o,&d);
    h.axis[0].delayed=h.axis[1].delayed=1;
    ++o.slot; ++o.frame;
    api.step(&h,&o,&d);
    assert(d.applied==1);
    ++o.frame; ++o.slot; ++o.stream;
    api.step(&h,&o,&d);
    assert(!d.applied && !d.source);
    o.flags=FW_INDEXED|FW_REFERENCE|FW_S2_MANUAL|FW_S2_DELAY;
    o.slot=0;
    api.step(&h,&o,&d);
    assert(d.applied==2);
    ++o.frame; ++o.slot; o.count=6;
    api.step(&h,&o,&d);
    assert(!d.source && d.applied==2);
    o.flags=0;
    api.step(&h,&o,&d);
    assert(!d.source && !d.applied);
    FWAxis a{};
    for (int i=0;i<100;++i) fw_engine::observe_axis(a,fw_engine::generic,.01f,.01f,i!=0);
    assert(!a.votes && !a.delayed);
    fw_record::Event e{};
    assert(!fw_record::decode("1 2 3",e));
}
