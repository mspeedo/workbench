// Called only on reuse of a completed presentation slot.
static void finishGunSample(Slot& s){
    namespace gd=gun_depth;
    auto& m=s.measure;
    if(!m.pending)return;
    m.pending=false;
    // Keep the producer timestamp lease through this read, then release on all exit paths.
    auto snapshot=std::move(m.raw);
    if(!gd::running.load() || m.batch!=gd::batch.load() || !s.fence_value || s.fence_value==m.oldFence)return;
    void* data=nullptr;
    D3D12_RANGE range{0,gd::bytes};
    if(FAILED(m.readback->Map(0,&range,&data)) || !data)return;
    {
        std::lock_guard<std::mutex> l(gd::guard);
        if(gd::running.load() && m.batch==gd::batch.load()){
            const auto* h=static_cast<const uint32_t*>(data);
            if(ms_since(gd::stamp)>500.){
                gd::result={};gd::hands={};
            }
            gd::result.add(h);
            gd::hands.add(h+2*gd::bins);
            gd::outside=h[4*gd::bins];gd::tooDeep=h[4*gd::bins+1];
            gd::activeLimit=m.cutoff;gd::stamp=m.recorded;
            ++gd::frames;
            const auto update=[&](unsigned id,depth_range::Test& test,const char* label){
                if(!(m.sources&(1u<<id)))return;
                test.add(h+gd::baseWords+id*depth_range::stride,m.recorded);
                if(test.validations && (test.validations==1 || test.validations%20==0))
                    logf(Log::info,"DepthRange %s n=%u fixed P/R %.3f/%.3f fit=%d [%.4f,%.4f%s P/R %.3f/%.3f FP=%llu missGun=%llu missHand=%llu",
                        label,test.validations,test.fixed.precision(),test.fixed.recall(),int(test.fitted),
                        depth_range::edge(test.band.lo),depth_range::edge(test.band.hi+1),test.band.hi==1900?"]":")",
                        test.held.precision(),test.held.recall(),(unsigned long long)test.held.fp,
                        (unsigned long long)(test.held.gun-test.held.hitGun),(unsigned long long)(test.held.hand-test.held.hitHand));
            };
            update(0,depth_range::nativeTest,"native");
            update(1,depth_range::streamTest,"Streamline");
        }
    }
    D3D12_RANGE none{0,0};
    m.readback->Unmap(0,&none);
}
