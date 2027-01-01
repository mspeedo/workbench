#include "diagnostics.h"
#include "reference.h"
#include "engine.h"
#include <cassert>
#include <cstdio>

int main() {
    using namespace fw_live;
    const auto api=fw_engine::make_api("test");
    publish_braking(true,false);
    assert(braking_options.load()==1);
    publish_braking(false,true);
    assert(braking_options.load()==2);

    // Check counterfactual predictions without advancing the live state.
    BrakeTrace trace;
    trace.begin(1);
    for (unsigned profile:{FW_STALKER,FW_CYBERPUNK}) {
        FWCamera c{};
        c.profile=profile; c.yaw_only=profile==FW_STALKER;
        c.brake=c.sampled=1;
        c.share=1; c.reach=.020; c.scale[0]=.000925; c.correction[0]=.04276;
        c.window=.004; c.period=.001; c.age=.0005; c.event_time=10000; c.frequency=1000000;
        c.samples[0][0]=30; c.samples[0][1]=20;
        FWLead actual{};
        api.predict(&c,&actual);
        const auto before=actual;
        trace.sample(1,api,c,actual);
        assert(actual.yaw==before.yaw && actual.decel[0]==before.decel[0]);
        auto& stats=profile==FW_STALKER ? trace.stalker : trace.cyberpunk;
        assert(stats.enabled==1 && stats.changed==1 && stats.shorter==1 && stats.peak>0);
        c.brake=0;
        trace.sample(1,api,c,actual);
        assert(stats.sampled==2 && stats.enabled==1);
    }
    trace.stop();
    trace.begin(2);
    trace.sample(1,api,FWCamera{},FWLead{});
    assert(!trace.stalker.sampled && !trace.cyberpunk.sampled);

    for (unsigned size:{4u,6u}) {
        FWHistory h{};
        FWObservation o{1,1,0,0,size,FW_INDEXED|FW_REFERENCE|FW_REPORTED,FW_STALKER,200,100};
        Reference prior{};
        unsigned reads=0;
        auto lookup=[&](uint32_t token,int64_t& x,int64_t& y,int64_t& t) {
            assert(token==UINT32_MAX);
            ++reads; x=10; y=20; t=100;
            return true;
        };
        for (;o.slot<size;++o.slot,++o.frame) {
            assert(prior.resolve(h,o,100,200,10000,lookup));
            assert(reads==1 && prior.x==10 && prior.y==20);
            FWDecision d{};
            api.step(&h,&o,&d);
            assert(d.source==2);
        }
        o.slot=0;
        assert(prior.resolve(h,o,100,200,10000,lookup) && reads==2);
        assert(!prior.resolve(h,o,101,200,10000,lookup));
        assert(!prior.resolve(h,o,100,1200,10000,lookup));
    }

    for (auto id:{FW_GENERIC,FW_STALKER,FW_CYBERPUNK}) {
        const auto& policy=fw_engine::policy(id);
        FWAxis a{};
        float x=.01f;
        auto vote=[&](int delay) {
            x=-x;
            const float camera=delay==2 ? .05f : delay ? -x : x;
            fw_engine::observe_axis(a,policy,x,camera,true);
        };
        fw_engine::observe_axis(a,policy,x,0,false);
        for(unsigned i=1;i<=policy.minimum;i++) {vote(1); assert(a.delayed==(i==policy.minimum));}
        for(int i=0;i<80;i++) {vote(2); assert(a.delayed);}
        for(int i=0;i<96;i++) vote(0);
        assert(!a.delayed);
        for(int i=0;i<80;i++) {vote(2); assert(!a.delayed);}
        for(int i=0;i<96;i++) vote(1);
        assert(a.delayed);
        fw_engine::observe_axis(a,policy,x,.5f,true);
        assert(!a.delayed && !a.votes);
    }
    puts("Braking diagnostics, marker reuse and sustained delay switches passed");
}
