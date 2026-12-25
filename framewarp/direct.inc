// Included in silhouette. Leases live through producer completion and readback.
inline std::atomic<bool> directMode{true};
inline std::atomic<unsigned> changed{0},denied{0},closed{0},submittedDirect{0},conflicts{0};
inline ComPtr<ID3D12RootSignature> directRoot;
inline ComPtr<ID3D12PipelineState> directPSO;
struct Direct {
    ComPtr<ID3D12DescriptorHeap> heap,cpu;
    ComPtr<ID3D12Resource> output,read;
    Timer timer;
    bool init(ID3D12Device* dev){
        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.NumDescriptors=8;hd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        if(FAILED(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&heap))))return false;
        hd.NumDescriptors=1;hd.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        if(FAILED(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&cpu))))return false;
        D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width=8;d.Height=d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;
        d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        D3D12_HEAP_PROPERTIES hp{};hp.Type=D3D12_HEAP_TYPE_DEFAULT;hp.CreationNodeMask=hp.VisibleNodeMask=1;
        if(FAILED(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                                              nullptr,IID_PPV_ARGS(&output))))return false;
        hp.Type=D3D12_HEAP_TYPE_READBACK;d.Flags=D3D12_RESOURCE_FLAG_NONE;
        if(FAILED(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COPY_DEST,
                                              nullptr,IID_PPV_ARGS(&read))))return false;
        const UINT stride=dev->GetDescriptorHandleIncrementSize(hd.Type);
        auto h=heap->GetCPUDescriptorHandleForHeapStart();
        D3D12_SHADER_RESOURCE_VIEW_DESC s{};
        s.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        s.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;s.Texture2D.MipLevels=1;
        s.Format=DXGI_FORMAT_R32_FLOAT;
        for(int i=1;i<4;i++){h.ptr+=stride;dev->CreateShaderResourceView(nullptr,&s,h);}
        D3D12_UNORDERED_ACCESS_VIEW_DESC u{};
        u.ViewDimension=D3D12_UAV_DIMENSION_BUFFER;u.Format=DXGI_FORMAT_R32_TYPELESS;
        u.Buffer.NumElements=2;u.Buffer.Flags=D3D12_BUFFER_UAV_FLAG_RAW;
        dev->CreateUnorderedAccessView(output.Get(),nullptr,&u,cpu->GetCPUDescriptorHandleForHeapStart());
        for(int i=0;i<4;i++){h.ptr+=stride;dev->CreateUnorderedAccessView(i?nullptr:output.Get(),nullptr,&u,h);}
        return true;
    }
    // Only at list close. No subsequent game commands can depend on root bindings.
    void record(ID3D12Device* dev,ID3D12GraphicsCommandList* list,ID3D12Resource* src,
                UINT w,UINT h,ID3D12RootSignature* root,ID3D12PipelineState* pipeline){
        D3D12_SHADER_RESOURCE_VIEW_DESC s{};
        s.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        s.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;s.Texture2D.MipLevels=1;
        s.Format=DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
        dev->CreateShaderResourceView(src,&s,heap->GetCPUDescriptorHandleForHeapStart());
        auto srv=heap->GetGPUDescriptorHandleForHeapStart(),uav=srv;
        uav.ptr+=4*dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        timer.start(dev,list);
        list->OMSetRenderTargets(0,nullptr,FALSE,nullptr);
        D3D12_RESOURCE_BARRIER b{};
        b.Transition={src,0,D3D12_RESOURCE_STATE_DEPTH_WRITE,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE};
        list->ResourceBarrier(1,&b);
        list->SetDescriptorHeaps(1,heap.GetAddressOf());
        list->SetComputeRootSignature(root);list->SetPipelineState(pipeline);
        const UINT zero[4]={},dims[]={w,h};
        list->ClearUnorderedAccessViewUint(uav,cpu->GetCPUDescriptorHandleForHeapStart(),output.Get(),zero,0,nullptr);
        D3D12_RESOURCE_BARRIER sync{};sync.Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;sync.UAV.pResource=output.Get();
        list->ResourceBarrier(1,&sync);
        list->SetComputeRoot32BitConstants(0,2,dims,0);
        list->SetComputeRootDescriptorTable(1,srv);list->SetComputeRootDescriptorTable(2,uav);
        list->Dispatch((w+15)/16,(h+15)/16,1);
        std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
        list->ResourceBarrier(1,&b);
        b.Transition={output.Get(),0,D3D12_RESOURCE_STATE_UNORDERED_ACCESS,D3D12_RESOURCE_STATE_COPY_SOURCE};
        list->ResourceBarrier(1,&b);
        timer.stop(list);
        // Diagnostics only. The production consumer can read this small GPU result directly.
        list->CopyBufferRegion(read.Get(),0,output.Get(),0,8);
        std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
        list->ResourceBarrier(1,&b);
    }
    bool result(float& native,UINT& count)const{
        D3D12_RANGE r{0,8},none{0,0};void* ptr=nullptr;
        if(FAILED(read->Map(0,&r,&ptr)))return false;
        auto words=static_cast<const UINT*>(ptr);
        UINT z=~words[0];count=words[1];std::memcpy(&native,&z,4);
        read->Unmap(0,&none);
        return count>=256 && native>.9f && native<=1.f;
    }
};
