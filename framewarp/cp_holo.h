#pragma once
#include "common.h"

#include <d3d12.h>
#include <wrl/client.h>
#include <atomic>
#include <mutex>
#include <memory>

namespace r2w::cp_holo {
using Microsoft::WRL::ComPtr;
struct Layer {
    ComPtr<ID3D12Resource> preScene;
    bool sampled=false;
    ComPtr<ID3D12Resource> texture;
    ComPtr<ID3D12DescriptorHeap> heap;
    uint32_t index=0, w=0,h=0;
    int64_t stamp=0;
    uint64_t list=0;
    bool submitted=false;
};
// Each pool lease covers the crop and layer through the present fence.
constexpr UINT cropSize=128;
inline void snapshot(ID3D12Device* dev,ID3D12GraphicsCommandList* list,Layer& layer,ID3D12Resource* src){
    if(!src || layer.w<cropSize || layer.h<cropSize)return;
    auto d=src->GetDesc();
    if(d.Dimension!=D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.Width!=layer.w || d.Height!=layer.h ||
       d.MipLevels!=1 || d.DepthOrArraySize!=1 || d.SampleDesc.Count!=1 ||
       d.Format!=DXGI_FORMAT_R16G16B16A16_FLOAT)return;
    if(!layer.preScene){
        D3D12_HEAP_PROPERTIES heap{};heap.Type=D3D12_HEAP_TYPE_DEFAULT;
        heap.CreationNodeMask=heap.VisibleNodeMask=1;
        d.Width=d.Height=cropSize;d.Alignment=0;d.Layout=D3D12_TEXTURE_LAYOUT_UNKNOWN;
        d.Flags=D3D12_RESOURCE_FLAG_NONE;
        if(FAILED(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,
            D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,nullptr,IID_PPV_ARGS(layer.preScene.GetAddressOf()))))return;
    }
    D3D12_RESOURCE_BARRIER b[2]{};
    b[0].Transition={src,0,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE};
    b[1].Transition={layer.preScene.Get(),0,D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_DEST};
    const UINT x=(layer.w-cropSize)/2,y=(layer.h-cropSize)/2;
    D3D12_BOX box{x,y,0,x+cropSize,y+cropSize,1};
    D3D12_TEXTURE_COPY_LOCATION from{},to{};
    from.pResource=src;to.pResource=layer.preScene.Get();
    from.Type=to.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    list->ResourceBarrier(2,b);
    list->CopyTextureRegion(&to,0,0,0,&from,&box);
    for(auto& barrier:b)std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);
    list->ResourceBarrier(2,b);
    layer.sampled=true;
}
using Ref=std::shared_ptr<Layer>;
inline std::mutex lock;
inline Ref pool[2][6];
inline std::atomic<bool> enabled{false};
inline std::atomic<uint64_t> outputSize{0};
inline std::atomic<int64_t> heartbeat{0};
inline std::atomic<unsigned> pending{0};
inline std::atomic<unsigned> captured[2]{},shown[2]{},missed{0};
inline bool live(){
    const auto t=heartbeat.load(std::memory_order_relaxed);
    return enabled.load(std::memory_order_relaxed) && t && ms_since(t)<100.;
}
inline void release(){

    heartbeat=0;
    std::lock_guard<std::mutex> l(lock);
    for(auto& set:pool) for(auto& entry:set) entry.reset();
    pending=0;
}
inline void submitted(uint64_t list){
    if(!pending.load())return;
    std::lock_guard<std::mutex> l(lock);
    for(auto& set:pool) for(auto& r:set)
        if(r && r->list==list && !r->submitted){r->submitted=true;--pending;}
}
// A real picture owns both layers. Interpolated pictures use its preceding real token.
// The slot keeps the lease until its GPU fence completes.
inline Ref pick(unsigned plane,uint32_t index){
    std::lock_guard<std::mutex> l(lock);
    for(auto& r:pool[plane])
        if(r && r->index==index && r->submitted && ms_since(r->stamp)<120.){
            ++shown[plane]; return r;
        }
    return {};
}
// Append only to the same open recording, camera frame and plane.
inline Ref appendLayer(unsigned plane,uint32_t index,uint64_t list,unsigned w,unsigned h){
    std::lock_guard<std::mutex> l(lock);
    for(auto& r:pool[plane])
        if(r && !r->submitted && r->index==index && r->list==list && r->w==w && r->h==h &&
           ms_since(r->stamp)<120.){
            return r;
        }
    return {};
}
inline Ref reserve(ID3D12Device* dev,unsigned plane,uint32_t index,unsigned w,unsigned h,uint64_t list){
    std::lock_guard<std::mutex> l(lock);
    Ref* slot=nullptr;
    for(auto& r:pool[plane]){
        if(!r){if(!slot)slot=&r;continue;}
        if(r->index==index && ms_since(r->stamp)<120.)return {};
        if(r.use_count()!=1 || !r->submitted || r->w!=w || r->h!=h) continue;
        if(uint32_t(index-r->index)<3 && ms_since(r->stamp)<250.)continue;
        if(!slot || !*slot || r->stamp<(*slot)->stamp) slot=&r;
    }
    if(!slot) return {};
    if(!*slot){
        auto r=std::make_shared<Layer>();
        D3D12_HEAP_PROPERTIES props{};
        props.Type=D3D12_HEAP_TYPE_DEFAULT;
        props.CreationNodeMask=props.VisibleNodeMask=1;
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width=w;d.Height=h;d.DepthOrArraySize=d.MipLevels=1;
        d.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;d.SampleDesc.Count=1;
        d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        D3D12_CLEAR_VALUE clear{};clear.Format=d.Format;
        if(FAILED(dev->CreateCommittedResource(&props,D3D12_HEAP_FLAG_NONE,&d,
               D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE,&clear,IID_PPV_ARGS(r->texture.GetAddressOf()))))return {};
        D3D12_DESCRIPTOR_HEAP_DESC hd{};
        hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;hd.NumDescriptors=1;
        if(FAILED(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(r->heap.GetAddressOf()))))return {};
        dev->CreateRenderTargetView(r->texture.Get(),nullptr,r->heap->GetCPUDescriptorHandleForHeapStart());
        r->w=w;r->h=h;
        *slot=r;
    }
    auto& r=**slot;
    r.sampled=false;r.index=index;r.list=list;r.stamp=qpc_now();r.submitted=false;
    ++pending;
    ++captured[plane];
    return *slot;
}
}
