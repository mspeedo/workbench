            // Exercise the real compute pass on the last completed 64x64 mask.
            // Null depth returns 0, placing every sample at near_o = 0.875 m.
            if(t==179){
                namespace gd=r2w::gun_depth;
                D3D12_COMPUTE_PIPELINE_STATE_DESC pd{};
                pd.pRootSignature=cs_rs.Get();
                pd.CS={gunDepth->GetBufferPointer(),gunDepth->GetBufferSize()};
                ComPtr<ID3D12PipelineState> measure;
                if(FAILED(dev->CreateComputePipelineState(&pd,IID_PPV_ARGS(&measure))))return 1;
                D3D12_DESCRIPTOR_HEAP_DESC hd{};
                hd.NumDescriptors=16;hd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
                ComPtr<ID3D12DescriptorHeap> heap;
                if(FAILED(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&heap))))return 1;
                auto buffer=[&](D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state, ID3D12Resource** dest){
                    D3D12_HEAP_PROPERTIES hp{};hp.Type=type;hp.CreationNodeMask=hp.VisibleNodeMask=1;
                    D3D12_RESOURCE_DESC rd{};rd.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
                    rd.Width=gd::bytes;rd.Height=rd.DepthOrArraySize=rd.MipLevels=rd.SampleDesc.Count=1;
                    rd.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
                    if(type==D3D12_HEAP_TYPE_DEFAULT)rd.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
                    return dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&rd,state,nullptr,IID_PPV_ARGS(dest));
                };
                ComPtr<ID3D12Resource> zeros,bins,read;
                if(FAILED(buffer(D3D12_HEAP_TYPE_UPLOAD,D3D12_RESOURCE_STATE_GENERIC_READ,zeros.GetAddressOf())) ||
                   FAILED(buffer(D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST,bins.GetAddressOf())) ||
                   FAILED(buffer(D3D12_HEAP_TYPE_READBACK,D3D12_RESOURCE_STATE_COPY_DEST,read.GetAddressOf())))return 1;
                void* ptr=nullptr;
                if(FAILED(zeros->Map(0,nullptr,&ptr)))return 1;
                std::memset(ptr,0,gd::bytes);zeros->Unmap(0,nullptr);
                auto cpu=heap->GetCPUDescriptorHandleForHeapStart();
                const UINT stride=dev->GetDescriptorHandleIncrementSize(hd.Type);
                for(unsigned i=0;i<4;i++){
                    D3D12_SHADER_RESOURCE_VIEW_DESC v{};
                    v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                    v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;v.Texture2D.MipLevels=1;
                    v.Format=i?DXGI_FORMAT_R8_UNORM:DXGI_FORMAT_R32_FLOAT;
                    dev->CreateShaderResourceView(i==1?p->image.Get():nullptr,&v,cpu);cpu.ptr+=stride;
                }
                for(unsigned i=0;i<4;i++){
                    D3D12_UNORDERED_ACCESS_VIEW_DESC v{};
                    v.ViewDimension=D3D12_UAV_DIMENSION_BUFFER;v.Format=DXGI_FORMAT_R32_TYPELESS;
                    v.Buffer.NumElements=gd::bytes/4;v.Buffer.Flags=D3D12_BUFFER_UAV_FLAG_RAW;
                    dev->CreateUnorderedAccessView(i?nullptr:bins.Get(),nullptr,&v,cpu);cpu.ptr+=stride;
                }
                if(FAILED(allocator->Reset()) || FAILED(list->Reset(allocator.Get(),measure.Get())))return 1;
                D3D12_HEAP_PROPERTIES hp{};hp.Type=D3D12_HEAP_TYPE_DEFAULT;
                hp.CreationNodeMask=hp.VisibleNodeMask=1;
                auto descDepth=p->image->GetDesc();
                descDepth.Flags=D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
                descDepth.Format=DXGI_FORMAT_R32G8X24_TYPELESS;
                ComPtr<ID3D12Resource> depthImage;
                if(FAILED(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&descDepth,D3D12_RESOURCE_STATE_DEPTH_WRITE,
                        nullptr,IID_PPV_ARGS(&depthImage))))return 1;
                D3D12_DESCRIPTOR_HEAP_DESC dh{};dh.Type=D3D12_DESCRIPTOR_HEAP_TYPE_DSV;dh.NumDescriptors=1;
                ComPtr<ID3D12DescriptorHeap> dsHeap;
                if(FAILED(dev->CreateDescriptorHeap(&dh,IID_PPV_ARGS(&dsHeap))))return 1;
                D3D12_DEPTH_STENCIL_VIEW_DESC dv{};dv.Format=DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
                dv.ViewDimension=D3D12_DSV_DIMENSION_TEXTURE2D;
                auto dsv=dsHeap->GetCPUDescriptorHandleForHeapStart();
                dev->CreateDepthStencilView(depthImage.Get(),&dv,dsv);
                list->ClearDepthStencilView(dsv,D3D12_CLEAR_FLAG_DEPTH,.90605f,0,0,nullptr);
                const D3D12_RECT right={32,0,64,64};
                list->ClearDepthStencilView(dsv,D3D12_CLEAR_FLAG_DEPTH,.3055f,0,1,&right);
                sil::captureRaw(list.Get(),dev.Get(),depthImage.Get(),*p);
                if(!p->raw)return 1;
                sil::Direct directPass;
                ComPtr<ID3D12PipelineState> directPipeline;
                pd.CS={directCode->GetBufferPointer(),directCode->GetBufferSize()};
                if(!directPass.init(dev.Get()) || FAILED(dev->CreateComputePipelineState(&pd,IID_PPV_ARGS(&directPipeline))))return 1;
                directPass.record(dev.Get(),list.Get(),depthImage.Get(),64,64,cs_rs.Get(),directPipeline.Get());
                list->SetPipelineState(measure.Get());
                for(unsigned i=0;i<4;i++){
                    D3D12_SHADER_RESOURCE_VIEW_DESC v{};
                    v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                    v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;v.Texture2D.MipLevels=1;
                    v.Format=i?DXGI_FORMAT_R8_UNORM:DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
                    dev->CreateShaderResourceView(i==0?p->raw->image.Get():i==1?p->image.Get():nullptr,&v,cpu);cpu.ptr+=stride;
                }
                pd.CS={validate->GetBufferPointer(),validate->GetBufferSize()};
                ComPtr<ID3D12PipelineState> candidate;
                if(FAILED(dev->CreateComputePipelineState(&pd,IID_PPV_ARGS(&candidate))))return 1;
                for(unsigned i=0;i<4;i++){
                    D3D12_SHADER_RESOURCE_VIEW_DESC v{};
                    v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                    v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;v.Texture2D.MipLevels=1;
                    v.Format=i==0?DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS:i==3?DXGI_FORMAT_R8_UNORM:DXGI_FORMAT_R32_FLOAT;
                    dev->CreateShaderResourceView(i==0?p->raw->image.Get():i==3?p->image.Get():nullptr,&v,cpu);cpu.ptr+=stride;
                }
                list->CopyBufferRegion(bins.Get(),0,zeros.Get(),0,gd::bytes);
                b.Transition.pResource=bins.Get();
                b.Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_DEST;
                b.Transition.StateAfter=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
                list->ResourceBarrier(1,&b);
                list->SetDescriptorHeaps(1,heap.GetAddressOf());
                list->SetComputeRootSignature(cs_rs.Get());
                struct {unsigned w,h;float near_o,far_o;unsigned sw,sh,n,count;float box[5];} c{64,64,.875f,100,64,64,1,gd::bins,{0,0,.5f,1,.50f}};
                list->SetComputeRoot32BitConstants(0,13,&c,0);
                list->SetComputeRoot32BitConstant(0,0,13);
                auto gpu=heap->GetGPUDescriptorHandleForHeapStart();
                list->SetComputeRootDescriptorTable(1,gpu);gpu.ptr+=4*stride;
                list->SetComputeRootDescriptorTable(2,gpu);
                list->Dispatch(4,4,1);
                const UINT rawParams[]={gd::baseWords,64,64};
                gpu.ptr+=4*stride;
                list->SetComputeRootDescriptorTable(1,gpu);
                list->SetComputeRoot32BitConstants(0,3,rawParams,13);
                list->Dispatch(4,4,1);
                gpu.ptr+=4*stride;
                list->SetPipelineState(candidate.Get());
                list->SetComputeRootDescriptorTable(1,gpu);
                struct {UINT sw,sh,w,h;float near_o,far_o;UINT offset,verify;float linA,linB;}
                    args{64,64,64,64,.875f,100,gd::validationBase,0,-.03025f,.03025f};
                list->SetComputeRoot32BitConstants(0,10,&args,0);
                sil::Timer testTimer;
                testTimer.start(dev.Get(),list.Get());
                list->Dispatch(4,4,1);
                testTimer.stop(list.Get());testTimer.clockRate(present.Get());
                list->SetComputeRoot32BitConstant(0,2,7);
                list->Dispatch(4,4,1);
                list->SetComputeRoot32BitConstant(0,1,7);
                list->Dispatch(4,4,1);
                b.Transition.StateBefore=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
                b.Transition.StateAfter=D3D12_RESOURCE_STATE_COPY_SOURCE;
                list->ResourceBarrier(1,&b);
                list->CopyBufferRegion(read.Get(),0,bins.Get(),0,gd::bytes);
                if(FAILED(list->Close()))return 1;
                present->ExecuteCommandLists(1,batch);
                if(FAILED(present->Signal(p->fence.Get(),p->value+1)) ||
                   FAILED(p->fence->SetEventOnCompletion(p->value+1,nullptr)))return 1;
                if(FAILED(read->Map(0,nullptr,&ptr)))return 1;
                auto h=static_cast<const uint32_t*>(ptr);
                float directZ=0;UINT directN=0;
                if(!directPass.result(directZ,directN) || directN!=1860 || std::abs(directZ-.90605f)>.000001f)return 1;
                std::printf("DirectDepth GPU passed raw=%.7f interior=%u\n",directZ,directN);
                gd::Series series;
                const auto* raw=h+gd::baseWords;
                const auto* cv=h+gd::validationBase;
                std::printf("DepthCheck test native=%u pixels=%u invalid=%u remap=%u labeled=%u mismatch=%u gpu=%.5f ms\n",
                    cv[0],cv[1],cv[2],cv[4],cv[5],cv[6],testTimer.ms());
                r2w::margin::Run run;
                run.add(1,r2w::margin::unpack(h[gd::baseWords-1]),cv,1.5f,true);
                std::printf("MarginCheck GPU n=%llu bias=%.4f MAE=%.4f P99=%.4f under=%.4f ref=%.4f candidate=%.4f\n",
                    (unsigned long long)run.pixels.n,run.pixels.bias(),run.pixels.mae(),run.pixels.percentile(99),
                    run.pixels.under,run.lastRef,run.lastPeak);
                const bool valid=run.pixels.n==1800 && run.pixels.bias() < -66.5 && run.pixels.mae()<66.8 &&
                    run.pixels.percentile(99)>66.5 && run.pixels.under>66.5 && !run.pixels.over &&
                    run.lastRef==.875f && run.lastPeak>.332f && run.lastPeak<.335f && run.trial[3].shortCount==1 &&
                    cv[0]==88 && cv[1]==1860 && !cv[2] && cv[4]==34 &&
                    cv[5]==1800 && cv[6]==1800 && testTimer.ms()>=0 && raw[r2w::depth_range::bins+960]==1024 && raw[2*r2w::depth_range::bins+960]==1024 &&
                    raw[r2w::depth_range::bins+305]==1024 && raw[2*r2w::depth_range::bins+305]==1024 && series.add(h) && h[87]==2048 && h[gd::bins+87]==1860 &&
                    h[2*gd::bins+87]==2048 && h[3*gd::bins+87]==1860 &&
                    h[4*gd::bins]==930 && h[4*gd::bins+1]==930 &&
                    series.median(series.core)==88 && series.median(series.edge)==88;
                read->Unmap(0,nullptr);
                if(!valid)return 1;
                std::puts("DepthRange GPU D32S8 snapshot passed: 0.90605 and 0.3055 split across gun and hand");
                std::puts("GunDepth GPU test passed: 0.875 m -> 88 cm, gun and hands each 1860 interior, 930 outside box, 930 over cutoff");
            }
