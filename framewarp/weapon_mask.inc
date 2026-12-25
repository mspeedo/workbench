// The presentation queue orders the persistent metre value. Slot references
// prevent the producer from reclaiming a result while the resolve reads it.
static bool prepare_weapon(Prep& p,Frame& f,Slot& s,ID3D12GraphicsCommandList* L,UINT base){
    const bool active=g_dev.pso_weapon_resolve && weapon::enabled.load(std::memory_order_relaxed) && g_settings.cp_hud &&
        g_settings.cp_weapon_depth && g_fg.on && p.by_index && !g_overlay_mode && p.weaponQueue;
    if(!active)return false;
    if(!f.weaponHistory){
        f.weaponHistory=make_buffer(4,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                     D3D12_RESOURCE_STATE_COMMON,L"FrameWarp weapon depth");
        if(!f.weaponHistory)return false;
        f.weaponQueue=p.weaponQueue;
    }
    if(f.weaponQueue!=p.weaponQueue)return false;
    s.weaponHistory=f.weaponHistory;
    auto* history=f.weaponHistory.Get();
    write_uav_raw(base+kMaskUav+1,history,4);
    barrier(L,history,D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    const auto session=weapon::generation.load();
    bool reset=false;
    if(f.weaponGroup.begin(p.present_index,session,reset)){
        if(f.depth_ok && f.depth_index==p.present_index && p.depth_source==DepthSource::streamline && p.depth_match==2)
            s.weaponSample=weapon::pick(p.present_index,session);
        if(s.weaponSample)reset|=f.weaponGroup.change(s.weaponSample->gun);
        if(s.weaponSample || reset){
            ID3D12Resource* raw=s.weaponSample?s.weaponSample->output.Get():nullptr;
            D3D12_SHADER_RESOURCE_VIEW_DESC d{};
            d.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            d.Format=DXGI_FORMAT_R32_TYPELESS;d.ViewDimension=D3D12_SRV_DIMENSION_BUFFER;
            d.Buffer.NumElements=2;d.Buffer.Flags=D3D12_BUFFER_SRV_FLAG_RAW;
            g_dev.dev->CreateShaderResourceView(raw,&d,cpu_at(base+kMaskSrv+2));
            if(raw)barrier(L,raw,D3D12_RESOURCE_STATE_COMMON,kNpsr);
            struct {float a,b;UINT reset,valid;} c{f.weaponA,f.weaponB,UINT(reset),UINT(raw!=nullptr)};
            L->SetPipelineState(g_dev.pso_weapon_resolve.Get());
            L->SetComputeRoot32BitConstants(0,4,&c,0);
            L->SetComputeRootDescriptorTable(1,gpu_at(base+kMaskSrv));
            L->SetComputeRootDescriptorTable(2,gpu_at(base+kMaskUav));
            L->Dispatch(1,1,1);
            D3D12_RESOURCE_BARRIER sync{};sync.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;sync.UAV.pResource=history;
            L->ResourceBarrier(1,&sync);
            if(raw)barrier(L,raw,kNpsr,D3D12_RESOURCE_STATE_COMMON);
        }
    }
    return true;
}
