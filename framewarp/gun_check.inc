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
                hd.NumDescriptors=8;hd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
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
                list->CopyBufferRegion(bins.Get(),0,zeros.Get(),0,gd::bytes);
                b.Transition.pResource=bins.Get();
                b.Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_DEST;
                b.Transition.StateAfter=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
                list->ResourceBarrier(1,&b);
                list->SetDescriptorHeaps(1,heap.GetAddressOf());
                list->SetComputeRootSignature(cs_rs.Get());
                struct {unsigned w,h;float near_o,far_o;unsigned sw,sh,n,count;float box[5];} c{64,64,.875f,100,64,64,1,gd::bins,{0,0,.5f,1,.50f}};
                list->SetComputeRoot32BitConstants(0,13,&c,0);
                auto gpu=heap->GetGPUDescriptorHandleForHeapStart();
                list->SetComputeRootDescriptorTable(1,gpu);gpu.ptr+=4*stride;
                list->SetComputeRootDescriptorTable(2,gpu);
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
                gd::Series series;
                const bool valid=series.add(h) && h[87]==2048 && h[gd::bins+87]==1860 &&
                    h[2*gd::bins+87]==2048 && h[3*gd::bins+87]==1860 &&
                    h[4*gd::bins]==930 && h[4*gd::bins+1]==930 &&
                    series.median(series.core)==88 && series.median(series.edge)==88;
                read->Unmap(0,nullptr);
                if(!valid)return 1;
                std::puts("GunDepth GPU test passed: 0.875 m -> 88 cm, gun and hands each 1860 interior, 930 outside box, 930 over cutoff");
            }
