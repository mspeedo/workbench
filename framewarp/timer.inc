// Timestamp queries are read only after the owning layer or presentation slot fence.
struct Timer {
    ComPtr<ID3D12QueryHeap> heap;
    ComPtr<ID3D12Resource> times;
    UINT64 frequency=0;
    bool issued=false;
    void start(ID3D12Device* dev,ID3D12GraphicsCommandList* list){
        issued=false;
        if(!heap){
            D3D12_QUERY_HEAP_DESC q{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,2,0};
            if(FAILED(dev->CreateQueryHeap(&q,IID_PPV_ARGS(heap.GetAddressOf()))))return;
        }
        if(!times){
            D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
            d.Width=16;d.Height=d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;
            d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            D3D12_HEAP_PROPERTIES hp{};hp.Type=D3D12_HEAP_TYPE_READBACK;
            hp.CreationNodeMask=hp.VisibleNodeMask=1;
            if(FAILED(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COPY_DEST,
                    nullptr,IID_PPV_ARGS(times.GetAddressOf()))))return;
        }
        list->EndQuery(heap.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0);issued=true;
    }
    void stop(ID3D12GraphicsCommandList* list){
        if(!issued)return;
        list->EndQuery(heap.Get(),D3D12_QUERY_TYPE_TIMESTAMP,1);
        list->ResolveQueryData(heap.Get(),D3D12_QUERY_TYPE_TIMESTAMP,0,2,times.Get(),0);
    }
    void clockRate(ID3D12CommandQueue* queue){
        frequency=0;if(issued && FAILED(queue->GetTimestampFrequency(&frequency)))frequency=0;
    }
    double ms()const{
        if(!issued || !frequency)return -1;
        D3D12_RANGE read{0,16},none{0,0};void* data=nullptr;
        if(FAILED(times->Map(0,&read,&data)))return -1;
        const UINT64* ticks=static_cast<const UINT64*>(data);
        double value=ticks[1]>=ticks[0]?1000.*double(ticks[1]-ticks[0])/frequency:-1.;
        times->Unmap(0,&none);return value;
    }
};
