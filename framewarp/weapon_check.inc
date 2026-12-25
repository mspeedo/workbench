    // Exercise both queues and the actual near mask. The consumer sees a
    // synthetic 0.333 m weapon against constant depth set via near_o.
    {
        namespace w=r2w::weapon;
        D3D12_COMMAND_QUEUE_DESC qd{};
        ComPtr<ID3D12CommandQueue> render,present;
        if(FAILED(dev->CreateCommandQueue(&qd,IID_PPV_ARGS(&render))) ||
           FAILED(dev->CreateCommandQueue(&qd,IID_PPV_ARGS(&present))))return 1;
        ComPtr<ID3D12CommandAllocator> alloc;
        ComPtr<ID3D12GraphicsCommandList> list;
        if(FAILED(dev->CreateCommandAllocator(qd.Type,IID_PPV_ARGS(&alloc))) ||
           FAILED(dev->CreateCommandList(0,qd.Type,alloc.Get(),nullptr,IID_PPV_ARGS(&list))))return 1;
        const auto make=[&](ID3DBlob* blob,ComPtr<ID3D12PipelineState>& pso){
            D3D12_COMPUTE_PIPELINE_STATE_DESC d{};d.pRootSignature=cs_rs.Get();
            d.CS={blob->GetBufferPointer(),blob->GetBufferSize()};
            return SUCCEEDED(dev->CreateComputePipelineState(&d,IID_PPV_ARGS(&pso)));
        };
        ComPtr<ID3D12PipelineState> resolve,maskPass;
        if(!make(weapon_depth.Get(),w::depthPSO)||!make(weapon_resolve.Get(),resolve)||!make(near_mask.Get(),maskPass))return 1;
        w::weaponRoot=cs_rs;w::enabled=true;
        D3D12_HEAP_PROPERTIES hp{};hp.Type=D3D12_HEAP_TYPE_DEFAULT;hp.CreationNodeMask=hp.VisibleNodeMask=1;
        D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=d.Height=64;
        d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;d.Format=DXGI_FORMAT_R32G8X24_TYPELESS;
        d.Flags=D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        ComPtr<ID3D12Resource> depthImage,maskOut,history,read;
        if(FAILED(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_DEPTH_WRITE,
            nullptr,IID_PPV_ARGS(&depthImage))))return 1;
        D3D12_DESCRIPTOR_HEAP_DESC hd{};hd.NumDescriptors=1;hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        ComPtr<ID3D12DescriptorHeap> dsHeap,heap;
        if(FAILED(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&dsHeap))))return 1;
        auto ds=dsHeap->GetCPUDescriptorHandleForHeapStart();
        D3D12_DEPTH_STENCIL_VIEW_DESC dv{};dv.Format=DXGI_FORMAT_D32_FLOAT_S8X24_UINT;dv.ViewDimension=D3D12_DSV_DIMENSION_TEXTURE2D;
        dev->CreateDepthStencilView(depthImage.Get(),&dv,ds);
        list->ClearDepthStencilView(ds,D3D12_CLEAR_FLAG_DEPTH,.90605f,0,0,nullptr);
        D3D12_RECT right{32,0,64,64};
        list->ClearDepthStencilView(ds,D3D12_CLEAR_FLAG_DEPTH,.3055f,0,1,&right);
        w::record(dev.Get(),list.Get(),depthImage.Get(),7,64,64,true,1);
        ID3D12CommandList* batch[]={list.Get()};
        if(FAILED(list->Close()) || !w::arm(reinterpret_cast<uint64_t>(list.Get()),render.Get()) || w::pick(7,1))return 1;
        render->ExecuteCommandLists(1,batch);w::complete(render.Get(),1,batch);
        if(!w::pool[0] || FAILED(w::pool[0]->fence->SetEventOnCompletion(1,nullptr)))return 1;
        if(FAILED(alloc->Reset()) || FAILED(list->Reset(alloc.Get(),nullptr)))return 1;
        // A producer can finish and then start the next token before the
        // previous token has been acquired by the presentation queue.
        w::pool[0]->stamp=r2w::qpc_now();
        w::record(dev.Get(),list.Get(),depthImage.Get(),8,64,64,true,1);
        auto sample=w::pick(7,1);
        if(!sample || w::pick(8,1) || w::pick(7,2) || !w::pool[1])return 1;
        d.Width=d.Height=1;d.Format=DXGI_FORMAT_R32_FLOAT;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        const auto ua=D3D12_RESOURCE_STATE_UNORDERED_ACCESS,copy=D3D12_RESOURCE_STATE_COPY_SOURCE;
        if(FAILED(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,ua,nullptr,IID_PPV_ARGS(&maskOut))))return 1;
        d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=4;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;d.Format=DXGI_FORMAT_UNKNOWN;
        if(FAILED(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,ua,nullptr,IID_PPV_ARGS(&history))))return 1;
        d.Width=4096;d.Flags=D3D12_RESOURCE_FLAG_NONE;hp.Type=D3D12_HEAP_TYPE_READBACK;
        if(FAILED(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&read))))return 1;
        hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;hd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;hd.NumDescriptors=8;
        if(FAILED(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&heap))))return 1;
        auto cpu=heap->GetCPUDescriptorHandleForHeapStart();const auto stride=dev->GetDescriptorHandleIncrementSize(hd.Type);
        for(int i=0;i<4;i++){
            D3D12_SHADER_RESOURCE_VIEW_DESC v{};v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            if(i==2){v.ViewDimension=D3D12_SRV_DIMENSION_BUFFER;v.Format=DXGI_FORMAT_R32_TYPELESS;v.Buffer.NumElements=2;v.Buffer.Flags=D3D12_BUFFER_SRV_FLAG_RAW;}
            else{v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;v.Format=DXGI_FORMAT_R32_FLOAT;v.Texture2D.MipLevels=1;}
            dev->CreateShaderResourceView(i==2?sample->output.Get():nullptr,&v,cpu);cpu.ptr+=stride;
        }
        for(int i=0;i<4;i++){
            D3D12_UNORDERED_ACCESS_VIEW_DESC v{};
            if(i==1){v.ViewDimension=D3D12_UAV_DIMENSION_BUFFER;v.Format=DXGI_FORMAT_R32_TYPELESS;v.Buffer.NumElements=1;v.Buffer.Flags=D3D12_BUFFER_UAV_FLAG_RAW;}
            else{v.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE2D;v.Format=DXGI_FORMAT_R32_FLOAT;}
            dev->CreateUnorderedAccessView(i==0?maskOut.Get():i==1?history.Get():nullptr,nullptr,&v,cpu);cpu.ptr+=stride;
        }
        list->SetDescriptorHeaps(1,heap.GetAddressOf());list->SetComputeRootSignature(cs_rs.Get());
        auto gpu=heap->GetGPUDescriptorHandleForHeapStart();
        list->SetComputeRootDescriptorTable(1,gpu);gpu.ptr+=4*stride;list->SetComputeRootDescriptorTable(2,gpu);
        auto update=[&](UINT reset,UINT valid,float b){
            struct {float a,b;UINT reset,valid;} c{-.03025f,b,reset,valid};
            list->SetPipelineState(resolve.Get());list->SetComputeRoot32BitConstants(0,4,&c,0);list->Dispatch(1,1,1);
            D3D12_RESOURCE_BARRIER sync{};sync.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;sync.UAV.pResource=history.Get();
            list->ResourceBarrier(1,&sync);
        };
        auto check=[&](UINT i,float z,float cap,UINT radius,UINT automatic){
            struct {UINT width,height;float near_o,far_o,limit;UINT border,autoDepth,pad;} c{1,1,z,100,cap,radius,automatic,0};
            list->SetPipelineState(maskPass.Get());list->SetComputeRoot32BitConstants(0,8,&c,0);list->Dispatch(1,1,1);
            D3D12_RESOURCE_BARRIER tr{};tr.Transition={maskOut.Get(),0,ua,copy};list->ResourceBarrier(1,&tr);
            D3D12_TEXTURE_COPY_LOCATION dst{},src{};dst.pResource=read.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            dst.PlacedFootprint={i*512ull,{DXGI_FORMAT_R32_FLOAT,1,1,1,256}};src.pResource=maskOut.Get();
            list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            tr.Transition={maskOut.Get(),0,copy,ua};list->ResourceBarrier(1,&tr);
            D3D12_RESOURCE_BARRIER sync{};sync.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;sync.UAV.pResource=history.Get();
            list->ResourceBarrier(1,&sync);
        };
        update(1,1,.03025f);check(0,.35f,1.5f,0,1);check(1,.36f,1.5f,8,1);
        check(2,.35f,.34f,0,1);check(3,.36f,1.5f,0,0);
        update(0,0,0);check(4,.36f,1.5f,0,1);
        update(0,1,0);check(5,.36f,1.5f,0,1);
        update(1,0,0);check(6,.36f,1.5f,0,1);
        if(FAILED(list->Close()))return 1;
        present->ExecuteCommandLists(1,batch);
        if(FAILED(present->Signal(sample->fence.Get(),2)) || FAILED(sample->fence->SetEventOnCompletion(2,nullptr)))return 1;
        void* ptr=nullptr;if(FAILED(read->Map(0,nullptr,&ptr)))return 1;
        const float expected[]={1,0,0,1,0,0,1};
        for(int i=0;i<7;i++)if(static_cast<float*>(ptr)[128*i]!=expected[i]){
            std::printf("Weapon depth test %d failed, mask=%f\n",i,static_cast<float*>(ptr)[128*i]);return 1;
        }
        read->Unmap(0,nullptr);w::release();
        std::puts("Weapon depth GPU passed: two queues, margin, cap, border, fixed mode, missing/invalid hold and reset");
    }
