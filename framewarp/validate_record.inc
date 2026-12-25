                    m.raw.reset();m.direct.reset();
                    m.linA=f.rawA;m.linB=f.rawB;
                    if(n==1 && s.silhouettes[0]->recordedDirect)m.direct=s.silhouettes[0]->direct;
                    m.token=p.present_index;
                    m.cap=g_settings.near_exclude;
                    m.remap=false;
                    m.sw=s.silhouettes[0]->w;m.sh=s.silhouettes[0]->h;
                    m.inferred=f.cp_inferred_depth;
                    const auto& layer=*s.silhouettes[0];
                    if(n==1 && layer.raw && layer.snapshotDraw==layer.draws){
                        m.raw=layer.raw;
                        const UINT v=kValidateBase+UINT(p.slot_index)*4;
                        m.remap=f.rawValid && f.rawToken==p.present_index && f.rawBatch==batch &&
                            f.rawW==layer.w && f.rawH==layer.h;
                        write_srv(v,m.raw->image.Get(),DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS);
                        write_srv(v+1,depth_target,kWarpDepthFormat);
                        write_srv(v+2,m.remap?f.rawStream.Get():nullptr,kWarpDepthFormat);
                        write_srv(v+3,m.remap?layer.image.Get():nullptr,DXGI_FORMAT_R8_UNORM);
                        struct {UINT sw,sh,w,h;float near_o,far_o;UINT offset,verify;float linA,linB;}
                            args{layer.w,layer.h,p.w,p.h,p.near_o,p.far_o,gd::validationBase,0,f.rawA,f.rawB};
                        L->SetPipelineState(g_dev.pso_validate.Get());
                        L->SetComputeRoot32BitConstants(0,10,&args,0);
                        L->SetComputeRootDescriptorTable(1,gpu_at(v));
                        L->SetComputeRootDescriptorTable(2,gpu_at(table+4));
                        m.timer.start(g_dev.dev.Get(),L);
                        L->Dispatch((layer.w+15)/16,(layer.h+15)/16,1);
                        m.timer.stop(L);
                        m.timer.clockRate(reinterpret_cast<ID3D12CommandQueue*>(p.maskQueue));
                        // Native-only, unlabelled interior maximum, every eligible frame.
                        L->SetComputeRoot32BitConstant(0,2,7);
                        L->Dispatch((layer.w+15)/16,(layer.h+15)/16,1);
                        if(m.remap){
                            L->SetComputeRoot32BitConstant(0,1,7);
                            L->Dispatch((layer.w+15)/16,(layer.h+15)/16,1);
                        }
                    }
