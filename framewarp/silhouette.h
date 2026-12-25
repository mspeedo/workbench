#pragma once
#include "cp_holo.h"
#include <vector>

// Diagnostic only. One independent render target per recording. A submitted
// target can be reused only on the same ordered graphics queue, after all
// presentation slots holding it have retired.
namespace r2w::silhouette {
using Microsoft::WRL::ComPtr;
struct Layer {
    ComPtr<ID3D12Resource> image;
    ComPtr<ID3D12DescriptorHeap> heap;
    uint64_t list=0,queue=0;
    uint32_t token=0,w=0,h=0;
    int64_t stamp=0;
};
using Ref=std::shared_ptr<Layer>;
inline std::atomic<bool> enabled{false};
inline std::atomic<uint64_t> queueId{0};
inline std::atomic<unsigned> gun{0},hands{0},shown{0},miss{0},failed{0},overflow{0},unbound{0};
inline std::atomic<unsigned> candidates{0},noCamera{0},noPSO{0},submittedCount{0},otherQueue{0},badViewport{0};
inline std::mutex lock;
inline Ref pool[32];
inline void release(){
    queueId=0;
    std::lock_guard<std::mutex> l(lock);
    for(auto& p:pool)p.reset();
}
inline void submitted(uint64_t list,uint64_t queue){
    std::lock_guard<std::mutex> l(lock);
    for(auto& p:pool)if(p && !p->queue && p->list==list){
        p->queue=queue;++submittedCount;
        if(queue!=queueId.load())++otherQueue;
    }
}
inline Ref target(ID3D12Device* dev,uint64_t list,uint32_t token,unsigned w,unsigned h,bool& clear){
    std::lock_guard<std::mutex> l(lock);
    const auto queue=queueId.load();
    if(!queue)return {};
    Ref* best=nullptr;
    for(auto& p:pool){
        if(!p){if(!best)best=&p;continue;}
        if(!p->queue && p->list==list && p->token==token && p->w==w && p->h==h){
            clear=false;return p;
        }
        if(p.use_count()!=1 || p->queue!=queue || p->w!=w || p->h!=h)continue;
        if(uint32_t(token-p->token)<4 && ms_since(p->stamp)<500.)continue;
        if(!best || !*best || p->stamp<(*best)->stamp)best=&p;
    }
    if(!best)return {};
    if(!*best){
        auto p=std::make_shared<Layer>();
        D3D12_HEAP_PROPERTIES props{};props.Type=D3D12_HEAP_TYPE_DEFAULT;
        props.CreationNodeMask=props.VisibleNodeMask=1;
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=w;d.Height=h;
        d.DepthOrArraySize=d.MipLevels=1;d.Format=DXGI_FORMAT_R8_UNORM;
        d.SampleDesc.Count=1;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        D3D12_CLEAR_VALUE cv{};cv.Format=d.Format;
        if(FAILED(dev->CreateCommittedResource(&props,D3D12_HEAP_FLAG_NONE,&d,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,&cv,IID_PPV_ARGS(p->image.GetAddressOf()))))return {};
        D3D12_DESCRIPTOR_HEAP_DESC hd{};hd.NumDescriptors=1;hd.Type=D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        if(FAILED(dev->CreateDescriptorHeap(&hd,IID_PPV_ARGS(p->heap.GetAddressOf()))))return {};
        dev->CreateRenderTargetView(p->image.Get(),nullptr,p->heap->GetCPUDescriptorHandleForHeapStart());
        p->w=w;p->h=h;*best=p;
    }
    clear=true;
    auto& p=**best;p.list=list;p.queue=0;p.token=token;p.stamp=qpc_now();
    return *best;
}
inline unsigned pick(uint64_t queue,uint32_t token,Ref (&out)[7]){
    queueId=queue;
    std::lock_guard<std::mutex> l(lock);
    unsigned n=0;
    for(auto& p:pool){
        if(!p || p->queue!=queue || p->token!=token || ms_since(p->stamp)>150.)continue;
        if(n==7){++overflow;break;}
        if(!n || (p->w==out[0]->w && p->h==out[0]->h))out[n++]=p;
    }
    if(n)++shown;else ++miss;
    return n;
}
}
