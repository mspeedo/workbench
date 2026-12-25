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
        }
    }
    D3D12_RANGE none{0,0};
    m.readback->Unmap(0,&none);
}
