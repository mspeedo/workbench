    // The depth belongs to present_index even when the displayed picture is generated.
    // Retry on later presents of the same group if the producer has not yet finished.
    if(gun_depth::running.load() && silhouette::enabled.load() && p.maskQueue && g_fg.on && p.by_index &&
       p.depth_source==DepthSource::streamline && p.depth_match==2 && f.depth_ok && f.depth_index==p.present_index){
        namespace gd=gun_depth;
        static uint32_t lastToken=0;
        static unsigned lastBatch=0;
        const auto batch=gd::batch.load();
        if(batch!=lastBatch || lastToken!=p.present_index){
            ++gd::depthFrames;
            const unsigned n=silhouette::pick(p.maskQueue,p.present_index,s.silhouettes);
            auto& m=s.measure;
            if(n>3)++gd::tooMany;
            if(n && n<=3){
                if(!m.hist)m.hist=make_buffer(gd::bytes,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
                                              D3D12_RESOURCE_STATE_COMMON,L"Gun depth histogram");
                if(!m.readback)m.readback=make_buffer(gd::bytes,D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_FLAG_NONE,
                                                      D3D12_RESOURCE_STATE_COPY_DEST,L"Gun depth readback");
                if(m.hist && m.readback){
                    const UINT table=kMaskProbeBase+UINT(p.slot_index)*kPSlotDescriptors;
                    write_srv(table,depth_target,kWarpDepthFormat);
                    for(unsigned i=0;i<3;++i)
                        write_srv(table+1+i,i<n?s.silhouettes[i]->image.Get():nullptr,DXGI_FORMAT_R8_UNORM);
                    write_uav_raw(table+4,m.hist.Get(),gd::bytes);
                    for(unsigned i=5;i<8;++i)write_uav_raw(table+i,nullptr,gd::bytes);
                    // Buffers decay to COMMON at the end of each ExecuteCommandLists.
                    barrier(L,m.hist.Get(),D3D12_RESOURCE_STATE_COMMON,D3D12_RESOURCE_STATE_COPY_DEST);
                    L->CopyBufferRegion(m.hist.Get(),0,g_dev.zeros.Get(),0,gd::bytes);
                    barrier(L,m.hist.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                    struct {uint32_t w,h;float near_o,far_o;uint32_t sw,sh,count,buckets;float bounds[5];}
                        c{p.w,p.h,p.near_o,p.far_o,s.silhouettes[0]->w,s.silhouettes[0]->h,n,gd::bins,{}};
                    std::copy_n(measureBox,5,c.bounds);
                    L->SetPipelineState(g_dev.pso_gun.Get());
                    L->SetComputeRoot32BitConstants(0,13,&c,0);
                    L->SetComputeRoot32BitConstant(0,0,13);
                    L->SetComputeRootDescriptorTable(1,gpu_at(table));
                    L->SetComputeRootDescriptorTable(2,gpu_at(table+4));
                    L->Dispatch(gx,gy,1);
                    barrier(L,m.hist.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE);
                    L->CopyBufferRegion(m.readback.Get(),0,m.hist.Get(),0,gd::bytes);
                    m.recorded=qpc_now();m.cutoff=measureBox[4];m.pending=true;m.batch=batch;m.oldFence=s.fence_value;
                    lastToken=p.present_index;lastBatch=batch;
                    ++gd::matched;
                }
            }
        }
    }
