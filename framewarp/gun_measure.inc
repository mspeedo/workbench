// Called only on reuse of a completed presentation slot.
static void finishGunSample(Slot& s){
    namespace gd=gun_depth;
    auto& m=s.measure;
    if(!m.pending)return;
    m.pending=false;
    if(!gd::running.load() || m.batch!=gd::batch.load() || !s.fence_value || s.fence_value==m.oldFence)return;
    void* data=nullptr;
    D3D12_RANGE range{0,gd::bytes};
    if(FAILED(m.readback->Map(0,&range,&data)) || !data)return;
    {
        std::lock_guard<std::mutex> l(gd::guard);
        auto& r=gd::result;
        if(gd::running.load() && m.batch==gd::batch.load() && r.add(static_cast<const uint32_t*>(data))){
            if(r.n==gd::goal){
                gd::running=false;
                logf(Log::info,"GunDepth batch %u: core %.2fm edges %.2fm interior max %.2fm (%u samples, %u rejected)",
                    m.batch,r.median(r.core)*.01,r.median(r.edge)*.01,r.median(r.peak)*.01,r.n,r.rejected);
            }
        }
    }
    D3D12_RANGE none{0,0};
    m.readback->Unmap(0,&none);
}
