#pragma once
#include "common.h"
#include "scope_pause.h"

#include <d3d12.h>
#include <wrl/client.h>
#include <atomic>
#include <mutex>
#include <memory>

namespace r2w::cp_holo {
using Microsoft::WRL::ComPtr;
struct Layer {
    ComPtr<ID3D12Resource> texture;
    ComPtr<ID3D12DescriptorHeap> heap;
    uint32_t index=0, w=0,h=0;
    int64_t stamp=0;
    uint64_t list=0;
    bool submitted=false, additive=false;
};
using Ref=std::shared_ptr<Layer>;
inline std::mutex lock;
inline Ref pool[2][6];
inline std::atomic<bool> enabled{false};
inline std::atomic<uint64_t> outputSize{0};
inline std::atomic<int64_t> heartbeat{0};
inline std::atomic<unsigned> pending{0};
inline bool live(){
    const auto t=heartbeat.load(std::memory_order_relaxed);
    // Stop new redirects immediately, keeping submitted layers available for compositing.
    return enabled.load(std::memory_order_relaxed) && t && !scope_zoom_paused() && ms_since(t)<100.;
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
inline void pick(uint32_t index,Ref (&layers)[2]){
    // Snapshot both planes under one lock, including on generated frames.
    std::lock_guard<std::mutex> l(lock);
    for(unsigned plane=0;plane<2;++plane){
        layers[plane].reset();
        for(const auto& r:pool[plane]){
            if(r && r->index==index && r->submitted && ms_since(r->stamp)<120.){
                layers[plane]=r;
                break;
            }
        }
    }
}
// Append only to the same open recording, camera frame and plane.
inline Ref appendLayer(unsigned plane,uint32_t index,uint64_t list,unsigned w,unsigned h,bool additive=false){
    std::lock_guard<std::mutex> l(lock);
    for(auto& r:pool[plane])
        if(r && !r->submitted && r->index==index && r->list==list && r->w==w && r->h==h &&
           ms_since(r->stamp)<120.){
            // Preserve coverage if any draw in this layer attenuates the scene.
            r->additive=r->additive && additive;
            return r;
        }
    return {};
}
inline Ref reserve(ID3D12Device* dev,unsigned plane,uint32_t index,unsigned w,unsigned h,uint64_t list,bool additive=false){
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
    r.index=index;r.list=list;r.stamp=qpc_now();r.submitted=false;r.additive=additive;
    ++pending;
    return *slot;
}
}
