#pragma once
#include "latency.h"
#include "common.h"
#include <d3d12.h>
#include <wrl/client.h>
namespace r2w::latency {
using Microsoft::WRL::ComPtr;
// Each timestamp is read only after its submitting queue signals completion.
// The warp reuses its normal list and signal. With warp off, a pre-recorded
// timestamp-only list marks the end of work already on the game's queue.
struct GpuRing {
    static constexpr unsigned N=32;
    struct Ticket {
        Calibration clock;
        uint64_t serial=0,value=0;
        ComPtr<ID3D12Fence> fence;
        ComPtr<ID3D12GraphicsCommandList> probe;
    } slots[N];
    ComPtr<ID3D12QueryHeap> heap;
    ComPtr<ID3D12Resource> times;
    ComPtr<ID3D12Fence> offFence;
    ComPtr<ID3D12CommandAllocator> allocator;
    ID3D12CommandQueue* owner=nullptr;
    unsigned head=0,count=0;
    uint64_t next=0;
    Calibration clock;
    int64_t attempted=0;
    bool broken=false;
    unsigned tail()const{return (head+count)%N;}
    bool init(ID3D12CommandQueue* queue){
        ComPtr<ID3D12Device> dev;
        if(!queue || queue->GetDesc().Type!=D3D12_COMMAND_LIST_TYPE_DIRECT ||
           FAILED(queue->GetDevice(IID_PPV_ARGS(&dev))))return false;
        D3D12_QUERY_HEAP_DESC q{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,N,0};
        if(FAILED(dev->CreateQueryHeap(&q,IID_PPV_ARGS(&heap))))return false;
        D3D12_HEAP_PROPERTIES hp{};hp.Type=D3D12_HEAP_TYPE_READBACK;
        hp.CreationNodeMask=hp.VisibleNodeMask=1;
        D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width=N*8;d.Height=d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;
        d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if(FAILED(dev->CreateCommittedResource(&hp,D3D12_HEAP_FLAG_NONE,&d,
                D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&times))))return false;
        if(FAILED(queue->GetTimestampFrequency(&clock.frequency)) || !clock.frequency)return false;
        owner=queue;return true;
    }
    bool ready(ID3D12CommandQueue* queue){
        if(broken || count==N || !queue)return false;
        if(!owner && !init(queue)){broken=true;return false;}
        if(queue!=owner)return false;
        const int64_t now=qpc_now();
        if(!attempted || now-attempted>=qpc_freq()){
            attempted=now;
            UINT64 gpu=0,cpu=0;
            if(FAILED(queue->GetClockCalibration(&gpu,&cpu)) || !cpu || !gpu){clock.cpu=0;return false;}
            clock.cpu=int64_t(cpu);clock.gpu=gpu;
        }
        return clock.cpu!=0;
    }
    void write(ID3D12GraphicsCommandList* list,unsigned i){
        list->EndQuery(heap.Get(),D3D12_QUERY_TYPE_TIMESTAMP,i);
        list->ResolveQueryData(heap.Get(),D3D12_QUERY_TYPE_TIMESTAMP,i,1,times.Get(),i*8);
    }
    void commit(uint64_t serial,ID3D12Fence* fence,uint64_t value){
        auto& t=slots[tail()];t.clock=clock;t.serial=serial;t.fence=fence;t.value=value;++count;
    }
    bool off(ID3D12CommandQueue* queue,uint64_t serial){
        if(!ready(queue))return false;
        auto& t=slots[tail()];
        if(!t.probe){
            ComPtr<ID3D12Device> dev;
            if(FAILED(queue->GetDevice(IID_PPV_ARGS(&dev))))return false;
            if(!offFence && FAILED(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&offFence))))return false;
            if(!allocator && FAILED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator))))return false;
            ComPtr<ID3D12GraphicsCommandList> cmd;
            if(FAILED(dev->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&cmd))))return false;
            write(cmd.Get(),tail());
            if(FAILED(cmd->Close()))return false;
            t.probe=cmd;
        }
        ID3D12CommandList* batch[]={t.probe.Get()};
        queue->ExecuteCommandLists(1,batch);
        if(FAILED(queue->Signal(offFence.Get(),++next))){broken=true;return false;}
        commit(serial,offFence.Get(),next);return true;
    }
    template<class Receive> void collect(Receive receive){
        while(count){
            auto& t=slots[head];
            auto done=t.fence->GetCompletedValue();
            if(done<t.value)break;
            void* ptr=nullptr;
            D3D12_RANGE bytes{head*8u,head*8u+8},none{0,0};
            if(done!=UINT64_MAX && SUCCEEDED(times->Map(0,&bytes,&ptr))){
                auto tick=static_cast<const UINT64*>(ptr)[head];
                times->Unmap(0,&none);
                auto end=t.clock.convert(tick,qpc_freq());
                if(end>0)receive(t.serial,end);
            }
            t.fence.Reset();head=(head+1)%N;--count;
        }
    }
    // Only on device/swapchain teardown. Never block a measurement.
    void release(){
        while(count){
            auto& t=slots[head];
            if(t.fence->GetCompletedValue()<t.value)t.fence->SetEventOnCompletion(t.value,nullptr);
            head=(head+1)%N;--count;
        }
        *this=GpuRing{};
    }
};
}
