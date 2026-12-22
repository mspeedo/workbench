// One compact buffer per swap-chain frame context. Reuse across the entire
// generated-frame burst. Writes and reads are ordered on the present queue.
bool packSight(Prep& p,Frame& f,Slot& s,unsigned flags){
    const int64_t stamp0=s.holo[0]?s.holo[0]->stamp:0,stamp1=s.holo[1]?s.holo[1]->stamp:0;
    if(!g_dev.sight_pso)return false;
    const unsigned levels=flags>>8;
    if(stamp0!=f.sightStamp[0] || stamp1!=f.sightStamp[1] || levels!=f.sightLevels){
        // Use the direct blend until a real frame can refresh the tiles.
        if(p.generated)return false;
        f.sightReady=false;
        f.sightStamp[0]=stamp0;f.sightStamp[1]=stamp1;
        f.sightLevels=levels;
    }
    if(p.generated && !f.sightReady)return false;
    const UINT gx=(p.w+15)/16, gy=(p.h+15)/16;
    constexpr UINT capacity=2048;
    const UINT bytes=4+4*gx*gy+capacity*2048;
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
    L->SetPipelineState(g_dev.sight_pso.Get());
    L->SetComputeRootDescriptorTable(1,gpu_at(p.base+kSightSrv));
    UINT packArgs[8]={p.w,p.h,flags,capacity,0,0,0,0};
    if(s.holo[0]){packArgs[6]=s.holo[0]->w;packArgs[7]=s.holo[0]->h;}
    if(s.holo[1]){packArgs[4]=s.holo[1]->w;packArgs[5]=s.holo[1]->h;}
    L->SetComputeRoot32BitConstants(0,8,packArgs,0);
    L->Dispatch(gx,gy,1);
    barrier(L,out,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    return true;
}
