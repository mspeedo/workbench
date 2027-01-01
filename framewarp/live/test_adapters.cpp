#include "engine.h"
#include "filters.h"
#include "shader_text.h"
#include <cassert>
#include <random>
#include <cstdio>

int main() {
    const auto api=fw_engine::make_api("test");
    FWAdapter cp{},s2{},generic{};
    api.adapter("cyberpunk2077.exe",FW_CYBERPUNK,&cp);
    api.adapter("stalker2-win64-shipping.exe",FW_STALKER,&s2);
    api.adapter("unknown.exe",FW_GENERIC,&generic);
    assert(fw_rules::valid(cp) && fw_rules::valid(s2) && fw_rules::valid(generic));
    assert(fw_rules::optic(cp,0)==6 && fw_rules::optic(generic,cp.optics[0])==6);
    assert(fw_rules::optic(cp,cp.optics[1])==1);
    cp.optics[1]=1234;
    assert(fw_rules::optic(cp,1234)==1 && fw_rules::optic(cp,r2w::cp_profile::sightDiscardPS)==6);
    assert(!fw_rules::translucent(generic,7,1,true));
    generic.blend_mask=3;
    assert(!fw_rules::translucent(generic,7,1,true));
    generic.translucent[1]=7;
    assert(fw_rules::translucent(generic,7,1,true));
    assert(!fw_rules::translucent(generic,7,4,true));
    assert(!fw_rules::translucent(generic,8,2,true));
    assert(fw_rules::prefer(cp,1499,.5f,true,.4f) && !fw_rules::prefer(cp,1501,.5f,true,.4f));
    cp.prefer_short=1;
    assert(fw_rules::prefer(cp,10,.4f,true,.5f));
    FWResources in{};
    in.threshold=.02f; in.dilation=5; in.matched=1;
    FWSelection pick{};
    api.resources(&cp,&in,&pick);
    assert(pick.threshold==.02f && pick.dilation==5 && pick.allow_reuse);
    cp.extra_dilation=3; cp.strict_hud=1; cp.depth_scale=2;
    api.resources(&cp,&in,&pick);
    assert(pick.threshold==.04f && pick.dilation==6 && !pick.allow_reuse);
    cp.extra_dilation=20;
    assert(!fw_rules::valid(cp));
    std::string ps,cs;
    assert(!fw_live::sight_sources("missing","missing","p","c",ps,cs));
    assert(fw_live::sight_sources("root\n// FW_SIGHT_BEGIN\nold\n// FW_SIGHT_END\ntail",
        "prefix\n// FW_PACK_BEGIN\nold","new\n","pack",ps,cs));
    assert(ps=="root\nnew\n// FW_SIGHT_END\ntail" && cs=="prefix\npack");

    // Check adapter marshaling against the Phase 6 camera functions. Exercise
    // both game clocks, braking toggles, yaw-only PVR, packet gaps and turns.
    std::mt19937 rand(43);
    for (unsigned profile:{FW_CYBERPUNK,FW_STALKER}) {
        const bool stalker=profile==FW_STALKER;
        FWLead actual{};
        r2w::braking::Axis brakes[2]{};
        for (int n=0;n<20000;++n) {
            FWCamera c{};
            c.profile=profile; c.yaw_only=stalker && n%2;
            c.brake=(n/500)%2; c.sampled=n%31!=0;
            c.event_time=1000000+16000LL*n; c.frequency=1000000;
            c.share=.5+.01*(n%100); c.reach=.016;
            c.window=stalker?.004:.005; c.period=n%11?.001:.008; c.age=.0005*(n%8);
            c.scale[0]=.0004; c.scale[1]=-.0003;
            c.correction[0]=.03; c.correction[1]=.02;
            c.pitch_deg=10; c.pitch_rad=c.pitch_deg*r2w::s2ahead::rad;
            if (!c.yaw_only) { c.unread[0]=2; c.unread[1]=-3; }
            if (!stalker) c.stick[0]=.2;
            double v[2]{},conf[2]{};
            for (int i=0;i<2;++i) {
                if (!c.brake) brakes[i]={};
                if (!c.sampled || (i && c.yaw_only)) continue;
                auto& w=c.samples[i];
                w[0]=int(rand()%41)-20; w[2]=int(rand()%41)-20;
                v[i]=stalker ? r2w::s2ahead::adaptive_velocity(w[0],-w[2],c.window,c.age,c.period,conf[i],c.brake!=0) : w[0]/c.window;
                if (c.brake) v[i]=brakes[i].limit(v[i],w,c.window,c.period,c.age,c.reach*c.share,
                    c.scale[i],c.correction[i],c.event_time,c.frequency,!stalker);
            }
            double yaw=0,pitch=0;
            if (stalker) {
                const r2w::s2ahead::Forecast model{c.reach,c.scale[0],c.scale[1],c.correction[0]};
                auto lead=model.predict(c.share,c.pitch_deg,c.unread[0],c.unread[1],v[0],v[1],std::max(conf[0],conf[1]));
                yaw=lead.yaw; pitch=c.yaw_only ? 0 : lead.pitch;
            } else r2w::cp_math::compute_draw_ahead_lead(c.share,c.reach,2,-3,v[0],v[1],
                    c.scale[0],c.scale[1],.2,0,c.pitch_rad,yaw,pitch);
            api.predict(&c,&actual);
            assert(std::abs(yaw-actual.yaw)<1e-10 && std::abs(pitch-actual.pitch)<1e-10);
            for (int i=0;i<2;++i) assert(brakes[i].stamp==actual.stamp[i] && brakes[i].brake==actual.decel[i]);
        }
    }
    puts("Adapter filters, resource selection and 40000 camera samples passed");
}
