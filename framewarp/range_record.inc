                    m.sources=0;
                    if(!(p.present_index&7u)){
                        const auto& a=*s.silhouettes[0];
                        const UINT t=kRangeBase+UINT(p.slot_index)*12;
                        const auto compare=[&](UINT id,ID3D12Resource* raw,DXGI_FORMAT fmt,UINT w,UINT h){
                            const UINT at=t+4+4*id;
                            write_srv(at,raw,fmt);
                            for(UINT i=0;i<3;i++)
                                write_srv(at+i+1,i<n?s.silhouettes[i]->image.Get():nullptr,DXGI_FORMAT_R8_UNORM);
                            const UINT params[]={gd::baseWords+id*depth_range::stride,w,h};
                            L->SetComputeRoot32BitConstants(0,3,params,13);
                            L->SetComputeRootDescriptorTable(1,gpu_at(at));
                            L->Dispatch(gx,gy,1);
                            m.sources|=1u<<id;
                        };
                        if(n==1 && a.raw && a.snapshotDraw==a.draws)
                            compare(0,a.raw->image.Get(),DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS,a.w,a.h);
                        if(f.rawValid && f.rawToken==p.present_index && f.rawBatch==batch)
                            compare(1,f.rawStream.Get(),kWarpDepthFormat,f.rawW,f.rawH);
                    }
