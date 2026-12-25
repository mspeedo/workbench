            // Use the existing raw depth copy shader while the game tag is readable.
            if(!silhouette::directMode.load() && gun_depth::running.load() && p.maskQueue && g_fg.on && p.by_index &&
               p.depth_match==2 && p.depth_source==DepthSource::streamline && !(p.present_index&7u)){
                f.rawValid=false;
                if(!f.rawStream)f.rawStream=make_texture(p.w,p.h,kWarpDepthFormat,D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,kNpsr,L"Raw tagged depth diagnostic");
                if(f.rawStream && ew<=p.w && eh<=p.h){
                    const UINT t=kRangeBase+UINT(p.slot_index)*12;
                    write_uav(t,f.rawStream.Get(),kWarpDepthFormat);
                    for(UINT i=1;i<4;i++)write_uav(t+i,nullptr,kWarpDepthFormat);
                    barrier(L,f.rawStream.Get(),kNpsr,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                    const UINT copy[4]={ew,eh,bx,by};
                    L->SetPipelineState(g_dev.pso_depth_copy.Get());
                    L->SetComputeRoot32BitConstants(0,4,copy,0);
                    L->SetComputeRootDescriptorTable(1,gpu_at(base+kConvSrv));
                    L->SetComputeRootDescriptorTable(2,gpu_at(t));
                    L->Dispatch((ew+15)/16,(eh+15)/16,1);
                    barrier(L,f.rawStream.Get(),D3D12_RESOURCE_STATE_UNORDERED_ACCESS,kNpsr);
                    f.rawToken=p.present_index;f.rawW=ew;f.rawH=eh;
                    f.rawBatch=gun_depth::batch.load();f.rawValid=true;
                }
            }
