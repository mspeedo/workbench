// One compact buffer per swap-chain frame context. Reuse across the entire
// generated-frame burst. Writes and reads are ordered on the present queue.
bool packSight(Prep& p,Frame& f,Slot& s,unsigned flags){
    const int64_t stamp0=s.holo[0]?s.holo[0]->stamp:0,stamp1=s.holo[1]?s.holo[1]->stamp:0;
    if(!g_dev.sight_pso || !g_dev.curvePSO)return false;
    if(!p.generated && (!p.cp_src || !f.cp_color))return false;
    if(p.generated && (!f.sightReady || stamp0!=f.sightStamp[0] || stamp1!=f.sightStamp[1]))return false;
    if(stamp0!=f.sightStamp[0] || stamp1!=f.sightStamp[1]){
        f.sightReady=false;
        f.sightStamp[0]=stamp0;f.sightStamp[1]=stamp1;
    }

    const UINT gx=(p.w+15)/16, gy=(p.h+15)/16;
    constexpr UINT capacity=2048;
    const UINT bytes=1040+4*gx*gy+capacity*2048;
    if(!f.sightPacket)f.sightPacket=make_buffer(bytes,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                               D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,L"CP sparse reticle");
    if(!f.sightPacket)return false;
    auto* out=f.sightPacket.Get();
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format=DXGI_FORMAT_R32_TYPELESS;srv.ViewDimension=D3D12_SRV_DIMENSION_BUFFER;
    srv.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Buffer.NumElements=bytes/4;srv.Buffer.Flags=D3D12_BUFFER_SRV_FLAG_RAW;
    g_dev.dev->CreateShaderResourceView(out,&srv,cpu_at(p.base+kBlitSrv+7));
    if(f.sightReady)return true;
    auto* L=p.L;
    for(unsigned i=0;i<2;++i)write_srv(p.base+kSightSrv+i,s.holo[i]?s.holo[i]->texture.Get():nullptr,kWarpFormat);
    write_uav_raw(p.base+kSightUav,out,bytes);
    barrier(L,out,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_DEST);
    L->CopyBufferRegion(out,0,g_dev.zeros.Get(),0,4);
    barrier(L,out,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    ID3D12DescriptorHeap* heaps[]={g_dev.heap.Get()};
    L->SetDescriptorHeaps(1,heaps);
    L->SetComputeRootSignature(g_dev.cs_rs.Get());
    L->SetComputeRootDescriptorTable(2,gpu_at(p.base+kSightUav));
    UINT args[6]={p.w,p.h,0,0,0,UINT(f.curveHistory)};
    if(s.holo[1]){args[2]=s.holo[1]->w;args[3]=s.holo[1]->h;}
    for(unsigned i=0;i<2;++i){
        auto& layer=s.holo[i];
        bool ok=p.cp_src && f.cp_color && layer && layer->sampled && layer->index==p.present_index;
        write_srv(p.base+kCurveSrv+i,ok?layer->preScene.Get():nullptr,kWarpFormat);
        if(ok)args[4]|=1u<<i;
    }
    write_srv(p.base+kCurveSrv+2,p.cp_src?f.cp_color.Get():nullptr,kWarpFormat);
    L->SetPipelineState(g_dev.curvePSO.Get());
    L->SetComputeRootDescriptorTable(1,gpu_at(p.base+kCurveSrv));
    L->SetComputeRoot32BitConstants(0,6,args,0);
    L->Dispatch(1,1,1);
    D3D12_RESOURCE_BARRIER sync{};
    sync.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;sync.UAV.pResource=out;
    L->ResourceBarrier(1,&sync);
    L->SetPipelineState(g_dev.sight_pso.Get());
    L->SetComputeRootDescriptorTable(1,gpu_at(p.base+kSightSrv));
    UINT packArgs[6]={p.w,p.h,flags,capacity,args[2],args[3]};
    L->SetComputeRoot32BitConstants(0,6,packArgs,0);
    L->Dispatch(gx,gy,1);
    barrier(L,out,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    return true;
}
